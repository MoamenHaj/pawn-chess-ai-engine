// main.cpp - Tournament-safe client + CLI (WHITE/BLACK + TOURNAMENT) + ONE LOG FILE PER EXECUTION
// Build (Windows): g++ -std=c++17 main.cpp Engine.cpp -lws2_32 -o bot.exe
// Build (Linux):   g++ -std=c++17 main.cpp Engine.cpp -lpthread -o bot

#include <iostream>
#include <string>
#include <sstream>
#include <cctype>
#include <algorithm>
#include <limits>
#include <vector>
#include <fstream>
#include <ctime>
#include <chrono>

#include "Engine.h"

// -------------------- Network Utils --------------------
#ifdef _WIN32
  #ifndef NOMINMAX
  #define NOMINMAX
  #endif
  #define WIN32_LEAN_AND_MEAN
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #ifdef min
    #undef min
  #endif
  #ifdef max
    #undef max
  #endif
  #pragma comment(lib, "ws2_32.lib")
  using socket_t = SOCKET;
  static constexpr socket_t INVALID_SOCK = INVALID_SOCKET;
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <arpa/inet.h>
  #include <netdb.h>
  #include <unistd.h>
  using socket_t = int;
  static constexpr socket_t INVALID_SOCK = -1;
#endif
/**
 * Removes trailing whitespace, carriage returns, and newlines from a string,
 * then trims leading whitespace. Used for cleaning server messages.
 */
static std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n' ||
                        std::isspace((unsigned char)s.back())))
    s.pop_back();
  size_t i = 0;
  while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
  return s.substr(i);
}
/**
 * Checks if a string starts with a specific prefix. 
 * Used for identifying server commands like "Setup" or "Time".
 */
static bool startsWith(const std::string& s, const std::string& p) {
  return s.size() >= p.size() && std::equal(p.begin(), p.end(), s.begin());
}

static void closesock(socket_t s) {
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}
/**
 * Sends a raw string message over the network socket, ensuring the entire 
 * message is transmitted even if multiple system calls are required.
 */
static bool sendRaw(socket_t s, const std::string& msg) {
  size_t n = msg.size();
  const char* data = msg.c_str();
  size_t sent = 0;
  while (sent < n) {
#ifdef _WIN32
    int r = ::send(s, data + sent, (int)(n - sent), 0);
#else
    ssize_t r = ::send(s, data + sent, n - sent, 0);
#endif
    if (r <= 0) return false;
    sent += (size_t)r;
  }
  return true;
}
/**
 * Receives data from the socket character by character until a newline is reached.
 * Returns the trimmed line string.
 */
static bool recvLine(socket_t s, std::string& out) {
  out.clear();
  char ch;
  while (true) {
#ifdef _WIN32
    int r = ::recv(s, &ch, 1, 0);
#else
    ssize_t r = ::recv(s, &ch, 1, 0);
#endif
    if (r <= 0) return false;
    out.push_back(ch);
    if (ch == '\n') break;
  }
  out = trim(out);
  return true;
}
/**
 * Handles the low-level TCP connection process, including DNS resolution 
 * and socket creation for both Windows and Linux environments.
 */
static socket_t connectTo(const std::string& host, const std::string& port) {
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return INVALID_SOCK;
#endif

  addrinfo hints{}, *res = nullptr;
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0) {
    return INVALID_SOCK;
  }

  socket_t sock = INVALID_SOCK;
  for (addrinfo* p = res; p; p = p->ai_next) {
    socket_t s = (socket_t)::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (s == INVALID_SOCK) continue;

    if (::connect(s, p->ai_addr, (int)p->ai_addrlen) == 0) {
      sock = s;
      break;
    }
    closesock(s);
  }

  freeaddrinfo(res);
  return sock;
}

// Forward declaration
static bool looksLikeMove(const std::string& line);

// -------------------- OFFLINE MOVE VALIDATION --------------------
using u64 = unsigned long long;

static inline int file_of(int sq){ return sq & 7; }
static inline int rank_of(int sq){ return (sq >> 3); }
/**
 * Converts a UCI coordinate string (e.g., "a2") to an integer square index (0-63).
 */
