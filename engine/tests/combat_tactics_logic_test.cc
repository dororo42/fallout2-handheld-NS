#include "combat_tactics_logic.h"

#include <stdio.h>
#include <stdlib.h>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                      \
    do {                                                                                 \
        if (!(expr)) {                                                                   \
            fprintf(stderr, "combat_tactics_logic_test:%d: FAILED: %s\n", __LINE__, #expr); \
            return EXIT_FAILURE;                                                         \
        }                                                                                \
    } while (0)

} // namespace

int main()
{
    // Approach step budget calculation.
    CHECK(combatTacticsCalcMaxApproachSteps(4, 5, 4, 1) == 0); // cannot afford attack AP even with free move
    CHECK(combatTacticsCalcMaxApproachSteps(5, 5, 0, 1) == 0);
    CHECK(combatTacticsCalcMaxApproachSteps(5, 5, 4, 1) == 4); // Bonus Move free move adds steps
    CHECK(combatTacticsCalcMaxApproachSteps(10, 5, 2, 1) == 7);
    CHECK(combatTacticsCalcMaxApproachSteps(10, 5, 2, 4) == 1); // crippled leg stepCost = 4
    CHECK(combatTacticsCalcMaxApproachSteps(10, 5, -3, 1) == 5); // negative freeMoveAp clamped to 0
    CHECK(combatTacticsCalcMaxApproachSteps(-1, 5, 4, 1) == 0);
    CHECK(combatTacticsCalcMaxApproachSteps(8, 5, 2, 0) == 5); // non-positive stepCost fallback

    // Auto-combat < 35% HP safety valve.
    CHECK(combatTacticsShouldStopAutoLowHp(34, 100));
    CHECK(!combatTacticsShouldStopAutoLowHp(35, 100));
    CHECK(combatTacticsShouldStopAutoLowHp(0, 0));
    CHECK(combatTacticsShouldStopAutoLowHp(-5, 100));
    CHECK(combatTacticsShouldStopAutoLowHp(10, 30)); // 33.3% < 35%
    CHECK(!combatTacticsShouldStopAutoLowHp(11, 30)); // 36.7% >= 35%
    CHECK(combatTacticsShouldStopAutoLowHp(6, 20)); // 30% < 35%
    CHECK(!combatTacticsShouldStopAutoLowHp(7, 20)); // exact 35% boundary

    // Quick Meds AP cost respects Quick Pockets rank.
    CHECK(combatTacticsQuickMedApCost(0) == 4);
    CHECK(combatTacticsQuickMedApCost(1) == 2);
    CHECK(combatTacticsQuickMedApCost(2) == 0);
    CHECK(combatTacticsQuickMedApCost(5) == 0); // excess rank clamps at 0
    CHECK(combatTacticsQuickMedApCost(-2) == 4); // negative rank clamps at 0

    // EndTurn two-tap confirmation state machine (CMB-07).
    EndTurnConfirmState confirm;
    CHECK(!confirm.isArmed(1000));
    CHECK(!confirm.armOrConfirm(1000, 2500)); // first tap arms
    CHECK(confirm.isArmed(2000, 2500));
    CHECK(confirm.armOrConfirm(3000, 2500));  // second tap within 2500ms confirms & disarms
    CHECK(!confirm.isArmed(3100, 2500));

    CHECK(!confirm.armOrConfirm(4000, 2500)); // re-arm
    CHECK(!confirm.isArmed(7000, 2500));      // expired after >2500ms
    CHECK(!confirm.armOrConfirm(7000, 2500)); // expired tap re-arms instead of firing
    CHECK(confirm.isArmed(7100, 2500));
    confirm.reset();
    CHECK(!confirm.isArmed(7200, 2500));

    // Unsigned 32-bit tick wraparound safety:
    CHECK(!confirm.armOrConfirm(0xFFFFF800u, 2500));
    CHECK(confirm.isArmed(0x00000100u, 2500)); // elapsed = 0x900 = 2304ms <= 2500ms
    CHECK(confirm.armOrConfirm(0x00000100u, 2500));
    CHECK(!confirm.isArmed(0x00000101u, 2500));
    CHECK(!confirm.armOrConfirm(0xFFFFF800u, 2500));
    CHECK(!confirm.isArmed(0x00000300u, 2500)); // elapsed = 0xB00 = 2816ms > 2500ms

    // Style-specific low-HP thresholds and overflow safety with large HP pools.
    CHECK(combatTacticsShouldStopAutoLowHp(19, 100, 20));
    CHECK(!combatTacticsShouldStopAutoLowHp(20, 100, 20));
    CHECK(combatTacticsShouldStopAutoLowHp(54, 100, 55));
    CHECK(!combatTacticsShouldStopAutoLowHp(55, 100, 55));
    CHECK(combatTacticsShouldStopAutoLowHp(29, 100, 30));
    CHECK(!combatTacticsShouldStopAutoLowHp(30, 100, 30));
    CHECK(combatTacticsShouldStopAutoLowHp(49, 100, 50));
    CHECK(!combatTacticsShouldStopAutoLowHp(50, 100, 50));
    CHECK(!combatTacticsShouldStopAutoLowHp(0, 100, 0));
    // 30,000,000 is 30% of 100,000,000 (< 35% -> true) and 35,000,000 is exactly 35% (false);
    // values chosen so int32 multiplication (hp * 100 or max * 35) would overflow int32.
    CHECK(combatTacticsShouldStopAutoLowHp(30000000, 100000000, 35));
    CHECK(!combatTacticsShouldStopAutoLowHp(35000000, 100000000, 35));

    printf("combat_tactics_logic_test: ok\n");
    return EXIT_SUCCESS;
}
