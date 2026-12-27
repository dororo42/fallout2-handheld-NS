#include "quest_guidance_logic.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace fallout;

// ============================================================================
// MockQuestWorld: In-Memory Read-Only World Harness for Tier 1 Benchmarks
// ============================================================================

struct MockQuestWorld {
    std::unordered_map<int, int> gvars;
    std::unordered_map<int, int> mvars;
    std::unordered_map<uint64_t, int> lvars;
    std::unordered_map<int, int> stats;
    std::unordered_map<int, int> skills;
    std::unordered_map<int, int> items;
    std::unordered_map<int, int> perks;
    std::unordered_map<int, bool> areaKnown;
    int level = 6;
    int karma = 0;
    int timeHour = 12;

    static uint64_t lvarKey(int objId, int idx)
    {
        return (static_cast<uint64_t>(static_cast<uint32_t>(objId)) << 32)
            | static_cast<uint64_t>(static_cast<uint32_t>(idx));
    }

    void reset()
    {
        gvars.clear();
        mvars.clear();
        lvars.clear();
        stats.clear();
        skills.clear();
        items.clear();
        perks.clear();
        areaKnown.clear();
        level = 6;
        karma = 0;
        timeHour = 12;
        stats[4] = 6; // Default STAT_IQ = 6
    }

    void setLvar(int objId, int idx, int val) { lvars[lvarKey(objId, idx)] = val; }

    QuestEvalCallbacks makeCallbacks()
    {
        QuestEvalCallbacks cb;
        cb.userData = this;
        cb.getGvar = [](void* ud, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->gvars.find(idx);
            return it != w->gvars.end() ? it->second : 0;
        };
        cb.getMvar = [](void* ud, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->mvars.find(idx);
            return it != w->mvars.end() ? it->second : 0;
        };
        cb.getLvar = [](void* ud, int objId, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->lvars.find(lvarKey(objId, idx));
            return it != w->lvars.end() ? it->second : 0;
        };
        cb.getStat = [](void* ud, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->stats.find(idx);
            return it != w->stats.end() ? it->second : 5;
        };
        cb.getSkill = [](void* ud, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->skills.find(idx);
            return it != w->skills.end() ? it->second : 40;
        };
        cb.getItemCount = [](void* ud, int pid) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->items.find(pid);
            return it != w->items.end() ? it->second : 0;
        };
        cb.getPartyItemCount = cb.getItemCount;
        cb.getPerkRank = [](void* ud, int idx) -> int {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->perks.find(idx);
            return it != w->perks.end() ? it->second : 0;
        };
        cb.getLevel = [](void* ud) -> int { return static_cast<MockQuestWorld*>(ud)->level; };
        cb.getKarma = [](void* ud) -> int { return static_cast<MockQuestWorld*>(ud)->karma; };
        cb.getTimeHour = [](void* ud) -> int { return static_cast<MockQuestWorld*>(ud)->timeHour; };
        cb.isAreaKnown = [](void* ud, int areaId) -> bool {
            auto* w = static_cast<MockQuestWorld*>(ud);
            auto it = w->areaKnown.find(areaId);
            return it != w->areaKnown.end() ? it->second : false;
        };
        return cb;
    }
};

// ============================================================================
// Built-In Self-Test Fixtures (Wave 1 CTest Mode before Full 157 DB exists)
// ============================================================================

std::string buildBuiltinPortalsFixture()
{
    return
        "# MapPortals v1 (Builtin Tier-1 Self-Test Fixture)\n"
        "M 4 0 0\n"
        "M 5 0 0\n"
        "M 6 1 0\n"
        "M 7 1 0\n"
        "M 8 1 0\n"
        "M 9 2 0\n"
        "M 10 2 0\n"
        "M 12 23 0\n"
        "M 15 4 0\n"
        "M 16 4 0\n"
        "M 18 3 0\n"
        "M 19 3 0\n"
        "M 21 3 0\n"
        "M 22 3 0\n"
        "M 24 20 0\n"
        "M 25 20 0\n"
        "M 54 7 0\n"
        "M 55 7 0\n"
        "M 109 15 0\n"
        "M 135 14 0\n"
        "M 136 14 0\n"
        "M 137 14 0\n"
        "M 140 14 0\n"
        "M 151 17 1\n"
        "M 169 14 1\n"
        "M 170 19 1\n"
        "\n"
        "# Arroyo\n"
        "E 4 0 -1 0 6 24000 0 -1 -1 0\n"
        "E 4 0 5 0 0 23000 0 -1 -1 0\n"
        "E 5 0 4 0 0 18000 0 -1 -1 0\n"
        "E 5 0 -1 0 6 24100 0 -1 -1 0\n"
        "# Den\n"
        "E 6 0 -1 0 6 24200 0 -1 -1 0\n"
        "E 6 0 7 0 0 21000 0 -1 -1 0\n"
        "E 7 0 6 0 0 21001 0 -1 -1 0\n"
        "E 7 0 8 0 0 21002 0 -1 -1 0\n"
        "E 7 0 -1 0 6 24210 0 -1 -1 0\n"
        "E 8 0 7 0 0 21003 0 -1 -1 0\n"
        "E 8 0 -1 0 6 24220 0 -1 -1 0\n"
        "# Klamath & Toxic Caves\n"
        "E 9 0 -1 0 6 24510 0 -1 -1 0\n"
        "E 9 0 10 0 0 22000 0 -1 -1 0\n"
        "E 10 0 9 0 0 22001 0 -1 -1 0\n"
        "E 10 0 -1 0 6 24520 0 -1 -1 0\n"
        "E 12 0 -1 0 6 25000 0 -1 -1 0\n"
        "E 12 0 12 1 3 20879 33554791 -1 -1 0\n"
        "E 12 1 12 0 2 20880 33554792 -1 -1 0\n"
        "E 12 1 12 2 4 15654 33555300 13 1 0 gvar(240)>=1 | gvar(601)>=1\n"
        "E 12 2 12 1 4 14480 33555300 13 0 0\n"
        "# Vault City\n"
        "E 15 0 -1 0 6 24300 0 -1 -1 0\n"
        "E 15 0 16 0 0 21500 0 -1 -1 0\n"
        "E 16 0 15 0 0 21501 0 -1 -1 0\n"
        "E 16 0 -1 0 6 24310 0 -1 -1 0\n"
        "# Modoc & Ghost Farm (with shitter escape script portal)\n"
        "E 18 0 -1 0 6 24400 0 -1 -1 0\n"
        "E 18 0 19 0 0 21200 0 -1 -1 0\n"
        "E 19 0 18 0 0 21201 0 -1 -1 0\n"
        "E 19 0 -1 0 6 24410 0 -1 -1 0\n"
        "E 19 0 21 0 0 21202 0 -1 -1 0\n"
        "E 21 0 19 0 0 21203 0 -1 -1 0\n"
        "E 21 0 -1 0 6 24420 0 -1 -1 0\n"
        "E 18 0 22 0 5 18100 0 -1 -1 0\n"
        "E 22 0 18 0 5 18101 0 -1 -1 0\n"
        "E 24 0 -1 0 6 24450 0 -1 -1 0\n"
        "E 24 0 25 0 5 19600 0 -1 -1 0\n"
        "E 25 0 24 0 5 19601 0 -1 -1 0\n"
        "# New Reno\n"
        "E 54 0 -1 0 6 24600 0 -1 -1 0\n"
        "E 54 0 55 0 0 22500 0 -1 -1 0\n"
        "E 55 0 54 0 0 22501 0 -1 -1 0\n"
        "E 55 0 -1 0 6 24610 0 -1 -1 0\n"
        "E 55 0 55 1 1 26700 0 -1 -1 0\n"
        "E 55 1 55 0 1 26701 0 -1 -1 0\n"
        "# Navarro\n"
        "E 109 0 -1 0 6 24700 0 -1 -1 0\n"
        "E 109 0 109 1 4 17000 33555301 19 1 0\n"
        "E 109 1 109 0 4 17001 33555301 19 0 0\n"
        "# San Francisco\n"
        "E 135 0 136 0 0 22600 0 -1 -1 0\n"
        "E 136 0 135 0 0 22601 0 -1 -1 0\n"
        "E 136 0 137 0 0 22602 0 -1 -1 0\n"
        "E 136 0 -1 0 6 24800 0 -1 -1 0\n"
        "E 137 0 136 0 0 22603 0 -1 -1 0\n"
        "E 137 0 140 0 0 22604 0 -1 -1 0\n"
        "E 137 0 -1 0 6 24810 0 -1 -1 0\n"
        "E 140 0 137 0 0 22605 0 -1 -1 0\n"
        "E 140 0 -1 0 6 24820 0 -1 -1 0\n"
        "# RPU Expansion Maps (Abbey 151, SF Sub 169, EPA 170)\n"
        "E 151 0 -1 0 6 24900 0 -1 -1 1\n"
        "E 136 0 169 1 5 22700 0 -1 -1 1\n"
        "E 169 1 136 0 5 22701 0 -1 -1 1\n"
        "E 170 0 -1 0 6 24910 0 -1 -1 1\n"
        "E 170 0 170 1 4 16200 33555305 24 1 1\n"
        "E 170 1 170 0 4 16201 33555305 24 0 1\n";
}