static inline int str_to_sq2(const std::string& s){
  if (s.size() != 2) return -1;
  int f = s[0] - 'a';
  int r = s[1] - '1';
  if (f < 0 || f > 7 || r < 0 || r > 7) return -1;
  return (r<<3) | f;
}
/**
 * A lightweight game state structure used for move validation in offline mode
 * or to verify server moves.
 */
struct MiniState {
  u64 W = 0;     
  u64 B = 0;     
  int ep = -1;   
  int turn = +1; 
};
/**
 * Returns a bitmask of all occupied squares on the board.
 */
static inline u64 occ(const MiniState& s){ return s.W | s.B; }
/**
 * Checks if a specific square index is currently unoccupied.
 */
static inline bool is_empty(const MiniState& s, int sq){
  return ((occ(s) >> sq) & 1ULL) == 0ULL;
}
/**
 * Checks if a white pawn is present on a specific square.
 */
static inline bool has_white(const MiniState& s, int sq){
  return ((s.W >> sq) & 1ULL) != 0ULL;
}
/**
 * Checks if a black pawn is present on a specific square.
 */
static inline bool has_black(const MiniState& s, int sq){
  return ((s.B >> sq) & 1ULL) != 0ULL;
}
/**
 * Validates if a move is legal according to Pawn-Only chess rules.
 * Checks for forward moves, double-push from start, and diagonal captures (including En Passant).
 */
static bool validateMiniMove(const MiniState& s, const std::string& uci, bool& isCapture) {
  isCapture = false;
  if (uci.size() != 4) return false;

  int from = str_to_sq2(uci.substr(0,2));
  int to   = str_to_sq2(uci.substr(2,2));
  if (from < 0 || to < 0) return false;

  int df = file_of(to) - file_of(from);
  int dr = rank_of(to) - rank_of(from);

  if (s.turn == +1) {
    if (!has_white(s, from)) return false;
    if (df == 0 && dr == +1 && is_empty(s, to)) return true;
    if (df == 0 && dr == +2 && rank_of(from) == 1) {
      int mid = from + 8;
      if (is_empty(s, mid) && is_empty(s, to)) return true;
      return false;
    }
    if ((df == -1 || df == +1) && dr == +1) {
      if (has_black(s, to)) { isCapture = true; return true; }
      if (s.ep == to) { isCapture = true; return true; }
      return false;
    }
    return false;
  } else {
    if (!has_black(s, from)) return false;
    if (df == 0 && dr == -1 && is_empty(s, to)) return true;
    if (df == 0 && dr == -2 && rank_of(from) == 6) {
      int mid = from - 8;
      if (is_empty(s, mid) && is_empty(s, to)) return true;
      return false;
    }
    if ((df == -1 || df == +1) && dr == -1) {
      if (has_white(s, to)) { isCapture = true; return true; }
      if (s.ep == to) { isCapture = true; return true; }
      return false;
    }
    return false;
  }
}
/**
 * Updates the MiniState by applying a validated move, including updating 
 * bitboards, toggling turns, and setting En Passant targets.
 */
static void applyMiniMove(MiniState& s, const std::string& uci, bool isCapture) {
  int from = str_to_sq2(uci.substr(0,2));
  int to   = str_to_sq2(uci.substr(2,2));
  s.ep = -1;
  if (s.turn == +1) {
    u64 f = 1ULL << from; u64 t = 1ULL << to;
    s.W &= ~f; s.W |= t;
    if (isCapture) {
      if (has_black(s, to)) s.B &= ~t;
    }
    if (rank_of(from) == 1 && to == from + 16) s.ep = from + 8;
    s.turn = -1;
  } else {
    u64 f = 1ULL << from; u64 t = 1ULL << to;
    s.B &= ~f; s.B |= t;
    if (isCapture) {
      if (has_white(s, to)) s.W &= ~t;
      else {
        int capturedSq = to + 8;
        if (capturedSq >= 0 && capturedSq < 64) s.W &= ~(1ULL << capturedSq);
      }
    }
    if (rank_of(from) == 6 && to == from - 16) s.ep = from - 8;
    s.turn = +1;
  }
}
/**
 * Generates a formatted date/time string (YYYYMMDD_HHMMSS) for unique log filenames.
 */
