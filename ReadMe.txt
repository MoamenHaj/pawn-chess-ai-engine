# Pawn Chess AI Engine

A C++17 game-playing engine for **pawn-only chess**, built around time-bounded adversarial search, bitboard-based state representation, heuristic evaluation, and TCP-based tournament communication.

The project combines algorithm design, systems programming, and network protocol handling in a single application. It was developed as part of an Introduction to Artificial Intelligence course at the University of Haifa.

## Highlights

- **Efficient board representation:** two 64-bit bitboards represent white and black pawns, with additional state for the active side and en passant target.
- **Adversarial search:** Principal Variation Search (PVS), alpha-beta pruning, iterative deepening, and quiescence search.
- **Search optimization:** Zobrist hashing, transposition tables, aspiration windows, killer moves, and history-based move ordering.
- **Position evaluation:** pawn material, advancement, passed pawns, blocked pawns, mobility, capture threats, and proximity to the final rank.
- **Time-aware move selection:** configurable search budgets and a legal-move fallback when no valid search result is available.
- **Networked play:** TCP client with tournament registration, setup parsing, round resets, and move exchange.
- **Offline play:** interactive terminal-based human-versus-AI mode when a server connection cannot be established.
- **Diagnostics:** timestamped session logs and archived tournament logs for reviewing game behavior.

## Game rules

This is a specialized pawn-only chess variant, not a full chess engine. Each side starts with eight pawns in the default setup. The engine supports forward movement, initial double moves, diagonal captures, and variant-specific en passant handling. A side wins by reaching the opposite final rank, capturing every opposing pawn, or leaving the opponent without legal moves.

**Compatibility note:** the current search simulation deliberately models an asymmetric en passant behavior described in the original tournament-server implementation: white en passant does not remove the opposing pawn, while black en passant does. This is a server-specific compatibility assumption, not standard chess behavior. The source contains separate offline move-validation logic; aligning and testing these rule paths is a future improvement.

## Architecture

```mermaid
flowchart TD
    U[Human player / terminal] <--> C[CLI and session controller]
    S[External tournament server] <-->|TCP / line-based messages| C
    C --> E[Engine interface]
    C --> L[Session logger]
    E --> B[Bitboard game state]
    E --> M[Move generation and validation]
    E --> I[Iterative deepening]
    I --> P[Principal Variation Search / alpha-beta]
    P --> Q[Quiescence search]
    P --> H[Heuristic evaluation]
    P <--> T[Zobrist hashing / transposition table]
    P --> O[Move ordering heuristics]
```

| Component | Responsibility |
| --- | --- |
| `Engine.h` | Public engine interface: setup parsing, time limits, move selection, move application, and game-over detection. |
| `Engine.cpp` | Board state, move generation, evaluation, hashing, search, and terminal-state logic. |
| `main.cpp` | CLI argument parsing, TCP communication, tournament protocol, offline game loop, and session logging. |

## Search strategy

The engine generates legal moves from the bitboard state, then searches progressively deeper game trees within a time budget. PVS uses a full search window for the first move and narrower windows for subsequent moves, with re-search when required. Alpha-beta pruning avoids exploring branches that cannot improve the current result.

Transposition-table entries cache previously searched positions using Zobrist keys. Move ordering uses cached best moves and search heuristics to improve pruning opportunities. Quiescence search extends tactical positions beyond the normal depth limit, while aspiration windows narrow the initial search around the previous iteration's score.

Iterative deepening attempts depths up to 24, subject to the configured time limit. This is a depth cap, not a claim that every move reaches depth 24. The engine retains a valid move from completed search work rather than relying on an unfinished iteration.

## Technology stack

| Area | Technologies / techniques |
| --- | --- |
| Language | C++17, C++ Standard Library |
| AI | Adversarial search, PVS, alpha-beta pruning, heuristic evaluation |
| Data structures | 64-bit bitboards, hash tables, transposition tables |
| Networking | TCP sockets, Winsock (Windows), POSIX socket code (Linux) |
| Build | GNU C++ compiler (`g++`) |
| Validation | Move-validation logic, offline gameplay, tournament logs |

## Repository structure

