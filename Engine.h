#pragma once
#include <string>

class Engine {
public:
    Engine();

    // Tournament protocol helpers
    bool parseSetup(const std::string& line);   // "Setup Wa2 Wb2 ... Bb7 ..."
    void setTimeLimit(int millis);             // per-move time budget (ms)
    std::string chooseMove();                  // returns UCI like "a2a3" (does NOT apply)
    bool applyMove(const std::string& uci);    // validates + applies if legal, returns false if illegal

    // NEW: Visualization for Human/Local modes
    void print(); 
 bool isGameOver(std::string* winner = nullptr) const;
private:
    int timeLimitMs = 600;
    // opaque internal state lives in Engine.cpp only
    struct Impl;
    Impl* impl = nullptr;
};