static std::string nowStamp() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d%02d",
                tm.tm_year+1900, tm.tm_mon+1, tm.tm_mday,
                tm.tm_hour, tm.tm_min, tm.tm_sec);
  return buf;
}

// -------------------- Logger --------------------
/**
 * Logger structure to handle session-wide and game-specific logging to files.
 */
struct Logger {
  std::ofstream out;
  int gameIndex = 0;
  std::string filename;
/**
   * Creates a new log file and writes the session header.
   */
  void startSession(const std::string& sideTag) {
    filename = "SESSION_" + sideTag + "_" + nowStamp() + ".txt";
    out.open(filename, std::ios::out | std::ios::trunc);
    if (out.is_open()) {
      // --- PRINT TO CONSOLE SO USER KNOWS WHERE LOG IS ---
      std::cout << "\n[Logger] Log file created: " << filename << "\n\n";
      // ---------------------------------------------------
      out << "=====================================\n";
      out << "        BOT SESSION STARTED          \n";
      out << "file: " << filename << "\n";
      out << "timestamp: " << nowStamp() << "\n";
      out << "=====================================\n\n";
      out.flush();
    } else {
      std::cerr << "[Logger] ERROR: Could not create log file: " << filename << "\n";
    }
  }
/**
   * Adds a visual divider and header in the log for a new game within a session.
   */
  void newGameSection(const std::string& reason) {
    ++gameIndex;
    if (!out.is_open()) return;
    out << "\n\n=====================================\n";
    out << "            GAME #" << gameIndex << "\n";
    out << "time: " << nowStamp() << "\n";
    out << "reason: " << reason << "\n";
    out << "=====================================\n\n";
    out.flush();
  }

  void log(const std::string& s) {
    if (!out.is_open()) return;
    out << s << "\n";
    out.flush(); // FORCE WRITE TO DISK IMMEDIATELY
  }
/**
   * Finalizes the log file and closes the stream.
   */
  void close() {
    if (!out.is_open()) return;
    out << "\n========== SESSION ENDED ==========\n";
    out.flush();
    out.close();
  }
};
/**
 * Structure to hold command-line arguments.
 */
struct Args {
  std::string host = "127.0.0.1";
  std::string port = "9999";
  char side = 'b'; 
  int tour = 0;    
};
/**
 * Parses command-line arguments like --net, --side, and --tour to configure the bot.
 */
static Args parseArgs(int argc, char** argv) {
  Args a;
  for (int i=1;i<argc;i++){
    std::string s = argv[i];
    if (s=="--net" && i+2<argc){
      a.host = argv[++i];
      a.port = argv[++i];
    } else if (s=="--side" && i+1<argc){
      std::string v = argv[++i];
      if (!v.empty()) a.side = (char)std::tolower((unsigned char)v[0]);
    } else if (s=="--tour" && i+1<argc){
      a.tour = std::max(0, std::atoi(argv[++i]));
    }
  }
  if (a.side!='w' && a.side!='b') a.side='b';
  return a;
}

// -------------------- Local (offline) Human vs AI --------------------
/**
 * Main loop for Offline Mode. Handles human player input, shared time clock management,
 * move validation, and AI move generation without a server.
 */
