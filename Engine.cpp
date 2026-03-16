#include "Engine.h"
#include <cstdint>
#include <string>
#include <vector>
#include <array>
#include <unordered_map>
#include <sstream>
#include <chrono>
#include <algorithm>
#include <random>
#include <cmath>
#include <iostream>

using u64 = uint64_t;

namespace {

// -------------------- Bitboards --------------------
static constexpr u64 FILE_A = 0x0101010101010101ULL;
static constexpr u64 FILE_H = 0x8080808080808080ULL;
static constexpr u64 RANK_1 = 0x00000000000000FFULL;
static constexpr u64 RANK_2 = 0x000000000000FF00ULL;
static constexpr u64 RANK_7 = 0x00FF000000000000ULL;
static constexpr u64 RANK_8 = 0xFF00000000000000ULL;
static constexpr u64 ALL64  = 0xFFFFFFFFFFFFFFFFULL;

#if defined(_MSC_VER)
#include <intrin.h>
static inline int ctz64(u64 x){
    unsigned long idx;
    _BitScanForward64(&idx, x);
    return (int)idx;
}
#else
static inline int ctz64(u64 x){
    return (int)__builtin_ctzll(x);
}
#endif

static inline int pop_lsb(u64 &bb){
    int idx = ctz64(bb);
    bb &= (bb - 1);
    return idx;
}
static inline int bitcount(u64 bb){
#if defined(_MSC_VER)
    return (int)__popcnt64(bb);
#else
    return (int)__builtin_popcountll(bb);
#endif
}

static inline int file_of(int sq){ return sq & 7; }
static inline int rank_of(int sq){ return (sq >> 3); } // 0..7

static inline std::string sq_to_str(int sq){
    char f = char('a' + file_of(sq));
    char r = char('1' + rank_of(sq));
    return std::string() + f + r;
}
static inline int str_to_sq(const std::string& s){
    int f = s[0] - 'a';
    int r = s[1] - '1';
    return (r<<3) | f;
}

struct BotMove {
    int from = -1;
    int to   = -1;
    bool cap = false;
};
static inline std::string mv_to_uci(const BotMove& m){
    return sq_to_str(m.from) + sq_to_str(m.to);
}

struct State {
    u64 W=0, B=0;
    int turn = +1;   // +1 white, -1 black
    int ep = -1;     // en-passant target
};

static inline u64 occ(const State& s){ return s.W | s.B; }
static inline u64 empty(const State& s){ return (~occ(s)) & ALL64; }

static inline bool white_wins(const State& s){
    if((s.W & RANK_8) != 0) return true;
    if(s.B == 0) return true;
    return false;
}
static inline bool black_wins(const State& s){
    if((s.B & RANK_1) != 0) return true;
    if(s.W == 0) return true;
    return false;
}

// -------------------- Move Gen --------------------
// THIS FUNCTION IS THE BRAIN. IT SIMULATES THE SERVER BUG INTERNALLY.
static inline State apply_move_fast(const State& s, const BotMove& m){
    State n = s;
    n.ep = -1;

    if(s.turn == +1){ // WHITE MOVING
        u64 f = 1ULL << m.from;
        u64 t = 1ULL << m.to;
        n.W ^= f; n.W |= t;

        if(m.cap){
            if (s.B & t) {
                // Standard capture (diagonal hit) -> Remove Pawn
                n.B &= ~t;
            } else {
                // En Passant Capture
                // SERVER BUG SIMULATION: White FAILS to capture Black pawn on EP
                // So we do NOT remove the pawn from n.B
            }
        }
        if(((f & RANK_2) != 0) && m.to == m.from + 16) n.ep = m.from + 8;
    } else { // BLACK MOVING
        u64 f = 1ULL << m.from;
        u64 t = 1ULL << m.to;
        n.B ^= f; n.B |= t;

        if(m.cap){
            if (s.W & t) {
                // Standard capture -> Remove Pawn
                n.W &= ~t;
            } else {
                // En Passant Capture
                // SERVER BEHAVIOR: Black SUCCEEDS in capturing White pawn on EP
                // So we DO remove the pawn.
                n.W &= ~(1ULL << (m.to + 8)); 
            }
        }
        if(((f & RANK_7) != 0) && m.to == m.from - 16) n.ep = m.from - 8;
    }

    n.turn = -s.turn;
    return n;
}

static inline void gen_moves(const State& s, std::vector<BotMove>& out){
    out.clear();
    u64 E = empty(s);
    u64 Wt = s.W, Bt = s.B;
    if(s.ep != -1){
        if(s.turn == +1) Bt |= (1ULL << s.ep);
        else             Wt |= (1ULL << s.ep);
    }

    if(s.turn == +1){
        u64 W = s.W;
        u64 one   = (W << 8) & E;
        u64 step1 = ((W & RANK_2) << 8) & E;
        u64 two   = (step1 << 8) & E;
        u64 capL  = ((W & ~FILE_A) << 7) & Bt;
        u64 capR  = ((W & ~FILE_H) << 9) & Bt;

        u64 bb = one; while(bb){ int to = pop_lsb(bb); out.push_back({to-8,  to, false}); }
        bb = two; while(bb){ int to = pop_lsb(bb); out.push_back({to-16, to, false}); }
        bb = capL; while(bb){ int to = pop_lsb(bb); out.push_back({to-7,  to, true}); }
        bb = capR; while(bb){ int to = pop_lsb(bb); out.push_back({to-9,  to, true}); }
    } else {
        u64 B = s.B;
        u64 one   = (B >> 8) & E;
        u64 step1 = ((B & RANK_7) >> 8) & E;
        u64 two   = (step1 >> 8) & E;
        u64 capL  = ((B & ~FILE_A) >> 9) & Wt;
        u64 capR  = ((B & ~FILE_H) >> 7) & Wt;

        u64 bb = one; while(bb){ int to = pop_lsb(bb); out.push_back({to+8,  to, false}); }
        bb = two; while(bb){ int to = pop_lsb(bb); out.push_back({to+16, to, false}); }
        bb = capL; while(bb){ int to = pop_lsb(bb); out.push_back({to+9,  to, true}); }
        bb = capR; while(bb){ int to = pop_lsb(bb); out.push_back({to+7,  to, true}); }
    }
}

static inline void gen_captures(const State& s, std::vector<BotMove>& out){
    out.clear();
    u64 Wt = s.W, Bt = s.B;
    if(s.ep != -1){
        if(s.turn == +1) Bt |= (1ULL << s.ep);
        else             Wt |= (1ULL << s.ep);
    }

    if(s.turn == +1){
        u64 W = s.W;
        u64 capL = ((W & ~FILE_A) << 7) & Bt;
        u64 capR = ((W & ~FILE_H) << 9) & Bt;
        u64 bb = capL; while(bb){ int to=pop_lsb(bb); out.push_back({to-7,to,true}); }
        bb = capR; while(bb){ int to=pop_lsb(bb); out.push_back({to-9,to,true}); }
    } else {
        u64 B = s.B;
        u64 capL = ((B & ~FILE_A) >> 9) & Wt;
        u64 capR = ((B & ~FILE_H) >> 7) & Wt;
        u64 bb = capL; while(bb){ int to=pop_lsb(bb); out.push_back({to+9,to,true}); }
        bb = capR; while(bb){ int to=pop_lsb(bb); out.push_back({to+7,to,true}); }
    }
}

static inline bool is_promo(const State& s, const BotMove& m){
    return (s.turn==+1) ? (m.to >= 56) : (m.to <= 7);
}

// ------------------- Eval -------------------
static inline int eval_raw_white_pov(const State& s){
    if(white_wins(s)) return +100000;
    if(black_wins(s)) return -100000;

    // 1. Material
    int mat = (bitcount(s.W) - bitcount(s.B)) * 170;

    // 2. Advancement 
    auto advScore = [&](u64 bb, bool white) -> int {
        int sc = 0;
        while(bb){
            int sq = pop_lsb(bb);
            int r = rank_of(sq);
            int dist = white ? r : (7 - r);
            sc += dist * 18;
        }
        return sc;
    };
    int adv = advScore(s.W, true) - advScore(s.B, false);

    // 3. PASSED PAWNS (Quadratic scoring!)
    auto scorePassed = [&](u64 myBB, u64 oppBB, bool white) -> int {
        int score = 0;
        while(myBB){
            int sq = pop_lsb(myBB);
            int f = file_of(sq);
            int r = rank_of(sq);

            bool blocked = false;
            for(int df=-1; df<=1; df++){
                int ff = f + df;
                if(ff<0 || ff>7) continue;

                u64 fileMask = 0x0101010101010101ULL << ff;
                u64 aheadMask = 0;
                if(white){
                    if(r == 7) { blocked=false; break; }
                    aheadMask = ALL64 << ((r+1)*8);
                } else {
                    if(r == 0) { blocked=false; break; }
                    aheadMask = ALL64 >> ((8-r)*8);
                }

                if(((oppBB & fileMask) & aheadMask) != 0){
                    blocked = true; break;
                }
            }
            if(!blocked) {
                // NEW LOGIC: Closer to promotion = Exponentially more valuable
                int advancement = white ? r : (7 - r);
                // Base 50 + (Rank * Rank * 25). 
                // Rank 2 passed = 150 pts. Rank 5 passed = 675 pts. 
                score += 50 + (advancement * advancement * 25);
            }
        }
        return score;
    };
    int pass = scorePassed(s.W, s.B, true) - scorePassed(s.B, s.W, false);

    // 4. Blocked Pieces 
    u64 occu = s.W | s.B;
    int w_blocked = 0;
    u64 w = s.W;
    while(w){
        int sq = pop_lsb(w);
        if(sq+8 < 64 && ((occu >> (sq+8)) & 1ULL)) w_blocked++;
    }
    int b_blocked = 0;
    u64 b = s.B;
    while(b){
        int sq = pop_lsb(b);
        if(sq-8 >= 0 && ((occu >> (sq-8)) & 1ULL)) b_blocked++;
    }
    int blockedScore = -(w_blocked * 100) + (b_blocked * 80);

    // 5. Mobility 
    std::vector<BotMove> mw, mb;
    gen_moves(State{s.W, s.B, +1, s.ep}, mw);
    gen_moves(State{s.W, s.B, -1, s.ep}, mb);
    int mob = ((int)mw.size() - (int)mb.size()) * 60;

    // 6. Threats 
    std::vector<BotMove> cw, cb;
    gen_captures(State{s.W, s.B, +1, s.ep}, cw);
    gen_captures(State{s.W, s.B, -1, s.ep}, cb);
    int threat = ((int)cw.size() - (int)cb.size()) * 22;

    // 7. Win Proximity 
    int winProx = 0;
    if (s.W & RANK_7) winProx += 800;
    if (s.B & RANK_2) winProx -= 800;

    return mat + adv + pass + blockedScore + mob + threat + winProx;
}
static inline int signed_eval_side_to_move(const State& s){
    int v = eval_raw_white_pov(s);
    return (s.turn==+1) ? v : -v;
}

// ------------------- Zobrist / TT -------------------
struct TTLocalEntry{
    u64 key=0;
    int depth=0;
    int score=0;
    uint8_t flag=0;
    BotMove best{};
};
static constexpr uint8_t L_EXACT=0, L_LOWER=1, L_UPPER=2;

static u64 ZW[64], ZB[64], ZTURN, ZEP[65];
static bool ZINIT=false;

static void init_zob(){
    if(ZINIT) return;
    ZINIT=true;
    std::mt19937_64 rng(0xC0FFEE123456789ULL);
    auto r64 = [&](){ return rng(); };
    for(int i=0;i<64;i++){ ZW[i]=r64(); ZB[i]=r64(); }
    ZTURN=r64();
    for(int i=0;i<=64;i++) ZEP[i]=r64();
}

static inline u64 hash_state(State s){
    u64 h=0;
    u64 w=s.W, bb=s.B;
    while(w){ int sq=pop_lsb(w); h ^= ZW[sq]; }
    while(bb){ int sq=pop_lsb(bb); h ^= ZB[sq]; }
    if(s.turn==+1) h ^= ZTURN;
    int epi = (s.ep==-1)?64:s.ep;
    h ^= ZEP[epi];
    return h;
}

struct TT {
    std::unordered_map<u64, TTLocalEntry> mp;
    void clear(){ mp.clear(); }
};

static constexpr int MAXD=64;
static std::array<std::array<BotMove,2>, MAXD> killers;
static std::unordered_map<u64,int> historyScore;

static inline u64 pack_hist(int turn,int from,int to){
    return ((u64)(turn==+1) << 16) | (u64)(from<<6) | (u64)to;
}

static inline int move_heur_basic(const State& s, const BotMove& m, int depth, const BotMove* ttBest){
    int h=0;
    if(ttBest && m.from==ttBest->from && m.to==ttBest->to && m.cap==ttBest->cap) h += 2000000;
    if(is_promo(s,m)) h += 1500000;
    if(m.cap) h += 600000;

    if(depth < MAXD){
        const auto& k = killers[depth];
        if(m.from==k[0].from && m.to==k[0].to && m.cap==k[0].cap) h += 250000;
        if(m.from==k[1].from && m.to==k[1].to && m.cap==k[1].cap) h += 200000;
    }

    auto it=historyScore.find(pack_hist(s.turn,m.from,m.to));
    if(it!=historyScore.end()) h += it->second;

    int tr = rank_of(m.to) + 1;
    if(s.turn == +1) h += tr * 60;
    else             h += (9 - tr) * 60;

    int f=file_of(m.to);
    h += (3-std::abs(3-f))*6;
    return h;
}

struct Searcher {
    int64_t time_limit_ms=600;
    std::chrono::steady_clock::time_point start;
    int nodes=0;
    TT tt;

