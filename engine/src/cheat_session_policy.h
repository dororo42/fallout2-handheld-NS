#ifndef FALLOUT_CHEAT_SESSION_POLICY_H_
#define FALLOUT_CHEAT_SESSION_POLICY_H_

#include <vector>

namespace fallout {

// Reputation / GVAR / kill-counter / fuel fields tracked together by session
// snapshot Capture, HasSessionChanges and Revert so they cannot drift apart.
struct CheatSessionFlags {
    int playerKarmaGvar = 0;
    std::vector<int> karmaTierFlags;
    int childkillerGvar = 0;
    int partyChildkillerGvar = 0;
    int childKillsCount = 0;
    int slaverGvar = 0;
    int berserkerGvar = 0;
    int goodMonsterGvar = 0;
    std::vector<int> townReps;
    int carFuel = 0;
};

inline bool cheatSessionFlagsEqual(const CheatSessionFlags& a, const CheatSessionFlags& b)
{
    return a.playerKarmaGvar == b.playerKarmaGvar
        && a.karmaTierFlags == b.karmaTierFlags
        && a.childkillerGvar == b.childkillerGvar
        && a.partyChildkillerGvar == b.partyChildkillerGvar
        && a.childKillsCount == b.childKillsCount
        && a.slaverGvar == b.slaverGvar
        && a.berserkerGvar == b.berserkerGvar
        && a.goodMonsterGvar == b.goodMonsterGvar
        && a.townReps == b.townReps
        && a.carFuel == b.carFuel;
}

} // namespace fallout

#endif /* FALLOUT_CHEAT_SESSION_POLICY_H_ */