std::string buildBuiltinQuestsFixture()
{
    return
        "[Header]\n"
        "version=1\n\n"
        "[Quest.ArroyoPlants]\n"
        "location_msg=1500\n"
        "gvar=102\n"
        "display_val=1\n"
        "completed_val=2\n"
        "rpu_only=0\n"
        "town_enemy_gvar=7\n"
        "hostile_lvar=5\n"
        "giver_map=4\n"
        "giver_elev=0\n"
        "giver_script=12\n"
        "giver_pid=16777220\n"
        "giver_tile=18100\n"
        "giver_cond=gvar(102)==0 & stat(4)>=4\n"
        "stage1_cond=gvar(102)==1\n"
        "stage1_mode=multi_target\n"
        "stage1_city=0\n"
        "stage1_map=4\n"
        "stage1_elev=0\n"
        "stage1_script=15\n"
        "stage1_tile=18300\n"
        "stage1_turnin_map=4\n"
        "stage1_turnin_elev=0\n"
        "stage1_turnin_script=12\n"
        "stage1_turnin_pid=16777220\n"
        "stage1_turnin_tile=18100\n"
        "stage1_ready_to_turnin=0\n\n"
        "[Quest.KlamathSmiley]\n"
        "location_msg=1502\n"
        "gvar=197\n"
        "display_val=1\n"
        "completed_val=2\n"
        "rpu_only=0\n"
        "town_enemy_gvar=68\n"
        "hostile_lvar=5\n"
        "completed_cond=gvar(197)==2 | gvar(197)==3\n"
        "failed_cond=gvar(197)==4 | gvar(205)!=0\n"
        "giver_map=9\n"
        "giver_elev=0\n"
        "giver_script=76\n"
        "giver_pid=16777275\n"
        "giver_tile=22885\n"
        "giver_cond=gvar(197)==0 & stat(4)>=4 & lvar(5)==0\n"
        "stage1_cond=gvar(197)==1\n"
        "stage1_mode=exact\n"
        "stage1_city=23\n"
        "stage1_map=12\n"
        "stage1_elev=1\n"
        "stage1_script=82\n"
        "stage1_pid=16777311\n"
        "stage1_tile=18651\n"
        "stage1_turnin_map=9\n"
        "stage1_turnin_elev=0\n"
        "stage1_turnin_script=76\n"
        "stage1_turnin_pid=16777275\n"
        "stage1_turnin_tile=22885\n"
        "stage1_ready_to_turnin=0\n\n"
        "[Quest.ModocFarrelWatch]\n"
        "location_msg=1503\n"
        "gvar=106\n"
        "display_val=4\n"
        "completed_val=7\n"
        "rpu_only=0\n"
        "hostile_lvar=4\n"
        "failed_cond=gvar(106)==3 | gvar(105)>=7\n"
        "giver_map=19\n"
        "giver_elev=0\n"
        "giver_script=99\n"
        "giver_pid=16777279\n"
        "giver_tile=25088\n"
        "giver_cond=gvar(106)==0 & gvar(105)==0 & stat(4)>=4 & lvar(4)==0\n"
        "stage1_cond=gvar(106)>=4 & gvar(106)<7\n"
        "stage1_mode=radius\n"
        "stage1_city=3\n"
        "stage1_map=22\n"
        "stage1_elev=0\n"
        "stage1_tile=9901\n"
        "stage1_radius=10\n"
        "stage1_turnin_map=19\n"
        "stage1_turnin_elev=0\n"
        "stage1_turnin_script=99\n"
        "stage1_turnin_pid=16777279\n"
        "stage1_turnin_tile=25088\n"
        "stage1_ready_to_turnin=0\n"
        "stage2_cond=gvar(106)>=4 & gvar(106)<7 & item(257)>=1\n"
        "stage2_mode=exact\n"
        "stage2_city=3\n"
        "stage2_map=19\n"
        "stage2_elev=0\n"
        "stage2_script=99\n"
        "stage2_pid=16777279\n"
        "stage2_tile=25088\n"
        "stage2_ready_to_turnin=1\n\n"
        "[Quest.ModocFarrelGarden]\n"
        "location_msg=1503\n"
        "gvar=110\n"
        "display_val=4\n"
        "completed_val=7\n"
        "rpu_only=0\n"
        "hostile_lvar=4\n"
        "failed_cond=gvar(110)==3\n"
        "giver_map=19\n"
        "giver_elev=0\n"
        "giver_script=99\n"
        "giver_pid=16777279\n"
        "giver_tile=25088\n"
        "giver_cond=gvar(110)==0 & stat(4)>=4 & lvar(4)==0\n"
        "stage1_cond=gvar(110)>=4 & gvar(110)<7 & gvar_nbit(297, 0x80000000)\n"
        "stage1_mode=multi_target\n"
        "stage1_city=3\n"
        "stage1_map=21\n"
        "stage1_elev=0\n"
        "stage1_script=578\n"
        "stage1_tile=17098\n"
        "stage1_turnin_map=19\n"
        "stage1_turnin_elev=0\n"
        "stage1_turnin_script=99\n"
        "stage1_turnin_pid=16777279\n"
        "stage1_turnin_tile=25088\n"
        "stage1_ready_to_turnin=0\n"
        "stage2_cond=gvar(110)>=4 & gvar(110)<7 & gvar_bit(297, 0x80000000)\n"
        "stage2_mode=exact\n"
        "stage2_city=3\n"
        "stage2_map=19\n"
        "stage2_elev=0\n"
        "stage2_script=99\n"
        "stage2_pid=16777279\n"
        "stage2_tile=25088\n"
        "stage2_ready_to_turnin=1\n\n"
        "[Quest.DenAnnaLocket]\n"
        "location_msg=1501\n"
        "gvar=551\n"
        "display_val=1\n"
        "completed_val=2\n"
        "rpu_only=0\n"
        "town_enemy_gvar=14\n"
        "giver_map=6\n"
        "giver_elev=0\n"
        "giver_script=48\n"
        "giver_pid=16777245\n"
        "giver_tile=28105\n"
        "giver_cond=gvar(551)==0 & stat(4)>=4\n"
        "stage1_cond=gvar(551)==1\n"
        "stage1_mode=exact\n"
        "stage1_city=1\n"
        "stage1_map=6\n"
        "stage1_elev=0\n"
        "stage1_script=40\n"
        "stage1_pid=16777250\n"
        "stage1_tile=23867\n"
        "stage1_turnin_map=6\n"
        "stage1_turnin_elev=0\n"
        "stage1_turnin_script=48\n"
        "stage1_turnin_pid=16777245\n"
        "stage1_turnin_tile=28105\n"
        "stage1_ready_to_turnin=0\n"
        "stage2_cond=gvar(551)==1 & item(252)>=1\n"
        "stage2_mode=exact\n"
        "stage2_city=1\n"
        "stage2_map=6\n"
        "stage2_elev=0\n"
        "stage2_script=48\n"
        "stage2_pid=16777245\n"
        "stage2_tile=28105\n"
        "stage2_ready_to_turnin=1\n\n"
        "[Quest.DenGangwar1]\n"
        "location_msg=1501\n"
        "gvar=454\n"
        "display_val=1\n"
        "completed_val=2\n"
        "rpu_only=0\n"
        "town_enemy_gvar=14\n"
        "giver_map=6\n"
        "giver_elev=0\n"
        "giver_script=909\n"
        "giver_pid=16777257\n"
        "giver_tile=21514\n"
        "giver_cond=gvar(454)==0 & stat(4)>=4\n"
        "stage1_cond=gvar(454)==1\n"
        "stage1_mode=exact\n"
        "stage1_city=1\n"
        "stage1_map=7\n"
        "stage1_elev=0\n"
        "stage1_script=910\n"
        "stage1_tile=22535\n"
        "stage1_ready_to_turnin=0\n\n"
        "[Quest.DenGangwar2]\n"
        "location_msg=1501\n"
        "gvar=454\n"
        "display_val=2\n"
        "completed_val=3\n"
        "rpu_only=0\n"
        "stage1_cond=gvar(454)==2\n"
        "stage1_mode=exact\n"
        "stage1_city=1\n"
        "stage1_map=7\n"
        "stage1_elev=0\n"
        "stage1_script=45\n"
        "stage1_tile=15278\n"
        "stage1_ready_to_turnin=1\n\n"
        "[Quest.DenGangwar3]\n"
        "location_msg=1501\n"
        "gvar=454\n"
        "display_val=4\n"
        "completed_val=5\n"
        "rpu_only=0\n"
        "stage1_cond=gvar(454)==4\n"
        "stage1_mode=exact\n"
        "stage1_city=1\n"
        "stage1_map=7\n"
        "stage1_elev=0\n"
        "stage1_script=910\n"
        "stage1_pid=16777256\n"
        "stage1_tile=24534\n"
        "stage1_ready_to_turnin=0\n\n"
        "[Quest.DenGangwar4]\n"
        "location_msg=1501\n"
        "gvar=454\n"
        "display_val=6\n"
        "completed_val=7\n"
        "rpu_only=0\n"
        "stage1_cond=gvar(454)==6\n"
        "stage1_mode=exact\n"
        "stage1_city=1\n"
        "stage1_map=6\n"
        "stage1_elev=0\n"
        "stage1_script=909\n"
        "stage1_pid=16777257\n"
        "stage1_tile=21514\n"
        "stage1_ready_to_turnin=1\n\n"
        "[Quest.ModocGhostFarm]\n"
        "location_msg=1503\n"
        "gvar=631\n"
        "display_val=1\n"
        "completed_val=4\n"
        "rpu_only=0\n"
        "giver_map=18\n"
        "giver_elev=0\n"
        "giver_script=200\n"
        "giver_tile=19100\n"
        "giver_cond=gvar(631)==0 & stat(4)>=4\n"
        "stage1_cond=gvar(631)==1\n"
        "stage1_mode=radius\n"
        "stage1_city=20\n"
        "stage1_map=24\n"
        "stage1_elev=0\n"
        "stage1_tile=19500\n"
        "stage1_radius=12\n"
        "stage1_ready_to_turnin=0\n"
        "stage2_cond=gvar(631)==2\n"
        "stage2_mode=exact\n"
        "stage2_city=3\n"
        "stage2_map=18\n"
        "stage2_elev=0\n"
        "stage2_script=200\n"
        "stage2_tile=19100\n"
        "stage2_ready_to_turnin=1\n\n"
        "[Quest.NewRenoTribute]\n"
        "location_msg=1507\n"
        "gvar=316\n"
        "display_val=1\n"
        "completed_val=3\n"
        "rpu_only=0\n"
        "completed_cond=gvar(316)==7\n"
        "failed_cond=gvar(316)==4 | gvar_bit(251, 1) | gvar_bit(315, 0x200) | gvar_bit(315, 8) | gvar(592)!=0\n"
        "active_cond=gvar(316)>=1 & gvar(316)<7 & gvar(316)!=4\n"
        "giver_map=55\n"
        "giver_elev=1\n"
        "giver_script=442\n"
        "giver_pid=16777636\n"
        "giver_tile=26708\n"
        "giver_cond=gvar(316)==0 & gvar(312)==4 & stat(4)>=4 & gvar_bit(315, 0x80) & lvar_nbit(5, 2)\n"
        "stage1_cond=gvar(316)==1\n"
        "stage1_mode=exact\n"
        "stage1_city=7\n"
        "stage1_map=55\n"
        "stage1_elev=1\n"
        "stage1_script=434\n"
        "stage1_pid=16777637\n"
        "stage1_tile=27117\n"
        "stage1_ready_to_turnin=1\n"
        "stage2_cond=gvar(316)==6\n"
        "stage2_mode=exact\n"
        "stage2_city=7\n"
        "stage2_map=55\n"
        "stage2_elev=1\n"
        "stage2_script=442\n"
        "stage2_pid=16777636\n"
        "stage2_tile=26708\n"
        "stage2_ready_to_turnin=1\n\n"
        "[Quest.SanFranElron]\n"
        "location_msg=1514\n"
        "gvar=366\n"
        "display_val=32\n"
        "completed_val=64\n"
        "rpu_only=0\n"
        "active_cond=gvar_bit(366, 32)\n"
        "completed_cond=gvar_bit(366, 64)\n"
        "stage1_cond=gvar_bit(366, 32) & gvar_nbit(366, 64)\n"
        "stage1_mode=exact\n"
        "stage1_city=14\n"
        "stage1_map=140\n"
        "stage1_elev=0\n"
        "stage1_script=850\n"
        "stage1_tile=18900\n"
        "stage1_ready_to_turnin=1\n\n"
        "[Quest.RpuAbbeyLibrary]\n"
        "location_msg=1517\n"
        "gvar=740\n"
        "display_val=1\n"
        "completed_val=2\n"
        "rpu_only=1\n"
        "giver_map=151\n"
        "giver_elev=0\n"
        "giver_script=1350\n"
        "giver_tile=19100\n"
        "giver_cond=gvar(740)==0 & stat(4)>=4\n"
        "stage1_cond=gvar(740)==1\n"
        "stage1_mode=exact\n"
        "stage1_city=17\n"
        "stage1_map=170\n"
        "stage1_elev=1\n"
        "stage1_script=1380\n"
        "stage1_tile=19200\n"
        "stage1_ready_to_turnin=1\n";
}

// ============================================================================
// AST Constraint Synthesizer for Suite B1 (All-Quest Lifecycle Replay)
// ============================================================================

struct VarConstraint {
    bool hasMin = false;
    int32_t minVal = std::numeric_limits<int32_t>::min();
    bool hasMax = false;
    int32_t maxVal = std::numeric_limits<int32_t>::max();
    uint32_t mustBits = 0;
    uint32_t forbidBits = 0;
    std::vector<int32_t> neqVals;
};

struct ConstraintKey {
    ExprValueSource src = ExprValueSource::Gvar;
    int32_t arg = 0;
    bool operator==(const ConstraintKey& o) const { return src == o.src && arg == o.arg; }
};

struct ConstraintMap {
    std::vector<std::pair<ConstraintKey, VarConstraint>> entries;

    VarConstraint& get(ExprValueSource src, int32_t arg)
    {
        for (auto& kv : entries) {
            if (kv.first.src == src && kv.first.arg == arg) {
                return kv.second;
            }
        }
        entries.push_back({ { src, arg }, VarConstraint {} });
        return entries.back().second;
    }
};

ExprCmpOp invertCmpOp(ExprCmpOp op)
{
    switch (op) {
    case ExprCmpOp::Eq: return ExprCmpOp::Ne;
    case ExprCmpOp::Ne: return ExprCmpOp::Eq;
    case ExprCmpOp::Ge: return ExprCmpOp::Lt;
    case ExprCmpOp::Le: return ExprCmpOp::Gt;
    case ExprCmpOp::Gt: return ExprCmpOp::Le;
    case ExprCmpOp::Lt: return ExprCmpOp::Ge;
    }
    return ExprCmpOp::Ne;
}