    inline int64_t elapsed_ms() const {
        auto now=std::chrono::steady_clock::now();
        return std::chrono::duration_cast<std::chrono::milliseconds>(now-start).count();
    }
    inline bool time_up() const {
        return elapsed_ms() >= time_limit_ms;
    }

    int quiescence(const State& s, int alpha, int beta, int qDepth){
        nodes++;
        if((nodes & 2047) == 0 && time_up()) return signed_eval_side_to_move(s);
        if(qDepth <= 0) return signed_eval_side_to_move(s);

        int stand=signed_eval_side_to_move(s);
        if(stand>=beta) return stand;
        if(stand>alpha) alpha=stand;

        std::vector<BotMove> caps;
        gen_captures(s,caps);

        // also include promo quiet moves
        std::vector<BotMove> all;
        gen_moves(s, all);
        for(const auto& m: all) if(!m.cap && is_promo(s,m)) caps.push_back(m);

        std::sort(caps.begin(), caps.end(), [&](const BotMove& a, const BotMove& b){
            if(is_promo(s,a)!=is_promo(s,b)) return is_promo(s,a)>is_promo(s,b);
            return a.cap>b.cap;
        });

        for(const auto& m: caps){
            if((nodes & 2047) == 0 && time_up()) break;
            State n=apply_move_fast(s,m);
            int score=-quiescence(n,-beta,-alpha,qDepth-1);
            if(score>=beta) return score;
            if(score>alpha) alpha=score;
        }
        return alpha;
    }

