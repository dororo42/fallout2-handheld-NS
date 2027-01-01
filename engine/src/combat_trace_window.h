#ifndef COMBAT_TRACE_WINDOW_H_
#define COMBAT_TRACE_WINDOW_H_

namespace fallout {

// Tracks the wall-clock span from player end-of-turn input exit to the first
// NPC turn frame, plus accumulated NPC script and AI milliseconds.
// Pure C++ value type (caller supplies millisecond clock) for deterministic tests.
struct CombatTraceWindow {
    unsigned int startMs = 0;
    unsigned int scriptMs = 0;
    unsigned int aiMs = 0;
    bool active = false;

    void reset()
    {
        startMs = 0;
        scriptMs = 0;
        aiMs = 0;
        active = false;
    }

    void beginPlayerTurnEnd(unsigned int nowMs)
    {
        startMs = nowMs;
        scriptMs = 0;
        aiMs = 0;
        active = true;
    }

    void addNpcScriptMs(unsigned int ms)
    {
        if (active) {
            scriptMs += ms;
        }
    }

    void addNpcAiMs(unsigned int ms)
    {
        if (active) {
            aiMs += ms;
        }
    }

    // Consume once only when NOT in the player's own turn loop/run; player-phase
    // animation frames leave the window active for the first NPC turn frame.
    bool consumeReport(unsigned int nowMs, bool inPlayerTurnRun, unsigned int* outTotalMs, unsigned int* outScriptMs, unsigned int* outAiMs)
    {
        if (!active || inPlayerTurnRun) {
            return false;
        }
        if (outTotalMs != nullptr) {
            *outTotalMs = nowMs - startMs;
        }
        if (outScriptMs != nullptr) {
            *outScriptMs = scriptMs;
        }
        if (outAiMs != nullptr) {
            *outAiMs = aiMs;
        }
        active = false;
        return true;
    }
};

} // namespace fallout

#endif // COMBAT_TRACE_WINDOW_H_