void collectConstraintsRec(
    const std::vector<ExprNode>& pool,
    int32_t idx,
    bool desired,
    ConstraintMap* cmap,
    int* outMapHint,
    int* outElevHint,
    int depth)
{
    if (depth > kQuestMaxExprDepth || idx < 0 || static_cast<size_t>(idx) >= pool.size()) {
        return;
    }
    const ExprNode& n = pool[static_cast<size_t>(idx)];
    switch (n.kind) {
    case ExprNodeKind::ConstBool:
    case ExprNodeKind::NpcAlive:
        return;
    case ExprNodeKind::Not:
        collectConstraintsRec(pool, n.left, !desired, cmap, outMapHint, outElevHint, depth + 1);
        return;
    case ExprNodeKind::And:
        if (desired) {
            collectConstraintsRec(pool, n.left, true, cmap, outMapHint, outElevHint, depth + 1);
            collectConstraintsRec(pool, n.right, true, cmap, outMapHint, outElevHint, depth + 1);
        } else {
            collectConstraintsRec(pool, n.left, false, cmap, outMapHint, outElevHint, depth + 1);
        }
        return;
    case ExprNodeKind::Or:
        if (desired) {
            collectConstraintsRec(pool, n.left, true, cmap, outMapHint, outElevHint, depth + 1);
        } else {
            collectConstraintsRec(pool, n.left, false, cmap, outMapHint, outElevHint, depth + 1);
            collectConstraintsRec(pool, n.right, false, cmap, outMapHint, outElevHint, depth + 1);
        }
        return;
    case ExprNodeKind::Compare: {
        ExprCmpOp op = desired ? n.cmpOp : invertCmpOp(n.cmpOp);
        VarConstraint& vc = cmap->get(n.source, n.arg);
        switch (op) {
        case ExprCmpOp::Eq:
            vc.hasMin = true;
            vc.minVal = n.rhsValue;
            vc.hasMax = true;
            vc.maxVal = n.rhsValue;
            break;
        case ExprCmpOp::Ne:
            vc.neqVals.push_back(n.rhsValue);
            break;
        case ExprCmpOp::Ge:
            if (!vc.hasMin || n.rhsValue > vc.minVal) {
                vc.hasMin = true;
                vc.minVal = n.rhsValue;
            }
            break;
        case ExprCmpOp::Gt: {
            int32_t lb = (n.rhsValue < std::numeric_limits<int32_t>::max()) ? (n.rhsValue + 1) : n.rhsValue;
            if (!vc.hasMin || lb > vc.minVal) {
                vc.hasMin = true;
                vc.minVal = lb;
            }
            break;
        }
        case ExprCmpOp::Le:
            if (!vc.hasMax || n.rhsValue < vc.maxVal) {
                vc.hasMax = true;
                vc.maxVal = n.rhsValue;
            }
            break;
        case ExprCmpOp::Lt: {
            int32_t ub = (n.rhsValue > std::numeric_limits<int32_t>::min()) ? (n.rhsValue - 1) : n.rhsValue;
            if (!vc.hasMax || ub < vc.maxVal) {
                vc.hasMax = true;
                vc.maxVal = ub;
            }
            break;
        }
        }
        return;
    }
    case ExprNodeKind::BitTest: {
        bool wantBitSet = desired ? !n.flag : n.flag;
        VarConstraint& vc = cmap->get(n.source, n.arg);
        if (wantBitSet) {
            // Set lowest bit of mask (or whole mask) so bit test is satisfied.
            uint32_t lowest = n.bitMask & (~n.bitMask + 1u);
            vc.mustBits |= (lowest != 0u ? lowest : n.bitMask);
        } else {
            vc.forbidBits |= n.bitMask;
        }
        return;
    }
    case ExprNodeKind::MapIs:
        if (desired && outMapHint != nullptr) {
            *outMapHint = n.arg;
        }
        return;
    case ExprNodeKind::ElevIs:
        if (desired && outElevHint != nullptr) {
            *outElevHint = n.arg;
        }
        return;
    }
}

void applyConstraintsToWorld(const ConstraintMap& cmap, MockQuestWorld* w, int subjectObjId)
{
    for (const auto& kv : cmap.entries) {
        const ConstraintKey& key = kv.first;
        const VarConstraint& vc = kv.second;

        int32_t val = 0;
        if (vc.hasMin && vc.hasMax) {
            val = vc.minVal;
        } else if (vc.hasMin) {
            val = vc.minVal;
        } else if (vc.hasMax) {
            val = std::min<int32_t>(0, vc.maxVal);
        } else {
            val = 0;
        }

        if (vc.mustBits != 0u || vc.forbidBits != 0u) {
            uint32_t u = static_cast<uint32_t>(val);
            u |= vc.mustBits;
            u &= ~vc.forbidBits;
            val = static_cast<int32_t>(u);
        }

        for (int tries = 0; tries < 8; ++tries) {
            bool collides = false;
            for (int32_t bad : vc.neqVals) {
                if (val == bad) {
                    collides = true;
                    break;
                }
            }
            if (!collides) {
                break;
            }
            if (val < std::numeric_limits<int32_t>::max()) {
                ++val;
            }
        }

        switch (key.src) {
        case ExprValueSource::Gvar:
            w->gvars[key.arg] = val;
            break;
        case ExprValueSource::Mvar:
            w->mvars[key.arg] = val;
            break;
        case ExprValueSource::Lvar:
            w->setLvar(subjectObjId, key.arg, val);
            break;
        case ExprValueSource::Stat:
            w->stats[key.arg] = val;
            break;
        case ExprValueSource::Skill:
            w->skills[key.arg] = val;
            break;
        case ExprValueSource::Item:
        case ExprValueSource::PartyItem:
            w->items[key.arg] = val;
            break;
        case ExprValueSource::Perk:
            w->perks[key.arg] = val;
            break;
        case ExprValueSource::Level:
            w->level = val;
            break;
        case ExprValueSource::Karma:
            w->karma = val;
            break;
        case ExprValueSource::TimeHour:
            w->timeHour = val;
            break;
        case ExprValueSource::AreaKnown:
            w->areaKnown[key.arg] = (val != 0);
            break;
        }
    }
}

bool exprHasHighIqGateRec(const std::vector<ExprNode>& pool, int32_t idx, int depth)
{
    if (depth > kQuestMaxExprDepth || idx < 0 || static_cast<size_t>(idx) >= pool.size()) {
        return false;
    }
    const ExprNode& n = pool[static_cast<size_t>(idx)];
    if (n.kind == ExprNodeKind::Compare && n.source == ExprValueSource::Stat && n.arg == 4) {
        if ((n.cmpOp == ExprCmpOp::Ge && n.rhsValue > 2)
            || (n.cmpOp == ExprCmpOp::Gt && n.rhsValue >= 2)
            || (n.cmpOp == ExprCmpOp::Eq && n.rhsValue != 2)) {
            return true;
        }
    }
    if (n.kind == ExprNodeKind::And) {
        return exprHasHighIqGateRec(pool, n.left, depth + 1)
            || exprHasHighIqGateRec(pool, n.right, depth + 1);
    }
    if (n.kind == ExprNodeKind::Or) {
        return exprHasHighIqGateRec(pool, n.left, depth + 1)
            && exprHasHighIqGateRec(pool, n.right, depth + 1);
    }
    return false;
}

bool findItemThresholdRec(const std::vector<ExprNode>& pool, int32_t idx, int* outPid, int* outMinCount, int depth)
{
    if (depth > kQuestMaxExprDepth || idx < 0 || static_cast<size_t>(idx) >= pool.size()) {
        return false;
    }
    const ExprNode& n = pool[static_cast<size_t>(idx)];
    if (n.kind == ExprNodeKind::Compare && n.source == ExprValueSource::Item) {
        if (n.cmpOp == ExprCmpOp::Ge && n.rhsValue >= 1) {
            *outPid = n.arg;
            *outMinCount = n.rhsValue;
            return true;
        }
        if (n.cmpOp == ExprCmpOp::Gt && n.rhsValue >= 0) {
            *outPid = n.arg;
            *outMinCount = n.rhsValue + 1;
            return true;
        }
    }
    if (n.kind == ExprNodeKind::And || n.kind == ExprNodeKind::Or) {
        if (findItemThresholdRec(pool, n.left, outPid, outMinCount, depth + 1)) {
            return true;
        }
        return findItemThresholdRec(pool, n.right, outPid, outMinCount, depth + 1);
    }
    return false;
}

// ============================================================================
// Suite Results & Scorecard Structs
// ============================================================================

struct B1Metrics {
    int totalQuests = 0;
    int passedQuests = 0;
    int iq2Checked = 0;
    int iq2FalseExclaims = 0;
    int itemFlipChecked = 0;
    int itemFlipPassed = 0;
    int antiSpoilerChecked = 0;
    int antiSpoilerPassed = 0;
    std::vector<std::string> failures;
};

struct B2Metrics {
    int totalRouteQueries = 0;
    int unreachableCount = 0;
    int cycleCount = 0;
    int maxHops = 0;
    int elevatorChecked = 0;
    int elevatorInvalid = 0;
    bool condBypassOk = false;
    bool condBlockedOk = false;
    double avgBfsMs = 0.0;
    bool zeroAllocOk = false;
    std::vector<std::string> failures;
};

struct B3Metrics {
    int totalCards = 0;
    int executedCards = 0;
    int passedCards = 0;
    int skippedCards = 0;
    std::vector<std::string> failures;
};

struct B4Metrics {
    int rounds = 0;
    int inv1Violations = 0;
    int inv2Violations = 0;
    int inv3Violations = 0;
    int inv4Violations = 0;
    int inv5Violations = 0;
    std::vector<std::string> failures;
};

// ============================================================================
// Suite B1: All-Quest Lifecycle Replay (BENCHMARK.md §2.1)
// ============================================================================