    int pvs(const State& s, int depth, int alpha, int beta, BotMove* outBest){
        nodes++;
        if((nodes & 2047) == 0 && time_up()){
            if(outBest) *outBest=BotMove{};
            return signed_eval_side_to_move(s);
        }

        if(white_wins(s)) return (s.turn==+1 ? +100000 : -100000);
        if(black_wins(s)) return (s.turn==+1 ? -100000 : +100000);

        if(depth<=0){
            // if no legal moves = loss
            std::vector<BotMove> mvs;
            gen_moves(s,mvs);
            if(mvs.empty()) return -100000;
            return quiescence(s,alpha,beta,8);
        }

        u64 key=hash_state(s);
        auto it=tt.mp.find(key);
        BotMove ttBest{};
        bool hasTT=false;

        if(it!=tt.mp.end()){
            const TTLocalEntry& e=it->second;
            hasTT=true;
            ttBest=e.best;
            if(e.depth>=depth){
                if(e.flag==L_EXACT){
                    if(outBest) *outBest=e.best;
                    return e.score;
                } else if(e.flag==L_LOWER){
                    alpha=std::max(alpha,e.score);
                } else if(e.flag==L_UPPER){
                    beta=std::min(beta,e.score);
                }
                if(alpha>=beta){
                    if(outBest) *outBest=e.best;
                    return e.score;
                }
            }
        }

        std::vector<BotMove> moves;
        gen_moves(s,moves);
        if(moves.empty()){
            if(outBest) *outBest=BotMove{};
            return -100000;
        }

        std::sort(moves.begin(), moves.end(), [&](const BotMove& a,const BotMove& b){
            return move_heur_basic(s,a,depth, hasTT?&ttBest:nullptr) >
                   move_heur_basic(s,b,depth, hasTT?&ttBest:nullptr);
        });

        int alpha0=alpha;
        BotMove bestMove=moves[0];
        int bestScore=-1000000000;

        bool first=true;
        for(const auto& m: moves){
            if((nodes & 2047) == 0 && time_up()) break;
            State n=apply_move_fast(s,m);

            int score;
            if(first){
                score=-pvs(n,depth-1,-beta,-alpha,nullptr);
                first=false;
            } else {
                score=-pvs(n,depth-1,-alpha-1,-alpha,nullptr);
                if(score>alpha && score<beta){
                    score=-pvs(n,depth-1,-beta,-alpha,nullptr);
                }
            }

            if(score>bestScore){ bestScore=score; bestMove=m; }
            if(score>alpha) alpha=score;

            if(alpha>=beta){
                if(!m.cap && depth<MAXD){
                    killers[depth][1]=killers[depth][0];
                    killers[depth][0]=m;
                    historyScore[pack_hist(s.turn,m.from,m.to)] += depth*depth*2500;
                }
                break;
            }
        }

        TTLocalEntry ne;
        ne.key=key;
        ne.depth=depth;
        ne.score=bestScore;
        ne.best=bestMove;
        ne.flag=L_EXACT;
        if(bestScore<=alpha0) ne.flag=L_UPPER;
        else if(bestScore>=beta) ne.flag=L_LOWER;
        tt.mp[key]=ne;

        if(outBest) *outBest=bestMove;
        return bestScore;
    }