static void runHumanVsAI() {
  std::cout << std::unitbuf;
  std::cout << "\n======================================\n";
  std::cout << "        OFFLINE MODE: HUMAN vs AI      \n";
  std::cout << "   (server not reachable / not running)\n";
  std::cout << "======================================\n\n";

  // --- LOGGING FOR OFFLINE MODE ---
  Logger logger;
  logger.startSession("OFFLINE_HUMAN");
  logger.log("[Offline] Starting Human vs AI mode");
  // --------------------------------

  const std::string setupLine =
      "Setup Wa2 Wb2 Wc2 Wd2 We2 Wf2 Wg2 Wh2 "
      "Ba7 Bb7 Bc7 Bd7 Be7 Bf7 Bg7 Bh7";

  Engine engine;
  engine.parseSetup(setupLine);

  MiniState ms;
  ms.W = 0; ms.B = 0;
  for (int f=0; f<8; ++f) {
    ms.W |= (1ULL << (8  + f)); 
    ms.B |= (1ULL << (48 + f)); 
  }
  ms.turn = +1;
  ms.ep = -1;

  int minutes = 5;
  while (true) {
    std::cout << "Enter game time in minutes (shared clock, e.g., 5): ";
    std::string line;
    if (!std::getline(std::cin, line)) return;
    line = trim(line);
    if (line.empty()) continue;
    std::istringstream iss(line);
    int m = 0;
    if (!(iss >> m) || m <= 0) {
      std::cout << "Please enter a positive number (minutes).\n";
      continue;
    }
    minutes = m;
    break;
  }
  long long sharedRemainingMs = (long long)minutes * 60LL * 1000LL;

  std::cout << "You are WHITE. Enter moves like a2a3. Type 'quit' to exit.\n\n";
  engine.print();

  while (true) {
    std::string winner;
    if (engine.isGameOver(&winner)) {
      std::cout << "\n[Game Over] Winner: " << (winner.empty() ? "?" : winner) << "\n";
      logger.log("[Offline] Game Over. Winner: " + winner);
      break;
    }

    if (sharedRemainingMs <= 0) {
      std::cout << "\n[Time] Shared clock expired. Winner: BLACK (AI)\n";
      logger.log("[Offline] Time expired. Winner: Black");
      return;
    }

    std::string uci;
    auto humanTurnStart = std::chrono::steady_clock::now();
    while (true) {
      if (sharedRemainingMs <= 0) {
        std::cout << "\n[Time] Shared clock expired. Winner: BLACK (AI)\n";
        return;
      }
      std::cout << "(Shared remaining: " << (sharedRemainingMs / 1000) << "s) ";
      std::cout << "Your move > ";
      if (!std::getline(std::cin, uci)) return;
      uci = trim(uci);
      std::transform(uci.begin(), uci.end(), uci.begin(), [](unsigned char c){ return (char)std::tolower(c); });

      if (uci == "quit" || uci == "exit") return;
      if (!looksLikeMove(uci)) {
        std::cout << "Invalid format. Use 4 chars like a2a3.\n";
        continue;
      }
      if (ms.turn != +1) {
        std::cout << "Internal turn mismatch (expected WHITE). Resetting offline state.\n";
        return;
      }
      bool isCap = false;
      if (!validateMiniMove(ms, uci, isCap)) {
        std::cout << "Illegal move. Try again.\n";
        continue;
      }
      applyMiniMove(ms, uci, isCap);
      engine.applyMove(uci);
      logger.log("[Offline] Human move: " + uci);
      break;
    }

    auto humanTurnEnd = std::chrono::steady_clock::now();
    long long humanSpentMs =
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(humanTurnEnd - humanTurnStart).count();
    sharedRemainingMs = std::max(0LL, sharedRemainingMs - humanSpentMs);

    if (sharedRemainingMs <= 0) {
      std::cout << "\n[Time] Shared clock expired. Winner: BLACK (AI)\n";
      return;
    }

    engine.print();
    if (engine.isGameOver(&winner)) {
      std::cout << "\n[Game Over] Winner: " << (winner.empty() ? "?" : winner) << "\n";
      logger.log("[Offline] Game Over. Winner: " + winner);
      break;
    }

    if (sharedRemainingMs <= 0) {
      std::cout << "\n[Time] Shared clock expired. Winner: WHITE (Human)\n";
      return;
    }

    long long rawBudget = sharedRemainingMs / 20LL;
    long long budgetMs  = std::clamp(rawBudget, 100LL, 2000LL);
    budgetMs = std::min(budgetMs, sharedRemainingMs);
    engine.setTimeLimit((int)budgetMs);

    auto aiStart = std::chrono::steady_clock::now();
    std::string aiMove = engine.chooseMove();
    auto aiEnd = std::chrono::steady_clock::now();

    long long aiSpentMs =
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(aiEnd - aiStart).count();
    sharedRemainingMs = std::max(0LL, sharedRemainingMs - aiSpentMs);

    if (sharedRemainingMs <= 0) {
      std::cout << "\n[Time] Shared clock expired. Winner: WHITE (Human)\n";
      return;
    }
    if (aiMove.empty() || aiMove == "exit") {
      std::cout << "\n[AI] No move found.\n";
      break;
    }

    if (ms.turn != -1) {
      std::cout << "Internal turn mismatch (expected BLACK). Resetting offline state.\n";
      return;
    }
    bool aiCap = false;
    if (!validateMiniMove(ms, aiMove, aiCap)) {
      std::cout << "\n[AI] Produced illegal move (offline validator): " << aiMove << "\n";
      break;
    }
    applyMiniMove(ms, aiMove, aiCap);
    engine.applyMove(aiMove);

    std::cout << "AI move: " << aiMove << " (Shared remaining: " << (sharedRemainingMs / 1000) << "s)\n";
    logger.log("[Offline] AI move: " + aiMove);
    engine.print();
  }
}
/**
 * Basic syntax validation for a move string (e.g., must be "a2a3").
 */