B1Metrics runSuiteB1(const MapGraph& graph, const QuestGuidanceDb& db)
{
    B1Metrics m;
    const auto& quests = db.quests();
    const auto& pool = db.exprPool();
    m.totalQuests = static_cast<int>(quests.size());

    QuestGuidanceEvaluator eval;
    eval.prepare(graph, db, 16);

    const std::vector<MapGraphNode> allNodes = graph.collectActiveNodes(QuestGuidanceProfile::Fo2Hf162dRpu);
    RouteScratch scratch;
    scratch.prepare(graph.nodeCount());

    for (size_t qi = 0; qi < quests.size(); ++qi) {
        const QuestDef& q = quests[qi];
        QuestGuidanceDb singleDb;
        db.sliceSingleQuest(qi, &singleDb);
        eval.prepare(graph, singleDb, 16);

        bool questOk = true;
        auto failQ = [&](const std::string& reason) {
            questOk = false;
            m.failures.push_back("B1 [" + q.id + "]: " + reason);
        };

        MockQuestWorld world;
        QuestEvalCallbacks cb = world.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;

        QuestEvalOptions opts;
        opts.profile = QuestGuidanceProfile::Fo2Hf162dRpu;
        opts.overheadMarkersMode = 2;
        opts.compassTrackerEnabled = true;

        PrimaryQuestSelector primary;
        primary.active = false;

        constexpr int kGiverObjId = 5001;
        constexpr int kTurninObjId = 5002;
        constexpr int kTargetObjId = 5003;

        auto makeExactPrimary = [&]() {
            PrimaryQuestSelector sel;
            sel.active = true;
            sel.locationMsgId = q.locationMsgId;
            sel.gvar = q.gvar;
            sel.displayVal = q.displayVal;
            sel.completedVal = q.completedVal;
            return sel;
        };

        // --- Snapshot S0: Normal Available / Conservative Hidden ---
        world.reset();
        if (q.townEnemyGvar >= 0) world.gvars[q.townEnemyGvar] = 0;
        if (q.gvar >= 0) world.gvars[q.gvar] = std::min(0, q.displayVal - 1);
        if (q.hostileLvar >= 0) world.setLvar(kGiverObjId, q.hostileLvar, 0);

        MapNpcSnapshot giverNpc;
        giverNpc.objectId = kGiverObjId;
        giverNpc.scriptIndex = q.giverScript;
        giverNpc.pid = (q.giverPid >= 0) ? q.giverPid : 16777216;
        giverNpc.tile = (q.giverTile >= 0) ? q.giverTile : 18000;
        giverNpc.elevation = q.giverElev;
        giverNpc.alive = true;
        giverNpc.hostile = false;

        ctx.currentMap = q.giverMap;
        ctx.currentElev = q.giverElev;
        ctx.inCombat = false;

        if (!q.giverCond.isEmpty() && q.giverMap >= 0 && q.giverScript >= 0) {
            ConstraintMap cmap;
            if (!q.failedCond.isEmpty()) {
                collectConstraintsRec(pool, q.failedCond.root, false, &cmap, nullptr, nullptr, 0);
            }
            collectConstraintsRec(pool, q.giverCond.root, true, &cmap, &ctx.currentMap, &ctx.currentElev, 0);
            applyConstraintsToWorld(cmap, &world, kGiverObjId);
            if (q.townEnemyGvar >= 0) world.gvars[q.townEnemyGvar] = 0;
            if (q.hostileLvar >= 0) world.setLvar(kGiverObjId, q.hostileLvar, 0);

            eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
            if (eval.questStates()[0].state != QuestLifecycleState::Available) {
                failQ("S0 expected Available state");
            }
            if (eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::AvailableAmberExclaim) {
                failQ("S0 expected AvailableAmberExclaim on giver");
            }

            // --- Snapshot S0-IQ2: Low IQ Anti-False-Exclaim ---
            if (exprHasHighIqGateRec(pool, q.giverCond.root, 0)) {
                ++m.iq2Checked;
                world.stats[4] = 2;
                eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
                if (eval.questStates()[0].state == QuestLifecycleState::Available
                    || eval.markerForObjectId(kGiverObjId) == OverheadMarkerKind::AvailableAmberExclaim) {
                    ++m.iq2FalseExclaims;
                    failQ("S0-IQ2 emitted false exclamation with IQ=2");
                }
                world.stats[4] = 6;
            }

            // --- Snapshot S0-Hostile / Dead / Combat ---
            if (q.townEnemyGvar >= 0) {
                world.gvars[q.townEnemyGvar] = 1;
                eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
                if (eval.questStates()[0].townSuppressed == false
                    || eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::None) {
                    failQ("S0-Hostile town_enemy_gvar did not suppress Available");
                }
                world.gvars[q.townEnemyGvar] = 0;
            }
            if (q.hostileLvar >= 0) {
                world.setLvar(kGiverObjId, q.hostileLvar, 1);
                eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
                if (eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::None) {
                    failQ("S0-Hostile hostile_lvar did not suppress Available");
                }
                world.setLvar(kGiverObjId, q.hostileLvar, 0);
            }
            giverNpc.alive = false;
            eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
            if (eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::None) {
                failQ("S0-Dead emitted marker on dead giver");
            }
            giverNpc.alive = true;

            giverNpc.hostile = true;
            eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
            if (eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::None) {
                failQ("S0-Hostile emitted marker on hostile giver");
            }
            giverNpc.hostile = false;

            ctx.inCombat = true;
            eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
            if (!eval.npcMarkers().empty()) {
                failQ("S0-Combat emitted markers during combat");
            }
            ctx.inCombat = false;
        } else if (q.giverCond.isEmpty() && q.giverMap >= 0 && q.giverScript >= 0) {
            eval.evaluateCached(graph, singleDb, ctx, opts, primary, &giverNpc, 1);
            if (eval.questStates()[0].state == QuestLifecycleState::Available
                || eval.markerForObjectId(kGiverObjId) != OverheadMarkerKind::None) {
                failQ("S0 conservative hidden quest became Available without giver_cond");
            }
        }

        // --- Snapshot S0-Failed ---
        if (!q.failedCond.isEmpty()) {
            world.reset();
            if (q.gvar >= 0) world.gvars[q.gvar] = q.displayVal;
            ConstraintMap cmap;
            collectConstraintsRec(pool, q.failedCond.root, true, &cmap, nullptr, nullptr, 0);
            applyConstraintsToWorld(cmap, &world, kGiverObjId);

            PrimaryQuestSelector pSel = makeExactPrimary();
            eval.evaluateCached(graph, singleDb, ctx, opts, pSel, &giverNpc, 1);
            if (eval.questStates()[0].state != QuestLifecycleState::Failed) {
                failQ("S0-Failed did not enter Failed state");
            }
            if (!eval.npcMarkers().empty() || eval.primaryState().valid) {
                failQ("S0-Failed emitted markers or active route");
            }
        }

        // --- Snapshot S1..SK: Stage Progression + Item Flip + 3 Routing Positions + Anti-Spoiler ---
        for (size_t si = 0; si < q.stages.size(); ++si) {
            const QuestStageDef& st = q.stages[si];
            world.reset();
            if (q.townEnemyGvar >= 0) world.gvars[q.townEnemyGvar] = 0;
            if (q.gvar >= 0) world.gvars[q.gvar] = q.displayVal;

            ConstraintMap cmap;
            if (!q.failedCond.isEmpty()) {
                collectConstraintsRec(pool, q.failedCond.root, false, &cmap, nullptr, nullptr, 0);
            }
            if (!q.activeCond.isEmpty()) {
                collectConstraintsRec(pool, q.activeCond.root, true, &cmap, nullptr, nullptr, 0);
            }
            if (!st.cond.isEmpty()) {
                collectConstraintsRec(pool, st.cond.root, true, &cmap, nullptr, nullptr, 0);
            }
            if (!st.turninCond.isEmpty()) {
                collectConstraintsRec(pool, st.turninCond.root, true, &cmap, nullptr, nullptr, 0);
            }
            applyConstraintsToWorld(cmap, &world, kTurninObjId);

            // Check item(PID)>=K silver-to-gold flip when present.
            int itemPid = -1;
            int itemNeed = 0;
            bool hasItemGate = false;
            if (!st.turninCond.isEmpty() && findItemThresholdRec(pool, st.turninCond.root, &itemPid, &itemNeed, 0)) {
                hasItemGate = true;
            } else if (st.readyToTurnIn && !st.cond.isEmpty() && findItemThresholdRec(pool, st.cond.root, &itemPid, &itemNeed, 0)) {
                hasItemGate = true;
            }

            if (hasItemGate && itemPid > 0 && itemNeed >= 1) {
                ++m.itemFlipChecked;
                int tMap = (st.turninMap >= 0) ? st.turninMap : st.map;
                int tElev = (st.turninMap >= 0 || st.turninScript >= 0) ? st.turninElev : st.elev;
                int tScript = (st.turninScript >= 0) ? st.turninScript : st.script;
                int tPid = (st.turninScript >= 0) ? st.turninPid : st.pid;
                int tTile = (st.turninTile >= 0) ? st.turninTile : st.tile;

                if (tMap >= 0 && tScript >= 0) {
                    MapNpcSnapshot turninNpc;
                    turninNpc.objectId = kTurninObjId;
                    turninNpc.scriptIndex = tScript;
                    turninNpc.pid = (tPid >= 0) ? tPid : 16777216;
                    turninNpc.tile = (tTile >= 0) ? tTile : 18200;
                    turninNpc.elevation = tElev;
                    turninNpc.alive = true;
                    turninNpc.hostile = false;

                    ctx.currentMap = tMap;
                    ctx.currentElev = tElev;
                    PrimaryQuestSelector pSel = makeExactPrimary();

                    world.items[itemPid] = itemNeed - 1;
                    eval.evaluateCached(graph, singleDb, ctx, opts, pSel, &turninNpc, 1);
                    OverheadMarkerKind beforeFlip = eval.markerForObjectId(kTurninObjId);

                    world.items[itemPid] = itemNeed;
                    eval.evaluateCached(graph, singleDb, ctx, opts, pSel, &turninNpc, 1);
                    OverheadMarkerKind afterFlip = eval.markerForObjectId(kTurninObjId);

                    bool expectSilverBefore = !st.turninCond.isEmpty() || (si > 0);
                    bool beforeOk = expectSilverBefore
                        ? (beforeFlip == OverheadMarkerKind::InProgressSilverQuestion)
                        : (beforeFlip != OverheadMarkerKind::TrackedTurnInGold
                            && beforeFlip != OverheadMarkerKind::TurnInGoldQuestion);
                    if (beforeOk
                        && (afterFlip == OverheadMarkerKind::TrackedTurnInGold
                            || afterFlip == OverheadMarkerKind::TurnInGoldQuestion)) {
                        ++m.itemFlipPassed;
                    } else {
                        failQ("stage" + std::to_string(st.stageNumber) + " item flip K-1->K failed ("
                            + overheadMarkerKindName(beforeFlip) + " -> " + overheadMarkerKindName(afterFlip) + ")");
                    }
                }
            }

            // Verify 3 routing positions when stage has a valid target map.
            if (st.map >= 0 && graph.hasMap(st.map)) {
                PrimaryQuestSelector pSel = makeExactPrimary();
                MapNpcSnapshot targetNpc;
                targetNpc.objectId = kTargetObjId;
                targetNpc.scriptIndex = st.script;
                targetNpc.pid = (st.pid >= 0) ? st.pid : 16777216;
                targetNpc.tile = (st.tile >= 0) ? st.tile : 18500;
                targetNpc.elevation = st.elev;
                targetNpc.alive = true;
                targetNpc.hostile = false;

                // Pos 1: Same map & same elevation.
                ctx.currentMap = st.map;
                ctx.currentElev = st.elev;
                ctx.currentTile = (st.tile >= 0) ? st.tile : 18500;
                eval.evaluateCached(graph, singleDb, ctx, opts, pSel, &targetNpc, 1);
                if (eval.questStates()[0].state == QuestLifecycleState::ActiveStage
                    && eval.questStates()[0].activeStageIndex == static_cast<int>(si)
                    && eval.primaryState().valid) {
                    RouteStatus expectedLocal = RouteStatus::DirectTarget;
                    if (st.mode == QuestStageMode::MultiTarget) expectedLocal = RouteStatus::MultiTarget;
                    else if (st.mode == QuestStageMode::Radius) expectedLocal = RouteStatus::RadiusZone;
                    if (eval.primaryState().route.status != expectedLocal) {
                        failQ("stage" + std::to_string(st.stageNumber) + " local route status mismatch");
                    }

                    // Pos 2: Same city, different elevation or submap (if one exists with direct interior path).
                    int targetCity = (st.city >= 0) ? st.city : graph.getCityForMap(st.map);
                    for (const MapGraphNode& n : allNodes) {
                        if (n.mapId == st.map && n.elev == st.elev) {
                            continue;
                        }
                        if (graph.getCityForMap(n.mapId) != targetCity) {
                            continue;
                        }
                        RouteRequest probe;
                        probe.fromMap = n.mapId;
                        probe.fromElev = n.elev;
                        probe.targetMap = st.map;
                        probe.targetElev = st.elev;
                        probe.targetCity = targetCity;
                        probe.profile = QuestGuidanceProfile::Fo2Hf162dRpu;
                        RouteResult pr = graph.findRoute(probe, ctx, &scratch);
                        if (pr.status == RouteStatus::PortalHop) {
                            ctx.currentMap = n.mapId;
                            ctx.currentElev = n.elev;
                            eval.evaluateCached(graph, singleDb, ctx, opts, pSel, nullptr, 0);
                            const RouteResult& rr = eval.primaryState().route;
                            if (rr.status != RouteStatus::PortalHop || !rr.hasFirstEdge) {
                                failQ("stage" + std::to_string(st.stageNumber) + " same-city hop failed");
                            }
                            if (rr.firstEdge.kind == PortalEdgeKind::Elevator) {
                                if (rr.firstEdge.elevatorId < 0 || rr.firstEdge.elevatorId > kQuestMaxElevatorId
                                    || rr.firstEdge.elevatorLevel < 0 || rr.firstEdge.elevatorLevel >= kQuestMaxElevatorLevels) {
                                    failQ("stage" + std::to_string(st.stageNumber) + " invalid elevator bounds");
                                }
                            }
                            break;
                        }
                    }

                    // Pos 3: Far city (Arroyo 4,0 or Klamath 9,0) -> WorldmapExit + anti-spoiler check.
                    if (targetCity >= 0) {
                        int farMap = (targetCity != 0 && graph.hasMap(4)) ? 4 : 9;
                        if (graph.hasMap(farMap) && graph.getCityForMap(farMap) != targetCity) {
                            ctx.currentMap = farMap;
                            ctx.currentElev = 0;

                            // First with area_known == false (anti-spoiler!).
                            world.areaKnown[targetCity] = false;
                            eval.evaluateCached(graph, singleDb, ctx, opts, pSel, nullptr, 0);
                            if (eval.primaryState().route.status == RouteStatus::WorldmapExit) {
                                ++m.antiSpoilerChecked;
                                WorldmapGuidanceTarget wt = eval.worldmapTarget();
                                if (wt.valid && wt.targetCity == targetCity && wt.cityKnown == false) {
                                    ++m.antiSpoilerPassed;
                                } else {
                                    failQ("stage" + std::to_string(st.stageNumber) + " anti-spoiler cityKnown check failed");
                                }
                            }

                            // Then with area_known == true.
                            world.areaKnown[targetCity] = true;
                            eval.evaluateCached(graph, singleDb, ctx, opts, pSel, nullptr, 0);
                            if (eval.primaryState().route.status == RouteStatus::WorldmapExit) {
                                WorldmapGuidanceTarget wt = eval.worldmapTarget();
                                if (!wt.valid || wt.targetCity != targetCity || !wt.cityKnown) {
                                    failQ("stage" + std::to_string(st.stageNumber) + " known worldmap target mismatch");
                                }
                            }
                        }
                    }
                }
            }
        }

        // --- Snapshot S-Done: Completed clears all markers and primary route ---
        world.reset();
        if (!q.completedCond.isEmpty()) {
            ConstraintMap cmap;
            collectConstraintsRec(pool, q.completedCond.root, true, &cmap, nullptr, nullptr, 0);
            applyConstraintsToWorld(cmap, &world, kGiverObjId);
        } else if (q.gvar >= 0) {
            world.gvars[q.gvar] = q.completedVal;
        }
        ctx.currentMap = q.giverMap >= 0 ? q.giverMap : 9;
        ctx.currentElev = q.giverElev;
        PrimaryQuestSelector pSel = makeExactPrimary();
        eval.evaluateCached(graph, singleDb, ctx, opts, pSel, &giverNpc, 1);
        if (eval.questStates()[0].state != QuestLifecycleState::Completed) {
            failQ("S-Done did not reach Completed state");
        }
        if (!eval.npcMarkers().empty() || eval.primaryState().valid) {
            failQ("S-Done left active markers or primary route after completion");
        }

        if (questOk) {
            ++m.passedQuests;
        }
    }

    return m;
}