    BotMove iterative_deepening(const State& root){
        start=std::chrono::steady_clock::now();
        nodes=0;

        std::vector<BotMove> mv;
        gen_moves(root,mv);
        if(mv.empty()) return BotMove{-1,-1,false};

        BotMove best=mv[0];
        int bestScore=signed_eval_side_to_move(root);

        int window=120;
        for(int d=1; d<=24; d++){
            if(time_up()) break;

            int alpha,beta;
            if(d>=2){
                alpha=bestScore-window;
                beta =bestScore+window;
            } else {
                alpha=-1000000000;
                beta =+1000000000;
            }

            BotMove curBest{};
            int score=pvs(root,d,alpha,beta,&curBest);
            if(time_up()) break;

            if(d>=2 && (score<=alpha || score>=beta)){
                score=pvs(root,d,-1000000000,+1000000000,&curBest);
                if(time_up()) break;
            }

            // if we didn't get a valid move (rare), keep old best
            if(curBest.from>=0 && curBest.to>=0) best=curBest;
            bestScore=score;
            window=std::min(300,window+20);
        }
        return best;
    }
};

} // namespace

// ------------------- Engine Impl -------------------
struct Engine::Impl {
    State st{};
    Searcher S{};
    int timeLimitMs = 600; // per-move budget
};