static bool looksLikeMove(const std::string& line) {
  if (line.size() != 4) return false;
  auto in = [](char c, char a, char b){ return c>=a && c<=b; };
  return in(line[0],'a','h') && in(line[1],'1','8') && in(line[2],'a','h') && in(line[3],'1','8');
}
/**
 * Identifies if a received server line is a known control command rather than a move.
 */
static bool isControlToken(const std::string& line) {
  if (line.empty()) return true;
  if (line == "OK" || line == "Ready" || line == "Reset" || line == "Begin" ||
      line == "exit" || line == "quit" || line == "end-of-game")
    return true;
  if (startsWith(line, "Setup ")) return true;
  if (startsWith(line, "Time ")) return true;
  if (startsWith(line, "TournamentAccepted")) return true;
  if (startsWith(line, "GameOver")) return true;
  return false;
}
/**
 * Main Tournament Client function. Manages the socket connection, handshakes, 
 * tournament registration, and the reactive game loop (responding to Server moves/commands).
 */
void runClientTournamentSafe(const Args& args) {
  std::cout << std::unitbuf;

  std::cout << "\n======================================\n";
  std::cout << "   RUNNING VERSION: TOURNAMENT SAFE++  \n";
  std::cout << "   Side: " << (args.side=='w' ? "WHITE" : "BLACK") << "\n";
  if (args.side=='w' && args.tour>0) std::cout << "   Tour: " << args.tour << "\n";
  std::cout << "======================================\n\n";

  socket_t sock = connectTo(args.host, args.port);
  if (sock == INVALID_SOCK) {
    std::cerr << "Failed to connect to server (" << args.host << ":" << args.port << ").\n";
    std::cerr << "Entering offline Human vs AI mode...\n";
    runHumanVsAI();
    return;
  }
  std::cout << ">>> Connected!\n";

  if (!sendRaw(sock, "OK\n")) {
    std::cerr << "Failed to send handshake OK.\n";
    closesock(sock);
    return;
  }

  Engine engine;
  long long remainingMs = 0;

  Logger logger;
  const std::string sideTag = (args.side=='w' ? "WHITE" : "BLACK");
  logger.startSession(sideTag);
  logger.log("[Client] Connected to " + args.host + ":" + args.port);
  logger.log(std::string("[Client] Side: ") + sideTag +
             (args.side=='w' ? (" Tour=" + std::to_string(args.tour)) : ""));
  logger.newGameSection("session start");

  bool tournamentAccepted = false;
  bool readySentForThisRound = false;
  bool haveTime = false;
  bool tourCmdSent = false;

  const std::string defaultSetupLine =
      "Setup Wa2 Wb2 Wc2 Wd2 We2 Wf2 Wg2 Wh2 "
      "Ba7 Bb7 Bc7 Bd7 Be7 Bf7 Bg7 Bh7";
  std::string savedSetupLine = defaultSetupLine;

  auto resetEngineToInitial = [&]() {
    engine.parseSetup(savedSetupLine);
    std::cout << "[Client] Engine reset to initial position\n";
    logger.log("[Client] Engine reset to initial position");
    engine.print();
  };

  std::string line;
  while (recvLine(sock, line)) {
    if (line.empty()) continue;

    std::cout << "[Server] " << line << "\n";
    logger.log("[Server] " + line);

    if (startsWith(line, "Setup ")) {
      savedSetupLine = line;
      engine.parseSetup(line);
      logger.log("[Client] Setup parsed");
      if (!sendRaw(sock, "OK\n")) break;
      logger.log("[Client] -> OK");
      continue;
    }

    if (startsWith(line, "Time ")) {
      int minutes = 0;
      std::istringstream(line.substr(5)) >> minutes;
      remainingMs = (long long)minutes * 60LL * 1000LL;
      haveTime = true;
      if (!sendRaw(sock, "OK\n")) break;
      logger.log("[Client] Time parsed: " + std::to_string(minutes) + " minutes -> OK");

      if (!tourCmdSent && args.side=='w' && args.tour>0) {
        std::cout << ">>> Sending TOURNAMENT " << args.tour << "\n";
        logger.log(">>> Sending TOURNAMENT " + std::to_string(args.tour));
        if (!sendRaw(sock, "TOURNAMENT " + std::to_string(args.tour) + "\n")) break;
        tourCmdSent = true;
      }
      continue;
    }

    if (startsWith(line, "TournamentAccepted")) {
      tournamentAccepted = true;
      logger.log("[Client] TournamentAccepted");
      if (!readySentForThisRound) {
        std::cout << ">>> TournamentAccepted -> Sending Ready\n";
        logger.log(">>> TournamentAccepted -> Sending Ready");
        if (!sendRaw(sock, "Ready\n")) break;
        readySentForThisRound = true;
      }
      continue;
    }

    if (startsWith(line, "GameOver")) {
      logger.log("[Client] GameOver received");
      logger.newGameSection("GameOver received");
      resetEngineToInitial();
      readySentForThisRound = false;
      continue;
    }

    if (line == "Reset") {
      logger.log("[Client] Reset received");
      resetEngineToInitial();
      if (tournamentAccepted && !readySentForThisRound) {
        std::cout << ">>> Reset -> Sending Ready (next round barrier)\n";
        logger.log(">>> Reset -> Sending Ready (next round barrier)");
        if (!sendRaw(sock, "Ready\n")) break;
        readySentForThisRound = true;
      }
      continue;
    }

    if (line == "Begin") {
      logger.log("[Client] Begin received");
      if (!haveTime) remainingMs = 30LL * 60LL * 1000LL;
      long long perMove = std::min(3000LL, std::max(50LL, remainingMs / 30));
      engine.setTimeLimit((int)perMove);

      std::string myMove = engine.chooseMove();
      engine.applyMove(myMove);

      std::cout << ">>> My move: " << myMove << "\n";
      logger.log(">>> My move: " + myMove);
      engine.print();
      if (!sendRaw(sock, myMove + "\n")) break;
      continue;
    }

    if (line == "exit" || line == "quit" || line == "end-of-game") {
      logger.log("[Client] Exit token received: " + line);
      break;
    }
    if (isControlToken(line)) continue;

    if (!looksLikeMove(line)) continue;
    logger.log("[Client] Opponent move: " + line);

    bool ok = engine.applyMove(line);
    if (!ok) {
      std::cout << "[WARN] Engine desync detected on move: " << line << "\n";
      std::cout << "[WARN] Resigning to avoid illegal output.\n";
      logger.log(std::string("[WARN] Engine desync detected on move: ") + line);
      logger.log("[WARN] Resigning to avoid illegal output -> sending exit");
      sendRaw(sock, "exit\n");
      break;
    }

    std::cout << "--- It is now my turn ---\n";
    engine.print();

    if (!haveTime) remainingMs = 30LL * 60LL * 1000LL;
    long long perMove = std::min(3000LL, std::max(50LL, remainingMs / 30));
    engine.setTimeLimit((int)perMove);

    std::string myMove = engine.chooseMove();
    engine.applyMove(myMove);

    std::cout << ">>> My move: " << myMove << "\n";
    logger.log(">>> My move: " + myMove);
    engine.print();
    if (!sendRaw(sock, myMove + "\n")) break;
  }

  logger.log("[Client] Disconnected / exiting loop");
  logger.close();

  closesock(sock);
#ifdef _WIN32
  WSACleanup();
#endif
}

int main(int argc, char** argv) {
  Args args = parseArgs(argc, argv);
  runClientTournamentSafe(args);

  std::cout << "\n[Client Stopped] Press ENTER to exit...";
  std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
  std::cin.get();
  return 0;
}