// ============================================================================
// Suite B2: All-Pairs Topology Bench + Perf & 0-Alloc Gate (BENCHMARK.md §2.2)
// ============================================================================

B2Metrics runSuiteB2(const MapGraph& graph, const QuestGuidanceDb& db)
{
    B2Metrics m;

    const std::vector<MapGraphNode> fromNodes = graph.collectActiveNodes(QuestGuidanceProfile::Fo2Hf162dRpu);
    std::vector<MapGraphNode> targets;
    for (const QuestDef& q : db.quests()) {
        for (const QuestStageDef& st : q.stages) {
            if (st.map >= 0 && graph.hasMap(st.map)) {
                MapGraphNode n { st.map, st.elev };
                bool dup = false;
                for (const MapGraphNode& existing : targets) {
                    if (existing.mapId == n.mapId && existing.elev == n.elev) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) {
                    targets.push_back(n);
                }
            }
        }
    }
    if (targets.empty()) {
        targets = fromNodes;
    }

    MockQuestWorld world;
    world.reset();
    // Unlock common conditional portal gvars for baseline reachability sweep.
    world.gvars[240] = 1;
    world.gvars[601] = 1;
    QuestEvalCallbacks cb = world.makeCallbacks();
    QuestEvalContext ctx;
    ctx.callbacks = &cb;

    RouteScratch scratch;
    scratch.prepare(graph.nodeCount());

    auto t0 = std::chrono::steady_clock::now();
    for (const MapGraphNode& src : fromNodes) {
        for (const MapGraphNode& dst : targets) {
            RouteRequest req;
            req.fromMap = src.mapId;
            req.fromElev = src.elev;
            req.targetMap = dst.mapId;
            req.targetElev = dst.elev;
            req.profile = QuestGuidanceProfile::Fo2Hf162dRpu;

            RouteResult r = graph.findRoute(req, ctx, &scratch);
            ++m.totalRouteQueries;

            if (r.status == RouteStatus::Unreachable || r.status == RouteStatus::None) {
                ++m.unreachableCount;
                if (m.failures.size() < 20) {
                    m.failures.push_back("B2 unreachable: (" + std::to_string(src.mapId) + ","
                        + std::to_string(src.elev) + ") -> (" + std::to_string(dst.mapId) + ","
                        + std::to_string(dst.elev) + ")");
                }
            } else {
                if (r.hopCount > m.maxHops) {
                    m.maxHops = r.hopCount;
                }
                if (r.hopCount > 12) {
                    ++m.cycleCount;
                    if (m.failures.size() < 20) {
                        m.failures.push_back("B2 hopCount > 12 (" + std::to_string(r.hopCount) + ")");
                    }
                }
                if (r.hasFirstEdge && r.firstEdge.kind == PortalEdgeKind::Elevator) {
                    ++m.elevatorChecked;
                    if (r.firstEdge.elevatorId < 0 || r.firstEdge.elevatorId > kQuestMaxElevatorId
                        || r.firstEdge.elevatorLevel < 0 || r.firstEdge.elevatorLevel >= kQuestMaxElevatorLevels) {
                        ++m.elevatorInvalid;
                        m.failures.push_back("B2 invalid elevator bounds id="
                            + std::to_string(r.firstEdge.elevatorId) + " lvl="
                            + std::to_string(r.firstEdge.elevatorLevel));
                    }
                }
            }
        }
    }
    auto t1 = std::chrono::steady_clock::now();
    double totalMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    m.avgBfsMs = (m.totalRouteQueries > 0) ? (totalMs / static_cast<double>(m.totalRouteQueries)) : 0.0;
    if (m.avgBfsMs >= 0.05) {
        m.failures.push_back("B2 avgBfsMs >= 0.05 ms (" + std::to_string(m.avgBfsMs) + " ms)");
    }

    // Conditional edge bypass vs sole-blocked micro-topology verification.
    {
        const std::string condTopology =
            "M 10 1 0\n"
            "M 11 1 0\n"
            "M 12 1 0\n"
            "M 20 2 0\n"
            "M 21 2 0\n"
            "# Bypass graph: 10->12 locked, 10->11->12 unlocked\n"
            "E 10 0 12 0 0 1000 0 -1 -1 0 gvar(950)>=1\n"
            "E 10 0 11 0 0 1001 0 -1 -1 0\n"
            "E 11 0 12 0 0 1002 0 -1 -1 0\n"
            "# Sole-blocked graph: 20->21 locked, 20->WM exists\n"
            "E 20 0 -1 0 6 2000 0 -1 -1 0\n"
            "E 20 0 21 0 4 2001 0 5 1 0 gvar(951)>=1\n";

        MapGraph cg;
        std::string cerr;
        if (cg.parse(condTopology, &cerr)) {
            MockQuestWorld cw;
            cw.reset();
            QuestEvalCallbacks ccb = cw.makeCallbacks();
            QuestEvalContext cctx;
            cctx.callbacks = &ccb;
            RouteScratch cs;
            cs.prepare(cg.nodeCount());

            RouteRequest req;
            req.fromMap = 10;
            req.fromElev = 0;
            req.targetMap = 12;
            req.targetElev = 0;
            RouteResult rBypass = cg.findRoute(req, cctx, &cs);
            cw.gvars[950] = 1;
            RouteResult rDirect = cg.findRoute(req, cctx, &cs);
            m.condBypassOk = (rBypass.status == RouteStatus::PortalHop && !rBypass.portalBlocked
                && rBypass.firstEdge.nextMap == 11 && rDirect.hopCount == 1 && rDirect.firstEdge.nextMap == 12);

            req.fromMap = 20;
            req.targetMap = 21;
            RouteResult rBlocked = cg.findRoute(req, cctx, &cs);
            cw.gvars[951] = 1;
            RouteResult rUnlocked = cg.findRoute(req, cctx, &cs);
            m.condBlockedOk = (rBlocked.status == RouteStatus::PortalHop && rBlocked.portalBlocked
                && rUnlocked.status == RouteStatus::PortalHop && !rUnlocked.portalBlocked);
        }
        if (!m.condBypassOk) {
            m.failures.push_back("B2 conditional edge bypass check failed");
        }
        if (!m.condBlockedOk) {
            m.failures.push_back("B2 sole locked edge portalBlocked check failed");
        }
    }

    // 1,000 steady-state evaluateCached() iterations with 0 buffer capacity growth.
    {
        QuestGuidanceEvaluator eval;
        eval.prepare(graph, db, 64);

        MockQuestWorld sw;
        sw.reset();
        QuestEvalCallbacks scb = sw.makeCallbacks();
        QuestEvalContext sctx;
        sctx.callbacks = &scb;
        sctx.currentMap = 9;
        sctx.currentElev = 0;
        sctx.currentTile = 18500;

        QuestEvalOptions opts;
        PrimaryQuestSelector primary;
        if (!db.quests().empty()) {
            primary.active = true;
            primary.locationMsgId = db.quests()[0].locationMsgId;
            primary.gvar = db.quests()[0].gvar;
            if (db.quests()[0].gvar >= 0) {
                sw.gvars[db.quests()[0].gvar] = db.quests()[0].displayVal;
            }
        }

        std::vector<MapNpcSnapshot> npcs;
        for (int i = 0; i < 16; ++i) {
            npcs.push_back({ 2000 + i, 70 + i, 16777269, 18400 + i * 5, 0, true, false });
        }

        // Warmup call
        eval.evaluateCached(graph, db, sctx, opts, primary, npcs.data(), npcs.size());
        EvaluatorBufferCapacities before = eval.getBufferCapacities();

        for (int iter = 0; iter < 1000; ++iter) {
            sctx.currentTile = 18500 + (iter % 10);
            eval.evaluateCached(graph, db, sctx, opts, primary, npcs.data(), npcs.size());
        }
        EvaluatorBufferCapacities after = eval.getBufferCapacities();
        m.zeroAllocOk = (before == after);
        if (!m.zeroAllocOk) {
            m.failures.push_back("B2 steady-state evaluateCached() grew buffer capacity (heap allocation detected)");
        }
    }

    return m;
}

// ============================================================================
// Suite B3: Declarative Golden Scenario Cards (BENCHMARK.md §2.3)
// ============================================================================

struct ScenarioCard {
    std::string name;
    QuestGuidanceProfile profile = QuestGuidanceProfile::Fo2Hf162dRpu;
    int overheadMarkersMode = 2;
    bool compassTracker = true;
    bool inCombat = false;
    int curMap = 9;
    int curElev = 0;
    int curTile = -1;

    std::vector<std::pair<int, int>> requiredQuests; // (location_msg, gvar)

    MockQuestWorld world;
    std::vector<MapNpcSnapshot> npcs;
    PrimaryQuestSelector primary;

    bool hasDirectRouteTarget = false;
    int routeTargetMap = -1;
    int routeTargetElev = 0;

    // Expectations
    bool checkEnabled = false;
    bool expectEnabled = true;

    std::vector<std::pair<int, OverheadMarkerKind>> expectNpcs; // (npcId, kind)

    bool checkRouteStatus = false;
    RouteStatus expectRouteStatus = RouteStatus::None;

    bool checkRouteKind = false;
    PortalEdgeKind expectRouteKind = PortalEdgeKind::ExitGrid;

    bool checkRouteNextMap = false;
    int expectRouteNextMap = -1;

    bool checkRouteNextElev = false;
    int expectRouteNextElev = 0;

    bool checkRouteElevId = false;
    int expectRouteElevId = -1;

    bool checkRouteElevLvl = false;
    int expectRouteElevLvl = -1;

    bool checkRouteBlocked = false;
    bool expectRouteBlocked = false;