Engine::Engine() {
    init_zob();
    impl = new Impl();

    impl->st.W = 0;
    impl->st.B = 0;
    for(int f=0; f<8; f++){
        impl->st.W |= (1ULL << (8  + f));
        impl->st.B |= (1ULL << (48 + f));
    }
    impl->st.turn = +1;
    impl->st.ep = -1;
}

void Engine::setTimeLimit(int ms){
    // Increase think time for complex endgames
    const int MIN_MS = 50;
    const int MAX_MS = 3000; // Cap at 3s to avoid flagging in 30s match
    impl->timeLimitMs = std::max(MIN_MS, std::min(MAX_MS, (int)(ms * 0.95)));
}

bool Engine::parseSetup(const std::string& setupLine){
    impl->st.W = 0;
    impl->st.B = 0;
    impl->st.turn = +1; // white to move initially
    impl->st.ep = -1;

    // RESET SEARCH MEMORY FOR NEW GAME
    impl->S.tt.clear();
    historyScore.clear();
    for(int d=0; d<MAXD; d++){
        killers[d][0] = BotMove{};
        killers[d][1] = BotMove{};
    }

    std::istringstream iss(setupLine);
    std::string tok;
    iss >> tok; // "Setup"
    while(iss >> tok){
        if(tok.size() < 3) continue;
        char c = tok[0];
        std::string sq = tok.substr(1,2);
        if(sq.size()!=2) continue;
        int s = str_to_sq(sq);
        if(s < 0 || s > 63) continue;
        if(c=='W') impl->st.W |= (1ULL<<s);
        else if(c=='B') impl->st.B |= (1ULL<<s);
    }
    return true;
}