```text
pawn-chess-ai-engine/
├── Engine.cpp                          # Search engine and board logic
├── Engine.h                            # Public engine interface
├── main.cpp                            # CLI, networking and logging
├── ReadMe.txt                          # Original run instructions
├── bot.exe                             # Existing Windows bot binary
├── ChessNet.exe                        # Existing Windows tournament executable
├── logs/                               # Recorded tournament logs
├── logs.zip                            # Archived logs
└── winning logs(while using last ai version)/
                                        # Additional tournament records
```

## Getting started

### Prerequisites

- Git (to clone the repository).
- A compiler supporting C++17, such as GCC or MinGW-w64.
- Windows or Linux development environment. Both socket implementations exist in the source; the Linux build has not been independently verified here.
- For networked tournaments only: a compatible external pawn-chess tournament server.

### 1. Clone the repository

```bash
git clone https://github.com/MoamenHaj/pawn-chess-ai-engine.git
cd pawn-chess-ai-engine
```

### 2. Build from source

**Windows (PowerShell with MinGW-w64):**

```powershell
g++ -std=c++17 -O2 main.cpp Engine.cpp -o bot.exe -lws2_32
```

**Linux (suggested build command):**

```bash
g++ -std=c++17 -O2 main.cpp Engine.cpp -o bot
```

The commands target the current repository layout, with both source files in the root directory. No third-party C++ library is required by the inspected source.

### 3. Play locally against the AI

Start the bot with no compatible server running at the chosen address. If the connection fails, the client enters offline human-versus-AI mode automatically.

Windows:

```powershell
.\bot.exe --net 127.0.0.1 9999 --side b
```

Linux:

```bash
./bot --net 127.0.0.1 9999 --side b
```

Follow the terminal prompts to configure the game and enter coordinate moves such as `e2e4` when legal. The offline mode has its own player prompts and game setup; `--side` primarily configures the network client.

### 4. Run an AI-versus-AI tournament

The original project used a separate tournament server named `server2p.exe`. This server is **not included in the current repository** and must be obtained separately from the course environment or another authorized source. The following Windows example follows the original server's documented interface.

Open three terminals. In the first, start the compatible server from the directory containing its executable:

```powershell
.\server2p.exe 9999 logs -v --accept-tournament-cmd --elo --elo-baseline 1500 --elo-k 40
```

In the other two terminals, from the engine repository, start the white and black clients:

```powershell
# Terminal 2: request a 100-game tournament as White
.\bot.exe --net 127.0.0.1 9999 --side w --tour 100
```

```powershell
# Terminal 3: connect as Black
.\bot.exe --net 127.0.0.1 9999 --side b
```

The actual match count and completion depend on the server. A compatible opponent can replace either client. The current bot parser supports only the options below; random-opening and seed options from older instructions are not accepted as configuration by this client.

| Argument | Description | Default |
| --- | --- | --- |
| `--net HOST PORT` | Tournament server address and port | `127.0.0.1 9999` |
| `--side w\|b` | Requested network player side | `b` |
| `--tour N` | Request an N-game tournament from the white client | `0` |

## Validation and tournament records

The repository contains recorded games, move logs, and tournament logs. The engine also includes legal-move generation, move application checks, and game-over detection. Network sessions log server commands and moves, and the client exits on a detected synchronization failure to avoid continuing with an inconsistent board state.

New sessions generate files named `SESSION_<SIDE>_<TIMESTAMP>.txt` in the working directory. These records can be used to inspect game progression, protocol handling, and failure cases.

The archived logs are historical evidence of experimentation, not a controlled benchmark of the current source revision. No win rate, Elo rating, runtime improvement, or automated test coverage is claimed without a reproducible measurement.

## Future improvements

- Add automated tests for move generation, terminal conditions, and en passant behavior across offline and network modes.
- Add a CMake build configuration and continuous integration for Windows and Linux.
- Benchmark search depth, nodes explored, time per move, and match outcomes against documented baselines.
- Add deterministic tournament configurations and summarize results in a machine-readable format.
- Move compiled binaries and large historical archives into releases or dedicated artifacts.
- Document the external tournament protocol and make server compatibility requirements explicit.

## Author

**Moamen Haj Yousef** — Computer Science B.Sc. student, University of Haifa.

GitHub: [MoamenHaj](https://github.com/MoamenHaj)