    bool checkWorldmapCity = false;
    int expectWorldmapCity = -1;

    bool checkWorldmapKnown = false;
    bool expectWorldmapKnown = false;

    bool checkActiveRpu = false;
    int expectActiveRpu = 0;

    bool checkOob = false;
    int expectOob = 0;

    struct QuestStateExpect {
        int loc = 0;
        int gvar = 0;
        QuestLifecycleState state = QuestLifecycleState::Hidden;
    };
    std::vector<QuestStateExpect> expectQuestStates;
};

std::string trimStr(const std::string& s)
{
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

int parseIntVal(const std::string& s)
{
    std::string t = trimStr(s);
    if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
        return static_cast<int>(std::strtoul(t.c_str(), nullptr, 16));
    }
    return static_cast<int>(std::strtol(t.c_str(), nullptr, 10));
}

bool parseScenariosIni(const std::string& content, std::vector<ScenarioCard>* outCards, std::string* errOut)
{
    outCards->clear();
    ScenarioCard* cur = nullptr;
    size_t pos = 0;
    int lineNo = 0;

    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string raw = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() : nl + 1;
        ++lineNo;

        size_t cut = raw.find_first_of(";#");
        std::string line = trimStr(cut == std::string::npos ? raw : raw.substr(0, cut));
        if (line.empty()) continue;

        if (line.front() == '[' && line.back() == ']') {
            std::string sec = trimStr(line.substr(1, line.size() - 2));
            ScenarioCard card;
            card.name = sec;
            card.world.reset();
            outCards->push_back(std::move(card));
            cur = &outCards->back();
            continue;
        }
        if (cur == nullptr) continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            if (errOut) *errOut = "scenario INI missing '=' at line " + std::to_string(lineNo);
            return false;
        }
        std::string key = trimStr(line.substr(0, eq));
        std::string val = trimStr(line.substr(eq + 1));

        if (key == "profile") {
            if (!parseQuestGuidanceProfile(val, &cur->profile)) {
                if (errOut) *errOut = "invalid profile at line " + std::to_string(lineNo);
                return false;
            }
        } else if (key == "overhead_markers") cur->overheadMarkersMode = parseIntVal(val);
        else if (key == "compass_tracker") cur->compassTracker = (parseIntVal(val) != 0);
        else if (key == "in_combat") cur->inCombat = (parseIntVal(val) != 0);
        else if (key == "cur_map") cur->curMap = parseIntVal(val);
        else if (key == "cur_elev") cur->curElev = parseIntVal(val);
        else if (key == "cur_tile") cur->curTile = parseIntVal(val);
        else if (key == "level") cur->world.level = parseIntVal(val);
        else if (key == "karma") cur->world.karma = parseIntVal(val);
        else if (key == "time_hour") cur->world.timeHour = parseIntVal(val);
        else if (key == "route_target_map") { cur->hasDirectRouteTarget = true; cur->routeTargetMap = parseIntVal(val); }
        else if (key == "route_target_elev") cur->routeTargetElev = parseIntVal(val);
        else if (key == "require_quest") {
            size_t p = 0;
            while (p < val.size()) {
                size_t comma = val.find(',', p);
                std::string tok = trimStr(comma == std::string::npos ? val.substr(p) : val.substr(p, comma - p));
                size_t col = tok.find(':');
                if (col != std::string::npos) {
                    cur->requiredQuests.push_back({ parseIntVal(tok.substr(0, col)), parseIntVal(tok.substr(col + 1)) });
                }
                if (comma == std::string::npos) break;
                p = comma + 1;
            }
        } else if (key == "primary_quest") {
            std::vector<int> parts;
            size_t p = 0;
            while (p < val.size()) {
                size_t col = val.find(':', p);
                std::string tok = (col == std::string::npos) ? val.substr(p) : val.substr(p, col - p);
                parts.push_back(parseIntVal(tok));
                if (col == std::string::npos) break;
                p = col + 1;
            }
            if (parts.size() >= 2) {
                cur->primary.active = true;
                cur->primary.locationMsgId = parts[0];
                cur->primary.gvar = parts[1];
                if (parts.size() >= 3) cur->primary.displayVal = parts[2];
                if (parts.size() >= 4) cur->primary.completedVal = parts[3];
            }
        } else if (key.rfind("gvar.", 0) == 0) cur->world.gvars[parseIntVal(key.substr(5))] = parseIntVal(val);
        else if (key.rfind("mvar.", 0) == 0) cur->world.mvars[parseIntVal(key.substr(5))] = parseIntVal(val);
        else if (key.rfind("stat.", 0) == 0) cur->world.stats[parseIntVal(key.substr(5))] = parseIntVal(val);
        else if (key.rfind("skill.", 0) == 0) cur->world.skills[parseIntVal(key.substr(6))] = parseIntVal(val);
        else if (key.rfind("item.", 0) == 0) cur->world.items[parseIntVal(key.substr(5))] = parseIntVal(val);
        else if (key.rfind("perk.", 0) == 0) cur->world.perks[parseIntVal(key.substr(5))] = parseIntVal(val);
        else if (key.rfind("area_known.", 0) == 0) cur->world.areaKnown[parseIntVal(key.substr(11))] = (parseIntVal(val) != 0);
        else if (key.rfind("npc.", 0) == 0) {
            int npcId = parseIntVal(key.substr(4));
            MapNpcSnapshot snap;
            snap.objectId = npcId;
            snap.elevation = cur->curElev;
            size_t p = 0;
            while (p < val.size()) {
                size_t comma = val.find(',', p);
                std::string tok = trimStr(comma == std::string::npos ? val.substr(p) : val.substr(p, comma - p));
                size_t col = tok.find(':');
                if (col != std::string::npos) {
                    std::string fk = trimStr(tok.substr(0, col));
                    std::string fv = trimStr(tok.substr(col + 1));
                    if (fk == "script") snap.scriptIndex = parseIntVal(fv);
                    else if (fk == "pid") snap.pid = parseIntVal(fv);
                    else if (fk == "tile") snap.tile = parseIntVal(fv);
                    else if (fk == "elev") snap.elevation = parseIntVal(fv);
                    else if (fk == "alive") snap.alive = (parseIntVal(fv) != 0);
                    else if (fk == "hostile") snap.hostile = (parseIntVal(fv) != 0);
                    else if (fk.rfind("lvar.", 0) == 0) cur->world.setLvar(npcId, parseIntVal(fk.substr(5)), parseIntVal(fv));
                }
                if (comma == std::string::npos) break;
                p = comma + 1;
            }
            cur->npcs.push_back(snap);
        } else if (key == "expect_enabled") { cur->checkEnabled = true; cur->expectEnabled = (parseIntVal(val) != 0); }
        else if (key.rfind("expect_npc.", 0) == 0) {
            int npcId = parseIntVal(key.substr(11));
            OverheadMarkerKind mk = OverheadMarkerKind::None;
            if (!parseOverheadMarkerKind(val, &mk)) {
                if (errOut) *errOut = "invalid expect_npc value '" + val + "' at line " + std::to_string(lineNo);
                return false;
            }
            cur->expectNpcs.push_back({ npcId, mk });
        } else if (key == "expect_route_status") {
            cur->checkRouteStatus = true;
            if (!parseRouteStatus(val, &cur->expectRouteStatus)) {
                if (errOut) *errOut = "invalid expect_route_status at line " + std::to_string(lineNo);
                return false;
            }
        } else if (key == "expect_route_kind") {
            cur->checkRouteKind = true;
            if (!parsePortalEdgeKind(val, &cur->expectRouteKind)) {
                if (errOut) *errOut = "invalid expect_route_kind at line " + std::to_string(lineNo);
                return false;
            }
        } else if (key == "expect_route_next_map") { cur->checkRouteNextMap = true; cur->expectRouteNextMap = parseIntVal(val); }
        else if (key == "expect_route_next_elev") { cur->checkRouteNextElev = true; cur->expectRouteNextElev = parseIntVal(val); }
        else if (key == "expect_route_elevator_id") { cur->checkRouteElevId = true; cur->expectRouteElevId = parseIntVal(val); }
        else if (key == "expect_route_elevator_level") { cur->checkRouteElevLvl = true; cur->expectRouteElevLvl = parseIntVal(val); }
        else if (key == "expect_route_portal_blocked") { cur->checkRouteBlocked = true; cur->expectRouteBlocked = (parseIntVal(val) != 0); }
        else if (key == "expect_worldmap_city") { cur->checkWorldmapCity = true; cur->expectWorldmapCity = parseIntVal(val); }
        else if (key == "expect_worldmap_known") { cur->checkWorldmapKnown = true; cur->expectWorldmapKnown = (parseIntVal(val) != 0); }
        else if (key == "expect_active_quests_rpu") { cur->checkActiveRpu = true; cur->expectActiveRpu = parseIntVal(val); }
        else if (key == "expect_oob_count") { cur->checkOob = true; cur->expectOob = parseIntVal(val); }
        else if (key.rfind("expect_quest_state.", 0) == 0) {
            std::string sub = key.substr(19);
            size_t col = sub.find(':');
            QuestLifecycleState st = QuestLifecycleState::Hidden;
            if (col == std::string::npos || !parseQuestLifecycleState(val, &st)) {
                if (errOut) *errOut = "invalid expect_quest_state at line " + std::to_string(lineNo);
                return false;
            }
            cur->expectQuestStates.push_back({ parseIntVal(sub.substr(0, col)), parseIntVal(sub.substr(col + 1)), st });
        }
    }
    return true;
}

bool dbHasQuestTuple(const QuestGuidanceDb& db, int loc, int gvar)
{
    for (const QuestDef& q : db.quests()) {
        if (q.locationMsgId == loc && q.gvar == gvar) {
            return true;
        }
    }
    return false;
}