bool Engine::applyMove(const std::string& uci){
    if(uci.size() != 4) return false;

    int from = str_to_sq(uci.substr(0,2));
    int to   = str_to_sq(uci.substr(2,2));
    if(from < 0 || from > 63 || to < 0 || to > 63) return false;

    // --- Determine which side is actually moving by checking the piece on "from"
    const u64 fromMask = 1ULL << from;

    int moverTurn = impl->st.turn; // default to current turn

    // --- Generate moves for the mover side (self-heals if impl->st.turn is desynced)
    State cur = impl->st;
    std::vector<BotMove> moves;
    gen_moves(cur, moves);

    for(const auto& m : moves){
        if(m.from == from && m.to == to){
            // Use the "Mental Model" apply for validation, but we might need
            // to FORCE the result below if the server does something weird.
            impl->st = apply_move_fast(cur, m);
            
            // IMPORTANT: If we are WHITE and just did EP, the 'apply_move_fast'
            // purposely kept the black pawn alive (to match server bug).
            // But if the server actually *removed* it (rare case), we'd desync.
            // So we rely on the "Force Update" block below if needed?
            // Actually, we trust apply_move_fast for now.
            return true;
        }
    }

    // ------------------------------------------------------------
    // EMERGENCY FALLBACK: "FORCE UPDATE"
    // If we reach here, the move was illegal/impossible in our state.
    // BUT the server sent it, so we must obey to avoid desync/resignation.
    // ------------------------------------------------------------
    
    // 1. Resurrect piece at 'from' if missing (fixes "Zombie Pawn" desync)
    u64 f = 1ULL << from;
    if(moverTurn == +1) impl->st.W |= f;
    else                impl->st.B |= f;

    // 2. Kill whatever is at 'to' (fixes "Zombie Blocker" desync)
    u64 t = 1ULL << to;
    impl->st.W &= ~t;
    impl->st.B &= ~t;

    // 3. Execute the Move manually
    if(moverTurn == +1) { impl->st.W &= ~f; impl->st.W |= t; }
    else                { impl->st.B &= ~f; impl->st.B |= t; }

    // 4. Update EP square if double push
    impl->st.ep = -1;
    if (std::abs(to - from) == 16) {
        impl->st.ep = (from + to) / 2;
    }

    // 5. Toggle Turn
    impl->st.turn = -moverTurn;

    return true;
}

std::string Engine::chooseMove(){
    // enforce our per-move time cap no matter what
    impl->S.time_limit_ms = impl->timeLimitMs;

    std::vector<BotMove> legal;
    gen_moves(impl->st, legal);
    if(legal.empty()) return "exit";

    BotMove best = impl->S.iterative_deepening(impl->st);

    if(best.from<0 || best.to<0){
        // emergency fallback: play first legal move immediately
        best = legal[0];
    }

    return mv_to_uci(best);
}

void Engine::print() {
    std::cout << "  +-----------------+\n";
    for (int r = 7; r >= 0; --r) {
        std::cout << (r + 1) << " | ";
        for (int f = 0; f < 8; ++f) {
            int sq = (r << 3) | f;
            u64 mask = 1ULL << sq;

            char c = '.';
            if (impl->st.W & mask) c = 'W';
            else if (impl->st.B & mask) c = 'B';

            std::cout << c << " ";
        }
        std::cout << "|\n";
    }
    std::cout << "  +-----------------+\n";
    std::cout << "    a b c d e f g h\n";
    std::cout << "  Turn: " << (impl->st.turn == 1 ? "White" : "Black") << "\n\n";
}

bool Engine::isGameOver(std::string* winner) const {
    if (!impl) {
        if (winner) *winner = "None";
        return false;
    }

    const State& s = impl->st;

    // Win by reaching last rank or capturing all pawns
    if (white_wins(s)) {
        if (winner) *winner = "White";
        return true;
    }
    if (black_wins(s)) {
        if (winner) *winner = "Black";
        return true;
    }

    // Win by "opponent has no legal moves"
    std::vector<BotMove> moves;
    gen_moves(s, moves);
    if (moves.empty()) {
        if (winner) *winner = (s.turn == +1 ? "Black" : "White");
        return true;
    }

    if (winner) *winner = "None";
    return false;
}

