#include "combat_trace_window.h"

#include <stdio.h>
#include <stdlib.h>

using namespace fallout;

static int gFailures = 0;

#define CHECK(expr)                                                                                 \
    do {                                                                                            \
        if (!(expr)) {                                                                              \
            fprintf(stderr, "combat_trace_window_test:%d: FAILED: %s\n", __LINE__, #expr);           \
            ++gFailures;                                                                            \
        }                                                                                           \
    } while (0)

int main()
{
    CombatTraceWindow win;

    unsigned int total = 0, script = 0, ai = 0;
    // Inactive window never reports.
    CHECK(!win.consumeReport(100, false, &total, &script, &ai));

    // Player ends turn at t=1000 ms.
    win.beginPlayerTurnEnd(1000);
    // During the player's own post-input _combat_turn_run (animation tail), the
    // window must NOT be consumed yet; it must still be pending for NPC turns.
    CHECK(!win.consumeReport(1010, true, &total, &script, &ai));

    // NPC script and AI time accumulate during the handover.
    win.addNpcScriptMs(20);
    win.addNpcAiMs(35);

    // First NPC turn frame at t=1125 ms -> reports once with total 125, script 20, ai 35.
    CHECK(win.consumeReport(1125, false, &total, &script, &ai));
    CHECK(total == 125);
    CHECK(script == 20);
    CHECK(ai == 35);

    // Already consumed: must not fire a second time and ignores late additions.
    win.addNpcScriptMs(999);
    CHECK(!win.consumeReport(1300, false, &total, &script, &ai));

    // Wrap-around of millisecond clock (unsigned delta) and reset behavior.
    win.beginPlayerTurnEnd(0xFFFFFFF0u);
    CHECK(!win.consumeReport(10, true, &total, &script, &ai));
    CHECK(win.consumeReport(40, false, &total, &script, &ai));
    CHECK(total == 56u); // (0x100000000 - 0xFFFFFFF0) + 40 = 16 + 40

    win.beginPlayerTurnEnd(5000);
    win.reset();
    CHECK(!win.consumeReport(5050, false, &total, &script, &ai));

    if (gFailures != 0) {
        fprintf(stderr, "combat_trace_window_test: %d check(s) FAILED\n", gFailures);
        return EXIT_FAILURE;
    }
    printf("combat_trace_window_test: ok\n");
    return EXIT_SUCCESS;
}