B3Metrics runSuiteB3(
    const MapGraph& graph,
    const QuestGuidanceDb& db,
    const std::vector<ScenarioCard>& cards,
    bool allowPartialSkips)
{
    B3Metrics m;
    m.totalCards = static_cast<int>(cards.size());

    QuestGuidanceEvaluator eval;
    eval.prepare(graph, db, 32);
    RouteScratch directScratch;
    directScratch.prepare(graph.nodeCount());

    for (const ScenarioCard& card : cards) {
        // Check if required quests exist in DB (partial chapter mode allows skip).
        bool missingReq = false;
        for (const auto& rq : card.requiredQuests) {
            if (!dbHasQuestTuple(db, rq.first, rq.second)) {
                missingReq = true;
                break;
            }
        }
        if (missingReq) {
            if (allowPartialSkips) {
                ++m.skippedCards;
                continue;
            }
            ++m.executedCards;
            m.failures.push_back("B3 [" + card.name + "]: required quest missing in full/self-test DB");
            continue;
        }

        ++m.executedCards;
        bool ok = true;
        auto failCard = [&](const std::string& msg) {
            ok = false;
            m.failures.push_back("B3 [" + card.name + "]: " + msg);
        };

        MockQuestWorld worldCopy = card.world;
        QuestEvalCallbacks cb = worldCopy.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;
        ctx.currentMap = card.curMap;
        ctx.currentElev = card.curElev;
        ctx.currentTile = card.curTile;
        ctx.inCombat = card.inCombat;

        QuestEvalOptions opts;
        opts.profile = card.profile;
        opts.overheadMarkersMode = card.overheadMarkersMode;
        opts.compassTrackerEnabled = card.compassTracker;

        eval.evaluateCached(graph, db, ctx, opts, card.primary, card.npcs.data(), card.npcs.size());

        RouteResult route = eval.primaryState().valid ? eval.primaryState().route : RouteResult {};
        if (card.hasDirectRouteTarget) {
            RouteRequest rreq;
            rreq.fromMap = card.curMap;
            rreq.fromElev = card.curElev;
            rreq.fromTile = card.curTile;
            rreq.targetMap = card.routeTargetMap;
            rreq.targetElev = card.routeTargetElev;
            rreq.profile = card.profile;
            route = graph.findRoute(rreq, ctx, &directScratch);
        }

        if (card.checkEnabled && eval.isEnabled() != card.expectEnabled) {
            failCard("enabled mismatch");
        }
        for (const auto& ne : card.expectNpcs) {
            OverheadMarkerKind got = eval.markerForObjectId(ne.first);
            if (got != ne.second) {
                failCard("npc." + std::to_string(ne.first) + " got " + overheadMarkerKindName(got)
                    + ", expected " + overheadMarkerKindName(ne.second));
            }
        }
        if (card.checkRouteStatus && route.status != card.expectRouteStatus) {
            failCard(std::string("route_status got ") + routeStatusName(route.status)
                + ", expected " + routeStatusName(card.expectRouteStatus));
        }
        if (card.checkRouteKind) {
            if (!route.hasFirstEdge || route.firstEdge.kind != card.expectRouteKind) {
                failCard("route_kind mismatch");
            }
        }
        if (card.checkRouteNextMap && (!route.hasFirstEdge || route.firstEdge.nextMap != card.expectRouteNextMap)) {
            failCard("route_next_map mismatch");
        }
        if (card.checkRouteNextElev && (!route.hasFirstEdge || route.firstEdge.nextElev != card.expectRouteNextElev)) {
            failCard("route_next_elev mismatch");
        }
        if (card.checkRouteElevId && (!route.hasFirstEdge || route.firstEdge.elevatorId != card.expectRouteElevId)) {
            failCard("route_elevator_id mismatch");
        }
        if (card.checkRouteElevLvl && (!route.hasFirstEdge || route.firstEdge.elevatorLevel != card.expectRouteElevLvl)) {
            failCard("route_elevator_level mismatch");
        }
        if (card.checkRouteBlocked && route.portalBlocked != card.expectRouteBlocked) {
            failCard("route_portal_blocked mismatch");
        }
        if (card.checkWorldmapCity && (!route.worldmapTarget.valid || route.worldmapTarget.targetCity != card.expectWorldmapCity)) {
            failCard("worldmap_city mismatch");
        }
        if (card.checkWorldmapKnown && (!route.worldmapTarget.valid || route.worldmapTarget.cityKnown != card.expectWorldmapKnown)) {
            failCard("worldmap_known mismatch");
        }
        if (card.checkActiveRpu && eval.evaluatedRpuOnlyQuestCount() != card.expectActiveRpu) {
            failCard("active_quests_rpu mismatch");
        }
        if (card.checkOob && eval.vanillaOutOfBoundsCount() != card.expectOob) {
            failCard("oob_count mismatch");
        }
        for (const auto& qs : card.expectQuestStates) {
            bool matched = false;
            for (size_t qi = 0; qi < db.quests().size(); ++qi) {
                const QuestDef& q = db.quests()[qi];
                if (q.locationMsgId == qs.loc && q.gvar == qs.gvar) {
                    if (eval.questStates()[qi].state == qs.state) {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched) {
                failCard("quest_state " + std::to_string(qs.loc) + ":" + std::to_string(qs.gvar)
                    + " did not match " + questLifecycleStateName(qs.state));
            }
        }

        if (ok) {
            ++m.passedCards;
        }
    }

    return m;
}

// ============================================================================
// Suite B4: 2,000-Round Fixed-Seed Property Fuzzing (BENCHMARK.md §2.4)
// ============================================================================

B4Metrics runSuiteB4(const MapGraph& graph, const QuestGuidanceDb& db)
{
    B4Metrics m;
    m.rounds = 2000;

    std::mt19937 rng(0xF02B34C1u); // Fixed deterministic seed
    const std::vector<MapGraphNode> activeNodes = graph.collectActiveNodes(QuestGuidanceProfile::Fo2Hf162dRpu);
    QuestGuidanceEvaluator eval;
    eval.prepare(graph, db, 32);

    const std::vector<std::string> exprAtoms = {
        "gvar(197)==1", "gvar(366)>=32", "gvar_bit(315,0x04)", "gvar_nbit(366,64)",
        "stat(4)>=4", "item(252)>=1", "lvar(5)==0", "map_is(9)", "elev_is(0)",
        "(", ")", "!", "&", "|", "&&", "||", "==", "!=", "999999999999999999",
        "-999999999999999999", "0xFFFFFFFF", "0x100000000", "0x", "bad_fn(", "area_known(23)"
    };

    std::vector<int> relevantGvars;
    for (const QuestDef& q : db.quests()) {
        if (q.gvar >= 0) relevantGvars.push_back(q.gvar);
        if (q.townEnemyGvar >= 0) relevantGvars.push_back(q.townEnemyGvar);
    }
    if (relevantGvars.empty()) relevantGvars.push_back(197);

    std::vector<MapNpcSnapshot> npcs;
    npcs.reserve(16);

    for (int round = 0; round < m.rounds; ++round) {
        MockQuestWorld world;
        world.reset();
        world.stats[4] = static_cast<int>(rng() % 10) + 1; // IQ 1..10
        world.items[252] = static_cast<int>(rng() % 3);
        world.gvars[205] = (rng() % 5 == 0) ? 1 : 0;
        world.gvars[315] = static_cast<int>(rng() & 0xFFu);

        for (int gv : relevantGvars) {
            int pick = static_cast<int>(rng() % 7);
            if (pick == 0) world.gvars[gv] = 0;
            else if (pick == 1) world.gvars[gv] = 1;
            else if (pick == 2) world.gvars[gv] = 2;
            else if (pick == 3) world.gvars[gv] = 3;
            else if (pick == 4) world.gvars[gv] = 32;
            else if (pick == 5) world.gvars[gv] = 64;
            else world.gvars[gv] = -1;
        }

        QuestEvalCallbacks cb = world.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;
        if (!activeNodes.empty()) {
            const MapGraphNode& n = activeNodes[rng() % activeNodes.size()];
            ctx.currentMap = n.mapId;
            ctx.currentElev = n.elev;
        } else {
            ctx.currentMap = 9;
            ctx.currentElev = 0;
        }
        ctx.inCombat = (rng() % 4 == 0);

        QuestEvalOptions opts;
        int profPick = static_cast<int>(rng() % 3);
        opts.profile = (profPick == 0) ? QuestGuidanceProfile::Fo2Hf162dRpu
            : (profPick == 1 ? QuestGuidanceProfile::Fo2Vanilla : QuestGuidanceProfile::Unsupported);
        opts.overheadMarkersMode = static_cast<int>(rng() % 3);
        opts.compassTrackerEnabled = (rng() % 5 != 0);

        PrimaryQuestSelector primary;
        if (!db.quests().empty() && (rng() % 3 != 0)) {
            const QuestDef& pq = db.quests()[rng() % db.quests().size()];
            primary.active = true;
            primary.locationMsgId = pq.locationMsgId;
            primary.gvar = pq.gvar;
            primary.displayVal = pq.displayVal;
            primary.completedVal = pq.completedVal;
        }

        // Synthesize NPCs on current map matching real quest anchors + random dead/hostile states.
        npcs.clear();
        int nextObjId = 8000;
        for (const QuestDef& q : db.quests()) {
            if (q.giverMap == ctx.currentMap && q.giverScript >= 0 && npcs.size() < 12) {
                MapNpcSnapshot s;
                s.objectId = nextObjId++;
                s.scriptIndex = q.giverScript;
                s.pid = (q.giverPid >= 0) ? q.giverPid : 16777216;
                s.tile = (q.giverTile >= 0) ? q.giverTile : 18500;
                s.elevation = q.giverElev;
                s.alive = (rng() % 3 != 0);
                s.hostile = (rng() % 4 == 0);
                if (q.hostileLvar >= 0 && (rng() % 4 == 0)) {
                    world.setLvar(s.objectId, q.hostileLvar, 1);
                }
                npcs.push_back(s);
            }
        }

        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());

        // INV-1: Combat => 0 NPC markers and no active world compass/route.
        if (ctx.inCombat) {
            if (!eval.npcMarkers().empty() || eval.primaryState().valid) {
                ++m.inv1Violations;
            }
        }

        // INV-2: Dead / hostile / town_enemy_gvar!=0 NPCs never get markers.
        for (const NpcOverheadMarker& mk : eval.npcMarkers()) {
            for (const MapNpcSnapshot& s : npcs) {
                if (s.objectId == mk.objectId) {
                    if (!s.alive || s.hostile) {
                        ++m.inv2Violations;
                    }
                    break;
                }
            }
            if (mk.questIndex >= 0 && static_cast<size_t>(mk.questIndex) < db.quests().size()) {
                const QuestDef& q = db.quests()[static_cast<size_t>(mk.questIndex)];
                if (q.townEnemyGvar >= 0 && ctx.getGvar(q.townEnemyGvar) != 0) {
                    ++m.inv2Violations;
                }
                if (q.hostileLvar >= 0 && ctx.getLvar(mk.objectId, q.hostileLvar) != 0) {
                    ++m.inv2Violations;
                }
            }
        }

        // INV-3: Completed or Failed quests contribute zero markers and zero active route.
        for (const NpcOverheadMarker& mk : eval.npcMarkers()) {
            if (mk.questIndex >= 0 && static_cast<size_t>(mk.questIndex) < eval.questStates().size()) {
                QuestLifecycleState st = eval.questStates()[static_cast<size_t>(mk.questIndex)].state;
                if (st == QuestLifecycleState::Completed || st == QuestLifecycleState::Failed) {
                    ++m.inv3Violations;
                }
            }
        }
        if (eval.primaryState().valid && eval.primaryState().questIndex >= 0
            && static_cast<size_t>(eval.primaryState().questIndex) < eval.questStates().size()) {
            QuestLifecycleState st = eval.questStates()[static_cast<size_t>(eval.primaryState().questIndex)].state;
            if (st == QuestLifecycleState::Completed || st == QuestLifecycleState::Failed) {
                ++m.inv3Violations;
            }
        }

        // INV-4: Vanilla bounds strictly map < 151 and script < 1303, and 0 RPU quests evaluated.
        if (opts.profile == QuestGuidanceProfile::Fo2Vanilla) {
            if (eval.evaluatedRpuOnlyQuestCount() != 0 || eval.vanillaOutOfBoundsCount() != 0) {
                ++m.inv4Violations;
            }
            for (const NpcOverheadMarker& mk : eval.npcMarkers()) {
                if (ctx.currentMap >= kQuestVanillaMaxMapCount || mk.scriptIndex >= kQuestVanillaMaxScriptCount) {
                    ++m.inv4Violations;
                }
            }
            if (eval.primaryState().valid && eval.primaryState().route.hasFirstEdge) {
                if (eval.primaryState().route.firstEdge.nextMap >= kQuestVanillaMaxMapCount) {
                    ++m.inv4Violations;
                }
            }
        }

        // INV-5: Expression parser fuzzing (random/truncated/deeply-nested/overflowing strings).
        std::string fuzzExpr;
        int mode = round % 5;
        if (mode == 0) {
            // Deep nesting stress
            size_t depth = static_cast<size_t>(rng() % 120) + 1;
            fuzzExpr.assign(depth, '(');
            fuzzExpr += "gvar(197)==1";
            fuzzExpr.append(depth, ')');
        } else if (mode == 1) {
            // Random concatenation of valid & invalid tokens
            int count = static_cast<int>(rng() % 12) + 1;
            for (int k = 0; k < count; ++k) {
                fuzzExpr += exprAtoms[rng() % exprAtoms.size()];
                if (rng() % 2 == 0) fuzzExpr += ' ';
            }
        } else if (mode == 2) {
            // Random truncation of a valid expression
            std::string base = "!(gvar(197)==1 & stat(4)>=4) | gvar_bit(366, 0x20)";
            size_t cut = static_cast<size_t>(rng() % (base.size() + 1));
            fuzzExpr = base.substr(0, cut);
        } else if (mode == 3) {
            // Random ASCII bytes
            int len = static_cast<int>(rng() % 48);
            for (int k = 0; k < len; ++k) {
                fuzzExpr.push_back(static_cast<char>(32 + (rng() % 95)));
            }
        } else {
            // Huge integer overflow & bitmask stress
            fuzzExpr = "gvar(1)==" + std::string(static_cast<size_t>(rng() % 25) + 10, '9');
        }

        CompiledExpr ce = compileConditionExpr(fuzzExpr);
        if (ce.isValid() && !ce.isEmpty()) {
            (void)evalConditionExpr(ce, ctx);
        } else if (!ce.isValid()) {
            // Invalid expression must safely evaluate to false even if defaultIfEmpty=true.
            if (evalConditionExpr(ce, ctx, true)) {
                ++m.inv5Violations;
            }
        }
    }

    if (m.inv1Violations > 0) m.failures.push_back("B4 INV-1 violations: " + std::to_string(m.inv1Violations));
    if (m.inv2Violations > 0) m.failures.push_back("B4 INV-2 violations: " + std::to_string(m.inv2Violations));
    if (m.inv3Violations > 0) m.failures.push_back("B4 INV-3 violations: " + std::to_string(m.inv3Violations));
    if (m.inv4Violations > 0) m.failures.push_back("B4 INV-4 violations: " + std::to_string(m.inv4Violations));
    if (m.inv5Violations > 0) m.failures.push_back("B4 INV-5 violations: " + std::to_string(m.inv5Violations));
    return m;
}

bool readFileText(const std::string& path, std::string* out)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    *out = ss.str();
    return true;
}

std::string jsonEscape(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                out += ' ';
            } else {
                out += c;
            }
            break;
        }
    }
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    std::string portalsPath;
    std::string questsPath;
    std::string scenariosPath;
    std::string jsonOutPath;
    int minQuests = 0;
    bool selfTest = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--portals" && i + 1 < argc) {
            portalsPath = argv[++i];
        } else if (arg == "--quests" && i + 1 < argc) {
            questsPath = argv[++i];
        } else if (arg == "--scenarios" && i + 1 < argc) {
            scenariosPath = argv[++i];
        } else if (arg == "--min-quests" && i + 1 < argc) {
            minQuests = std::atoi(argv[++i]);
        } else if (arg == "--json-out" && i + 1 < argc) {
            jsonOutPath = argv[++i];
        } else if (arg == "--self-test") {
            selfTest = true;
        } else if (arg == "--help" || arg == "-h") {
            std::printf("Usage: quest_guidance_benchmark [--self-test] [--portals <path>] [--quests <path>] "
                        "[--scenarios <path>] [--min-quests <N>] [--json-out <path>]\n");
            return EXIT_SUCCESS;
        } else {
            std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
            return EXIT_FAILURE;
        }
    }

    if (portalsPath.empty() && questsPath.empty()) {
        selfTest = true;
    }

    std::string portalsText;
    std::string questsText;
    if (selfTest) {
        portalsText = buildBuiltinPortalsFixture();
        questsText = buildBuiltinQuestsFixture();
    } else {
        if (portalsPath.empty() || !readFileText(portalsPath, &portalsText)) {
            std::fprintf(stderr, "Failed to read portals file: %s\n", portalsPath.c_str());
            return EXIT_FAILURE;
        }
        if (questsPath.empty() || !readFileText(questsPath, &questsText)) {
            std::fprintf(stderr, "Failed to read quests file: %s\n", questsPath.c_str());
            return EXIT_FAILURE;
        }
    }

    MapGraph graph;
    QuestGuidanceDb db;
    std::string parseErr;
    if (!graph.parse(portalsText, &parseErr)) {
        std::fprintf(stderr, "Failed to parse map_portals.dat: %s\n", parseErr.c_str());
        return EXIT_FAILURE;
    }
    if (!db.parse(questsText, &parseErr)) {
        std::fprintf(stderr, "Failed to parse quest_guidance.ini: %s\n", parseErr.c_str());
        return EXIT_FAILURE;
    }

    if (static_cast<int>(db.questCount()) < minQuests) {
        std::fprintf(stderr, "Loaded quest count %zu < --min-quests %d\n", db.questCount(), minQuests);
        return EXIT_FAILURE;
    }

    std::vector<ScenarioCard> scenarioCards;
    if (!scenariosPath.empty()) {
        std::string scenText;
        if (!readFileText(scenariosPath, &scenText)) {
            std::fprintf(stderr, "Failed to read scenarios file: %s\n", scenariosPath.c_str());
            return EXIT_FAILURE;
        }
        if (!parseScenariosIni(scenText, &scenarioCards, &parseErr)) {
            std::fprintf(stderr, "Failed to parse scenarios INI: %s\n", parseErr.c_str());
            return EXIT_FAILURE;
        }
    }

    const B1Metrics b1 = runSuiteB1(graph, db);
    const B2Metrics b2 = runSuiteB2(graph, db);
    const bool allowPartialSkips = (!selfTest && minQuests < 157);
    const B3Metrics b3 = runSuiteB3(graph, db, scenarioCards, allowPartialSkips);
    const B4Metrics b4 = runSuiteB4(graph, db);

    const bool m1Pass = (b1.passedQuests == b1.totalQuests) && b1.failures.empty();
    const bool m2Pass = (b1.iq2FalseExclaims == 0);
    const bool m3Pass = (b2.unreachableCount == 0 && b2.cycleCount == 0 && b2.maxHops <= 12
        && b2.elevatorInvalid == 0 && b2.condBypassOk && b2.condBlockedOk);
    const bool m4Pass = (b3.passedCards == b3.executedCards && b3.failures.empty()
        && (!allowPartialSkips ? b3.skippedCards == 0 : true)
        && b4.inv1Violations == 0 && b4.inv2Violations == 0
        && b4.inv3Violations == 0 && b4.inv4Violations == 0 && b4.inv5Violations == 0);
    const bool m5Pass = (b4.inv4Violations == 0 && b3.failures.empty());
    const bool m7Pass = (b2.avgBfsMs < 0.05 && b2.zeroAllocOk);

    const bool allPass = m1Pass && m2Pass && m3Pass && m4Pass && m5Pass && m7Pass;

    std::printf("=== Quest Guidance Tier-1 Benchmark Scorecard (%s) ===\n",
        selfTest ? "self-test-fixture" : "real-db");
    std::printf("  Loaded: %zu maps, %zu edges, %zu quests, %zu scenarios\n",
        graph.mapCount(), graph.edgeCount(), db.questCount(), scenarioCards.size());
    std::printf("  [M1] B1 Lifecycle Replay : %d/%d (item-flip %d/%d, anti-spoiler %d/%d) -> %s\n",
        b1.passedQuests, b1.totalQuests, b1.itemFlipPassed, b1.itemFlipChecked,
        b1.antiSpoilerPassed, b1.antiSpoilerChecked, m1Pass ? "PASS" : "FAIL");
    std::printf("  [M2] B1 IQ=2 False '!'   : %d (checked %d) -> %s\n",
        b1.iq2FalseExclaims, b1.iq2Checked, m2Pass ? "PASS" : "FAIL");
    std::printf("  [M3] B2 Topology Matrix  : %d queries, unreachable=%d, cycles=%d, maxHops=%d, elevInvalid=%d, cond=%s -> %s\n",
        b2.totalRouteQueries, b2.unreachableCount, b2.cycleCount, b2.maxHops, b2.elevatorInvalid,
        (b2.condBypassOk && b2.condBlockedOk) ? "ok" : "FAIL", m3Pass ? "PASS" : "FAIL");
    std::printf("  [M4] B3 Golden & B4 Fuzz : B3 %d/%d (skipped=%d), B4 %d rounds inv_err=[%d,%d,%d,%d,%d] -> %s\n",
        b3.passedCards, b3.executedCards, b3.skippedCards, b4.rounds,
        b4.inv1Violations, b4.inv2Violations, b4.inv3Violations, b4.inv4Violations, b4.inv5Violations,
        m4Pass ? "PASS" : "FAIL");
    std::printf("  [M5] Vanilla/FailClosed  : inv4_oob=%d -> %s\n",
        b4.inv4Violations, m5Pass ? "PASS" : "FAIL");
    std::printf("  [M7] Perf & Zero-Alloc   : avgBfs=%.6f ms (<0.05), zeroAlloc1000=%s -> %s\n",
        b2.avgBfsMs, b2.zeroAllocOk ? "PASS" : "FAIL", m7Pass ? "PASS" : "FAIL");
    std::printf("  OVERALL                  : %s\n", allPass ? "PASS" : "FAIL");

    auto dumpFailures = [](const std::vector<std::string>& list) {
        for (const std::string& f : list) {
            std::fprintf(stderr, "  FAIL: %s\n", f.c_str());
        }
    };
    dumpFailures(b1.failures);
    dumpFailures(b2.failures);
    dumpFailures(b3.failures);
    dumpFailures(b4.failures);

    if (!jsonOutPath.empty()) {
        std::ofstream ofs(jsonOutPath, std::ios::binary);
        if (!ofs) {
            std::fprintf(stderr, "Failed to write JSON report: %s\n", jsonOutPath.c_str());
            return EXIT_FAILURE;
        }
        ofs << "{\n";
        ofs << "  \"mode\": \"" << (selfTest ? "self-test" : "real-db") << "\",\n";
        ofs << "  \"overall_pass\": " << (allPass ? "true" : "false") << ",\n";
        ofs << "  \"loaded\": { \"maps\": " << graph.mapCount()
            << ", \"edges\": " << graph.edgeCount()
            << ", \"quests\": " << db.questCount()
            << ", \"scenarios\": " << scenarioCards.size() << " },\n";
        ofs << "  \"b1\": { \"total\": " << b1.totalQuests
            << ", \"passed\": " << b1.passedQuests
            << ", \"iq2_checked\": " << b1.iq2Checked
            << ", \"iq2_false_exclaims\": " << b1.iq2FalseExclaims
            << ", \"item_flip_checked\": " << b1.itemFlipChecked
            << ", \"item_flip_passed\": " << b1.itemFlipPassed
            << ", \"anti_spoiler_checked\": " << b1.antiSpoilerChecked
            << ", \"anti_spoiler_passed\": " << b1.antiSpoilerPassed << " },\n";
        ofs << "  \"b2\": { \"queries\": " << b2.totalRouteQueries
            << ", \"unreachable\": " << b2.unreachableCount
            << ", \"cycles\": " << b2.cycleCount
            << ", \"max_hops\": " << b2.maxHops
            << ", \"elevator_checked\": " << b2.elevatorChecked
            << ", \"elevator_invalid\": " << b2.elevatorInvalid
            << ", \"cond_bypass_ok\": " << (b2.condBypassOk ? "true" : "false")
            << ", \"cond_blocked_ok\": " << (b2.condBlockedOk ? "true" : "false")
            << ", \"avg_bfs_ms\": " << b2.avgBfsMs
            << ", \"zero_alloc_1000_ok\": " << (b2.zeroAllocOk ? "true" : "false") << " },\n";
        ofs << "  \"b3\": { \"total\": " << b3.totalCards
            << ", \"executed\": " << b3.executedCards
            << ", \"passed\": " << b3.passedCards
            << ", \"skipped\": " << b3.skippedCards << " },\n";
        ofs << "  \"b4\": { \"rounds\": " << b4.rounds
            << ", \"inv1\": " << b4.inv1Violations
            << ", \"inv2\": " << b4.inv2Violations
            << ", \"inv3\": " << b4.inv3Violations
            << ", \"inv4\": " << b4.inv4Violations
            << ", \"inv5\": " << b4.inv5Violations << " },\n";
        ofs << "  \"scorecard\": { \"M1\": " << (m1Pass ? "true" : "false")
            << ", \"M2\": " << (m2Pass ? "true" : "false")
            << ", \"M3\": " << (m3Pass ? "true" : "false")
            << ", \"M4\": " << (m4Pass ? "true" : "false")
            << ", \"M5\": " << (m5Pass ? "true" : "false")
            << ", \"M7\": " << (m7Pass ? "true" : "false") << " },\n";
        ofs << "  \"failures\": [";
        bool firstFail = true;
        auto emitFails = [&](const std::vector<std::string>& fl) {
            for (const std::string& f : fl) {
                if (!firstFail) ofs << ", ";
                firstFail = false;
                ofs << "\"" << jsonEscape(f) << "\"";
            }
        };
        emitFails(b1.failures);
        emitFails(b2.failures);
        emitFails(b3.failures);
        emitFails(b4.failures);
        ofs << "]\n";
        ofs << "}\n";
    }

    return allPass ? EXIT_SUCCESS : EXIT_FAILURE;
}
