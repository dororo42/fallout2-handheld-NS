#include "quest_guidance.h"
#include "quest_guidance_logic.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                           \
    do {                                                                                      \
        if (!(expr)) {                                                                        \
            std::fprintf(stderr, "quest_guidance_test:%d: FAILED: %s\n", __LINE__, #expr);    \
            return EXIT_FAILURE;                                                              \
        }                                                                                     \
    } while (0)

struct TestWorld {
    std::unordered_map<int, int> gvars;
    std::unordered_map<int, int> mvars;
    std::unordered_map<uint64_t, int> lvars;
    std::unordered_map<int, int> stats;
    std::unordered_map<int, int> skills;
    std::unordered_map<int, int> items;
    std::unordered_map<int, int> partyItems;
    std::unordered_map<int, int> perks;
    std::unordered_map<int, bool> areaKnown;
    int level = 1;
    int karma = 0;
    int timeHour = 12;
    int lvarReadCount = 0;

    static uint64_t lvarKey(int objId, int idx)
    {
        return (static_cast<uint64_t>(static_cast<uint32_t>(objId)) << 32)
            | static_cast<uint64_t>(static_cast<uint32_t>(idx));
    }

    void setLvar(int objId, int idx, int val) { lvars[lvarKey(objId, idx)] = val; }

    QuestEvalCallbacks makeCallbacks()
    {
        QuestEvalCallbacks cb;
        cb.userData = this;
        cb.getGvar = [](void* ud, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->gvars.find(idx);
            return it != w->gvars.end() ? it->second : 0;
        };
        cb.getMvar = [](void* ud, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->mvars.find(idx);
            return it != w->mvars.end() ? it->second : 0;
        };
        cb.getLvar = [](void* ud, int objId, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            ++w->lvarReadCount;
            auto it = w->lvars.find(lvarKey(objId, idx));
            // Strictly read-only: never inserts into w->lvars!
            return it != w->lvars.end() ? it->second : 0;
        };
        cb.getStat = [](void* ud, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->stats.find(idx);
            return it != w->stats.end() ? it->second : 0;
        };
        cb.getSkill = [](void* ud, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->skills.find(idx);
            return it != w->skills.end() ? it->second : 0;
        };
        cb.getItemCount = [](void* ud, int pid) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->items.find(pid);
            return it != w->items.end() ? it->second : 0;
        };
        cb.getPartyItemCount = [](void* ud, int pid) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->partyItems.find(pid);
            if (it != w->partyItems.end()) {
                return it->second;
            }
            auto it2 = w->items.find(pid);
            return it2 != w->items.end() ? it2->second : 0;
        };
        cb.getPerkRank = [](void* ud, int idx) -> int {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->perks.find(idx);
            return it != w->perks.end() ? it->second : 0;
        };
        cb.getLevel = [](void* ud) -> int { return static_cast<TestWorld*>(ud)->level; };
        cb.getKarma = [](void* ud) -> int { return static_cast<TestWorld*>(ud)->karma; };
        cb.getTimeHour = [](void* ud) -> int { return static_cast<TestWorld*>(ud)->timeHour; };
        cb.isAreaKnown = [](void* ud, int areaId) -> bool {
            auto* w = static_cast<TestWorld*>(ud);
            auto it = w->areaKnown.find(areaId);
            return it != w->areaKnown.end() ? it->second : false;
        };
        return cb;
    }
};

} // namespace

int main()
{
    // 1. Game profile fingerprint detection (SPEC.md §3).
    {
        CHECK(detectQuestGuidanceProfile(796, 173, 1566, "arvillag", "KLADWTWN", "DenBus1", "ahelder.int", "KCARDIN.INT")
            == QuestGuidanceProfile::Fo2Hf162dRpu);
        CHECK(detectQuestGuidanceProfile(796, 151, 1303, "arvillag", "kladwtwn", "denbus1", "ahelder.int", "kcardin.int")
            == QuestGuidanceProfile::Fo2Vanilla);
        // Sonora / FO1in2 / Nevada fail closed.
        CHECK(detectQuestGuidanceProfile(650, 173, 1566, "arvillag", "kladwtwn", "denbus1", "ahelder.int", "kcardin.int")
            == QuestGuidanceProfile::Unsupported);
        CHECK(detectQuestGuidanceProfile(796, 173, 1566, "v13ent", "kladwtwn", "denbus1", "ahelder.int", "kcardin.int")
            == QuestGuidanceProfile::Unsupported);
        CHECK(detectQuestGuidanceProfile(796, 173, 1566, "arvillag", "kladwtwn", "denbus1", "other.int", "kcardin.int")
            == QuestGuidanceProfile::Unsupported);
        CHECK(detectQuestGuidanceProfile(796, 120, 1000, "arvillag", "kladwtwn", "denbus1", "ahelder.int", "kcardin.int")
            == QuestGuidanceProfile::Unsupported);
        CHECK(detectQuestGuidanceProfile(796, 173, 1566, nullptr, "kladwtwn", "denbus1", "ahelder.int", "kcardin.int")
            == QuestGuidanceProfile::Unsupported);
    }

    // 1b. Hex tile distance sanity checks.
    {
        CHECK(questHexTileDistance(18500, 18500) == 0);
        CHECK(questHexTileDistance(18500, 18505) == 5);
        CHECK(questHexTileDistance(18500, 18510) == 10);
        CHECK(questHexTileDistance(18500, 18505) < questHexTileDistance(18500, 18510));
        CHECK(questHexTileDistance(18500, 18700) == 1); // +1 row
        CHECK(questHexTileDistance(18500, 19005) == questHexTileDistance(19005, 18500));
        CHECK(questHexTileDistance(-1, 18500) >= 1000000);
        CHECK(questHexTileDistance(18500, 40000) >= 1000000);
    }

    // 2. Condition expression compiler & evaluator: precedence, all predicates, hex bitmasks, malformed inputs.
    {
        TestWorld w;
        w.gvars[197] = 1;
        w.gvars[366] = 0x80000020; // high bit + bit 5 (32)
        w.mvars[7] = 0x05;
        w.setLvar(42, 3, 0x10);
        w.stats[4] = 6; // IQ
        w.skills[14] = 85; // Speech
        w.items[252] = 2;
        w.partyItems[252] = 5;
        w.perks[12] = 1;
        w.level = 9;
        w.karma = -250;
        w.timeHour = 21;
        w.areaKnown[23] = true;
        w.areaKnown[15] = false;

        QuestEvalCallbacks cb = w.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;
        ctx.currentMap = 12;
        ctx.currentElev = 1;
        ctx.subjectObjectId = 42;
        ctx.subjectAlive = true;

        auto evalOk = [&](const std::string& src, bool expected) -> bool {
            std::string err;
            CompiledExpr e = compileConditionExpr(src, &err);
            if (!e.isValid() || e.isEmpty()) {
                std::fprintf(stderr, "Failed to compile '%s': %s\n", src.c_str(), err.c_str());
                return false;
            }
            bool got = evalConditionExpr(e, ctx);
            if (got != expected) {
                std::fprintf(stderr, "Expr '%s' evaluated to %d, expected %d\n", src.c_str(), got ? 1 : 0, expected ? 1 : 0);
                return false;
            }
            return true;
        };

        // Precedence: () > ! > & > |
        CHECK(evalOk("gvar(197)==1 | gvar(197)==99 & stat(4)<2", true)); // 1 | (0 & 0) = 1
        CHECK(evalOk("(gvar(197)==1 | gvar(197)==99) & stat(4)<2", false)); // (1 | 0) & 0 = 0
        CHECK(evalOk("!gvar(197)==2 & stat(4)>=4", true)); // (!0) & 1 = 1
        CHECK(evalOk("!(gvar(197)==1 & stat(4)>=4)", false));
        CHECK(evalOk("!!(gvar(197)==1)", true));

        // All comparison operators & sources
        CHECK(evalOk("gvar(197)==1 & gvar(197)!=2 & gvar(197)>=1 & gvar(197)<=1 & gvar(197)>0 & gvar(197)<2", true));
        CHECK(evalOk("mvar(7)==5 & lvar(3)==16 & lvar(99)==0", true));
        // Verify uninitialized lvar(99) did NOT mutate w.lvars!
        CHECK(w.lvars.size() == 1);
        CHECK(evalOk("stat(4)>=4 & skill(14)>=80 & item(252)>=2 & party_item(252)>=5 & perk(12)==1", true));
        CHECK(evalOk("level>=9 & karma<0 & karma==-250 & time_hour>=18 & time_hour<=23", true));
        CHECK(evalOk("area_known(23)==1 & area_known(23) & area_known(15)==0 & !area_known(15)", true));
        CHECK(evalOk("map_is(12) & elev_is(1) & !map_is(9) & !elev_is(0) & npc_alive", true));

        // Decimal & 0x hex bitmasks (including bit 31 = 0x80000000)
        CHECK(evalOk("gvar_bit(366, 32) & gvar_bit(366, 0x20) & gvar_nbit(366, 64) & gvar_nbit(366, 0x40)", true));
        CHECK(evalOk("gvar_bit(366, 0x80000000) & !gvar_nbit(366, 0x80000000)", true));
        CHECK(evalOk("mvar_bit(7, 0x04) & mvar_nbit(7, 0x02) & lvar_bit(3, 16) & lvar_nbit(3, 0x08)", true));
        CHECK(evalOk("lvar_nbit(99, 0xFF)", true));

        // Empty expression handling
        CompiledExpr emptyExpr = compileConditionExpr("   \t\r\n  ");
        CHECK(emptyExpr.isValid() && emptyExpr.isEmpty());
        CHECK(evalConditionExpr(emptyExpr, ctx, true) == true);
        CHECK(evalConditionExpr(emptyExpr, ctx, false) == false);

        // Shared flat ExprPool rollback on failure
        std::vector<ExprNode> pool;
        ExprRef r1 = compileExprIntoPool("gvar(197)==1 & stat(4)>=4", &pool);
        CHECK(r1.hasCompiledExpr());
        size_t sizeBeforeBad = pool.size();
        std::string badErr;
        ExprRef rBad = compileExprIntoPool("gvar(197)==1 & (stat(4)>=", &pool, &badErr);
        CHECK(!rBad.isValid() && !badErr.empty());
        CHECK(pool.size() == sizeBeforeBad);

        // Malformed, truncated, deeply nested, and overflowing inputs -> no crash, no UB, valid == false.
        const std::vector<std::string> badExprs = {
            "gvar(",
            "gvar()",
            "gvar(197)",
            "gvar(197)==",
            "gvar(197)===1",
            "gvar(197)==1 && stat(4)>=4",
            "gvar(197)==1 || stat(4)>=4",
            "gvar(197)==1 trailing",
            "unknown_fn(1)==1",
            "gvar_bit(1, -1)",
            "gvar_bit(1, 0x)",
            "gvar_bit(1, 0x100000000)",
            "gvar(1)==99999999999999999999",
            "gvar(1)==-99999999999999999999",
            "(gvar(1)==1",
            "gvar(1)==1)",
            "!",
            "& gvar(1)==1",
            "| gvar(1)==1",
            std::string(100, '(') + "gvar(1)==1" + std::string(100, ')'),
            std::string(5000, ' '),
        };
        for (const std::string& bad : badExprs) {
            std::string err;
            CompiledExpr ce = compileConditionExpr(bad, &err);
            // Note: 5000 spaces hits length limit -> invalid.
            CHECK(!ce.isValid());
            CHECK(!evalConditionExpr(ce, ctx, true));
        }
    }

    // 3. map_portals.dat parser & MapGraph BFS/Dijkstra router.
    {
        const std::string portalsText =
            "# MapPortals v1\r\n"
            "; Comment with CRLF\r\n"
            "\r\n"
            "M 4 0 0\r\n"
            "M 9 2 0\r\n"
            "M 12 23 0\r\n"
            "M 22 3 0\r\n"
            "M 18 3 0\r\n"
            "M 170 19 1\r\n"
            "\r\n"
            "# Arroyo -> WM\r\n"
            "E 4 0 -1 0 6 20000 0 -1 -1 0\r\n"
            "# Klamath -> WM\r\n"
            "E 9 0 -1 0 6 24510 0 -1 -1 0\r\n"
            "# Toxic Caves 0 <-> 1 <-> 2 (elev 1->2 conditional elevator 13 level 1)\r\n"
            "E 12 0 -1 0 6 25000 0 -1 -1 0\r\n"
            "E 12 0 12 1 3 20879 33554791 -1 -1 0\r\n"
            "E 12 1 12 0 2 20880 33554792 -1 -1 0\r\n"
            "E 12 1 12 2 4 15654 33555300 13 1 0 gvar(240)>=1\r\n"
            "E 12 2 12 1 4 14480 33555300 13 0 0\r\n"
            "# Modoc shitter (no WM exit directly, escape ScriptPortal -> Modoc mainstreet -> WM)\r\n"
            "E 22 0 18 0 5 18000 0 -1 -1 0\r\n"
            "E 18 0 -1 0 6 21000 0 -1 -1 0\r\n"
            "# Alternate path test on Arroyo: direct blocked shortcut vs 2-hop unlocked route\r\n"
            "M 5 0 0\r\n"
            "M 3 0 0\r\n"
            "E 4 0 5 0 0 19000 0 -1 -1 0 gvar(900)>=1\r\n"
            "E 4 0 3 0 0 19100 0 -1 -1 0\r\n"
            "E 3 0 5 0 0 19200 0 -1 -1 0\r\n"
            "# RPU map\r\n"
            "E 170 0 -1 0 6 22000 0 -1 -1 1\r\n";

        MapGraph graph;
        std::string err;
        CHECK(graph.parse(portalsText, &err));
        CHECK(graph.mapCount() == 8);
        CHECK(graph.getCityForMap(12) == 23);
        CHECK(graph.isMapRpuOnly(170));
        CHECK(!graph.isMapRpuOnly(12));

        TestWorld w;
        w.areaKnown[23] = false;
        QuestEvalCallbacks cb = w.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;
        RouteScratch scratch;
        scratch.prepare(graph.nodeCount());

        // 3a. Same map & same elev: DirectTarget, MultiTarget, RadiusZone (with hex distance).
        {
            RouteRequest req;
            req.fromMap = 12;
            req.fromElev = 1;
            req.fromTile = 16890;
            req.targetMap = 12;
            req.targetElev = 1;
            req.targetTile = 16892;
            req.targetMode = QuestStageMode::Radius;
            req.targetRadius = 5;
            RouteResult r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::RadiusZone);
            CHECK(r.hopCount == 0);
            CHECK(r.inRadiusZone);

            req.fromTile = 20000;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::RadiusZone);
            CHECK(!r.inRadiusZone);
        }

        // 3b. Multi-hop cross-elevation with sole locked elevator -> portalBlocked=true, then unlocked!
        {
            RouteRequest req;
            req.fromMap = 12;
            req.fromElev = 0;
            req.targetMap = 12;
            req.targetElev = 2;
            RouteResult r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::PortalHop);
            CHECK(r.hopCount == 2);
            CHECK(r.portalBlocked == true);
            CHECK(r.firstEdge.kind == PortalEdgeKind::LadderDown);
            CHECK(r.firstEdge.nextMap == 12 && r.firstEdge.nextElev == 1);

            // From elev 1 -> elev 2 directly while locked: elevator 13 level 1, portalBlocked=true.
            req.fromElev = 1;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::PortalHop);
            CHECK(r.portalBlocked == true);
            CHECK(r.firstEdge.kind == PortalEdgeKind::Elevator);
            CHECK(MapGraph::getRecommendedElevatorLevel(r, 13) == 1);
            CHECK(MapGraph::getRecommendedElevatorLevel(r, 99) == -1);

            // Unlock generator gvar(240)=1 -> portalBlocked becomes false.
            w.gvars[240] = 1;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::PortalHop);
            CHECK(r.portalBlocked == false);
            CHECK(r.hopCount == 1);
            CHECK(MapGraph::getRecommendedElevatorLevel(r, 13) == 1);
        }

        // 3c. Conditional bypass: unlocked 2-hop (4->3->5) beats locked 1-hop (4->5).
        {
            RouteRequest req;
            req.fromMap = 4;
            req.fromElev = 0;
            req.targetMap = 5;
            req.targetElev = 0;
            RouteResult r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::PortalHop);
            CHECK(r.portalBlocked == false);
            CHECK(r.hopCount == 2);
            CHECK(r.firstEdge.nextMap == 3);

            w.gvars[900] = 1;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::PortalHop);
            CHECK(r.portalBlocked == false);
            CHECK(r.hopCount == 1);
            CHECK(r.firstEdge.nextMap == 5);
        }

        // 3d. Cross-city from Modoc shitter (22, 0) -> Toxic Caves (12, 1):
        //     Uses escape ScriptPortal (22->18) then WorldmapExit (18->-1), respects area_known==false.
        {
            RouteRequest req;
            req.fromMap = 22;
            req.fromElev = 0;
            req.targetMap = 12;
            req.targetElev = 1;
            req.targetLocationMsgId = 1502;
            RouteResult r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::WorldmapExit);
            CHECK(r.hopCount == 2);
            CHECK(r.firstEdge.kind == PortalEdgeKind::ScriptPortal);
            CHECK(r.firstEdge.nextMap == 18);
            CHECK(r.worldmapTarget.valid);
            CHECK(r.worldmapTarget.targetCity == 23);
            CHECK(r.worldmapTarget.cityKnown == false);

            w.areaKnown[23] = true;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.worldmapTarget.cityKnown == true);
        }

        // 3e. Vanilla profile blocks RPU map 170; Unsupported returns None.
        {
            RouteRequest req;
            req.fromMap = 4;
            req.fromElev = 0;
            req.targetMap = 170;
            req.targetElev = 0;
            req.profile = QuestGuidanceProfile::Fo2Vanilla;
            RouteResult r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::Unreachable);

            req.profile = QuestGuidanceProfile::Unsupported;
            r = graph.findRoute(req, ctx, &scratch);
            CHECK(r.status == RouteStatus::None);
        }

        // 3f. Same-map disconnected dungeon floor stays Unreachable, whereas
        //     multi-variant surface elevations (both with direct WorldmapExits) route via WorldmapExit.
        {
            const std::string variantText =
                "M 52 24 0\n"
                "M 60 7 0\n"
                "E 52 0 -1 0 6 31309 0 -1 -1 0\n"
                "E 52 1 -1 0 6 23675 0 -1 -1 0\n"
                "E 60 0 -1 0 6 24000 0 -1 -1 0\n";
            MapGraph vg;
            CHECK(vg.parse(variantText));
            RouteScratch vs;
            vs.prepare(vg.nodeCount());

            RouteRequest req;
            req.fromMap = 52;
            req.fromElev = 0;
            req.targetMap = 52;
            req.targetElev = 1;
            RouteResult rSurf = vg.findRoute(req, ctx, &vs);
            CHECK(rSurf.status == RouteStatus::WorldmapExit);

            req.fromMap = 60;
            req.fromElev = 0;
            req.targetMap = 60;
            req.targetElev = 1;
            RouteResult rBroken = vg.findRoute(req, ctx, &vs);
            CHECK(rBroken.status == RouteStatus::Unreachable);
        }
    }

    // 4. QuestGuidanceDb INI parsing, 5-state machine, single-NPC priority arbitration,
    //    overhead_markers 0/1/2, suppression, and steady-state zero-allocation verification.
    {
        const std::string portalsText =
            "M 9 2 0\n"
            "M 12 23 0\n"
            "M 170 19 1\n"
            "E 9 0 -1 0 6 24510 0 -1 -1 0\n"
            "E 12 0 -1 0 6 25000 0 -1 -1 0\n"
            "E 12 0 12 1 3 20879 33554791 -1 -1 0\n"
            "E 170 0 -1 0 6 22000 0 -1 -1 1\n";

        const std::string questsText =
            "[Header]\n"
            "version=1\n\n"
            "[Quest.Smiley]\n"
            "location_msg=1502 ; Klamath\n"
            "gvar=197\n"
            "display_val=1\n"
            "completed_val=3\n"
            "rpu_only=0\n"
            "town_enemy_gvar=68\n"
            "hostile_lvar=5\n"
            "failed_cond=gvar(205)!=0\n"
            "giver_map=9\n"
            "giver_elev=0\n"
            "giver_script=76\n"
            "giver_pid=16777269\n"
            "giver_tile=18492\n"
            "giver_cond=gvar(197)==0 & stat(4)>=4 & lvar(5)==0\n"
            "; Out-of-order stage10 before stage1 to verify numeric sorting!\n"
            "stage10_cond=gvar(197)==2\n"
            "stage10_mode=exact\n"
            "stage10_city=2\n"
            "stage10_map=9\n"
            "stage10_elev=0\n"
            "stage10_script=76\n"
            "stage10_pid=16777269\n"
            "stage10_tile=18492\n"
            "stage10_ready_to_turnin=1\n"
            "stage1_cond=gvar(197)==1\n"
            "stage1_mode=exact\n"
            "stage1_city=23\n"
            "stage1_map=12\n"
            "stage1_elev=1\n"
            "stage1_script=83\n"
            "stage1_tile=16890\n"
            "stage1_turnin_map=9\n"
            "stage1_turnin_elev=0\n"
            "stage1_turnin_script=76\n"
            "stage1_turnin_pid=16777269\n"
            "stage1_turnin_tile=18492\n"
            "stage1_ready_to_turnin=0\n\n"
            "[Quest.ArdinSecond]\n"
            "location_msg=1502\n"
            "gvar=233\n"
            "display_val=1\n"
            "completed_val=3\n"
            "rpu_only=0\n"
            "giver_map=9\n"
            "giver_elev=0\n"
            "giver_script=76\n"
            "giver_pid=16777269\n"
            "giver_tile=18492\n"
            "giver_cond=gvar(233)==0 & stat(4)>=4\n"
            "stage1_cond=gvar(233)==1\n"
            "stage1_mode=exact\n"
            "stage1_map=9\n"
            "stage1_elev=0\n"
            "stage1_script=76\n"
            "stage1_pid=16777269\n"
            "stage1_tile=18492\n"
            "stage1_turnin_cond=item(278)>=3\n\n"
            "[Quest.ConservativeHidden]\n"
            "location_msg=1502\n"
            "gvar=299\n"
            "display_val=1\n"
            "completed_val=2\n"
            "giver_map=9\n"
            "giver_elev=0\n"
            "giver_script=99\n"
            "stage1_cond=gvar(299)==1\n"
            "stage1_mode=multi_target\n"
            "stage1_map=9\n"
            "stage1_elev=0\n"
            "stage1_script=99\n"
            "stage1_tile=19000\n\n"
            "[Quest.RpuOnlyEpa]\n"
            "location_msg=1519\n"
            "gvar=750\n"
            "display_val=1\n"
            "completed_val=2\n"
            "rpu_only=1\n"
            "giver_map=170\n"
            "giver_elev=0\n"
            "giver_script=1400\n"
            "giver_cond=gvar(750)==0\n"
            "stage1_cond=gvar(750)==1\n"
            "stage1_map=170\n"
            "stage1_elev=0\n"
            "stage1_script=1400\n"
            "stage1_ready_to_turnin=1\n";

        MapGraph graph;
        QuestGuidanceDb db;
        std::string err;
        CHECK(graph.parse(portalsText, &err));
        CHECK(db.parse(questsText, &err));
        CHECK(db.questCount() == 4);
        // Verify stages sorted ascending: stage1 then stage10
        CHECK(db.quests()[0].stages.size() == 2);
        CHECK(db.quests()[0].stages[0].stageNumber == 1);
        CHECK(db.quests()[0].stages[1].stageNumber == 10);

        TestWorld w;
        w.stats[4] = 6;
        QuestEvalCallbacks cb = w.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cb;
        ctx.currentMap = 9;
        ctx.currentElev = 0;
        ctx.currentTile = 18500;

        std::vector<MapNpcSnapshot> npcs = {
            { 1001, 76, 16777269, 18492, 0, true, false }, // Ardin
            { 1002, 99, 16777299, 18505, 0, true, false }, // Target 1 (5 hexes from 18500)
            { 1003, 99, 16777299, 18510, 0, true, false }, // Target 2 (10 hexes from 18500)
        };

        QuestGuidanceEvaluator eval;
        eval.prepare(graph, db, 64);

        QuestEvalOptions opts;
        PrimaryQuestSelector primary;

        // 4a. Both Smiley and ArdinSecond available; ConservativeHidden stays None.
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.isEnabled());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::AvailableAmberExclaim);
        CHECK(eval.markerForObjectId(1002) == OverheadMarkerKind::None);

        // 4b. Priority arbitration on Ardin (obj 1001):
        // Smiley in-progress (silver ?) + ArdinSecond available (!) -> ! wins!
        w.gvars[197] = 1;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::AvailableAmberExclaim);

        // Make ArdinSecond active with item=2 (<3) -> both silver ? -> silver ? when mode=2, None when mode=1.
        w.gvars[233] = 1;
        w.items[278] = 2;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::InProgressSilverQuestion);

        opts.overheadMarkersMode = 1;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::None);

        // Item flips 2 -> 3: ArdinSecond becomes TurnInGoldQuestion even in mode=1!
        w.items[278] = 3;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::TurnInGoldQuestion);

        // Set ArdinSecond as primary quest -> upgrades to TrackedTurnInGold!
        primary.active = true;
        primary.locationMsgId = 1502;
        primary.gvar = 233;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::TrackedTurnInGold);

        // Mode 0 (overhead off) + compass on -> downgrades TrackedTurnInGold to TrackedTargetDiamond!
        opts.overheadMarkersMode = 0;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::TrackedTargetDiamond);

        // Restore mode=2, test combat suppression (INV-1).
        opts.overheadMarkersMode = 2;
        ctx.inCombat = true;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.npcMarkers().empty());
        CHECK(!eval.primaryState().valid);
        ctx.inCombat = false;

        // Test MultiTarget remaining count & nearest target binding.
        w.gvars[299] = 1;
        primary.locationMsgId = 1502;
        primary.gvar = 299;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.primaryState().valid);
        CHECK(eval.primaryState().route.status == RouteStatus::MultiTarget);
        CHECK(eval.primaryState().remainingTargets == 2);
        CHECK(eval.primaryState().boundTargetObjectId == 1002);
        CHECK(eval.markerForObjectId(1002) == OverheadMarkerKind::TrackedTargetDiamond);
        CHECK(eval.markerForObjectId(1003) == OverheadMarkerKind::TrackedTargetDiamond);

        // Test town_enemy_gvar, hostile_lvar, dead, hostile suppression (INV-2).
        w.gvars[197] = 0;
        w.gvars[233] = 3; // completed
        w.gvars[299] = 2; // completed
        primary.active = false;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::AvailableAmberExclaim);

        w.gvars[68] = 1; // GVAR_ENEMY_KLAMATH
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::None);
        w.gvars[68] = 0;

        w.setLvar(1001, 5, 1); // hostile_lvar
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::None);
        w.setLvar(1001, 5, 0);

        // Failed state hides everything (INV-3).
        w.gvars[205] = 1;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.questStates()[0].state == QuestLifecycleState::Failed);
        CHECK(eval.markerForObjectId(1001) == OverheadMarkerKind::None);
        w.gvars[205] = 0;

        // Vanilla profile filters out RPU quest cleanly with 0 OOB.
        opts.profile = QuestGuidanceProfile::Fo2Vanilla;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(eval.evaluatedRpuOnlyQuestCount() == 0);
        CHECK(eval.vanillaOutOfBoundsCount() == 0);
        CHECK(eval.questStates()[3].filteredByProfile);

        // Unsupported profile disables completely.
        opts.profile = QuestGuidanceProfile::Unsupported;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        CHECK(!eval.isEnabled());
        CHECK(eval.npcMarkers().empty());

        // 4c. Zero-allocation steady-state buffer capacity invariance over 1,000 iterations.
        opts.profile = QuestGuidanceProfile::Fo2Hf162dRpu;
        w.gvars[197] = 1;
        primary.active = true;
        primary.locationMsgId = 1502;
        primary.gvar = 197;
        eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        EvaluatorBufferCapacities beforeCaps = eval.getBufferCapacities();
        for (int iter = 0; iter < 1000; ++iter) {
            w.gvars[197] = (iter % 3); // cycles 0, 1, 2
            eval.evaluateCached(graph, db, ctx, opts, primary, npcs.data(), npcs.size());
        }
        EvaluatorBufferCapacities afterCaps = eval.getBufferCapacities();
        CHECK(beforeCaps == afterCaps);
    }

    // 5. Read-only LVAR probe zero-side-effect memory-byte invariance (SPEC.md §2 Rule 2).
    {
        std::vector<int> lvarMem = { 0x11223344, 0, 5, -7, 0x55AA1234, 42, 99, 0x7FFFFFFF };
        const std::vector<int> snapshot = lvarMem;
        int out = 12345;

        // Valid reads within script slice [offset=2, count=4]
        CHECK(questPeekLvarFromTable(4, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 0, &out) && out == 5);
        CHECK(questPeekLvarFromTable(4, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 1, &out) && out == -7);
        CHECK(questPeekLvarFromTable(4, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 3, &out) && out == 42);

        // Reject uninitialized offset == -1, zero count, system script (type == 0), invalid type (< 0)
        out = 777;
        CHECK(!questPeekLvarFromTable(4, -1, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 0, &out) && out == 0);
        out = 777;
        CHECK(!questPeekLvarFromTable(4, 2, 0, lvarMem.data(), static_cast<int>(lvarMem.size()), 0, &out) && out == 0);
        out = 777;
        CHECK(!questPeekLvarFromTable(0, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 0, &out) && out == 0);
        out = 777;
        CHECK(!questPeekLvarFromTable(-1, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 0, &out) && out == 0);

        // Reject negative index, index >= localVarsCount, index beyond mapLocalVarsLength, null buffer, overflow
        CHECK(!questPeekLvarFromTable(4, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), -1, &out) && out == 0);
        CHECK(!questPeekLvarFromTable(4, 2, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 4, &out) && out == 0);
        CHECK(!questPeekLvarFromTable(4, 6, 4, lvarMem.data(), static_cast<int>(lvarMem.size()), 2, &out) && out == 0);
        CHECK(!questPeekLvarFromTable(4, 2, 4, nullptr, static_cast<int>(lvarMem.size()), 0, &out) && out == 0);
        CHECK(!questPeekLvarFromTable(4, 2, 4, lvarMem.data(), 0, 0, &out) && out == 0);
        CHECK(!questPeekLvarFromTable(4, std::numeric_limits<int>::max() - 1, 10, lvarMem.data(), static_cast<int>(lvarMem.size()), 5, &out) && out == 0);

        // Byte-for-byte invariant: zero mutation of gMapLocalVars memory and length.
        CHECK(lvarMem.size() == snapshot.size());
        CHECK(std::memcmp(lvarMem.data(), snapshot.data(), lvarMem.size() * sizeof(int)) == 0);
    }

    // 6. Phase 4B-1: QuestHintsDb parser, UTF-8 BOM, inline punctuation, and Vanilla override (#13).
    {
        const std::string hintsIni =
            "\xEF\xBB\xBF"
            "; QuestHints v1\n"
            "[Header]\n"
            "version=1\n"
            "\n"
            "[Quest.KlamathSmiley]\n"
            "stage1_l1=Mrs. Buckner said Smiley headed west to Toxic Caves; bring boots #1.\n"
            "stage1_l1_vanilla=Vanilla note: head west to Toxic Caves.\n"
            "stage1_l3=Enter Toxic Caves west of Klamath and climb down.\\nFind Smiley on level 2.\n"
            "stage1_l3_vanilla=Vanilla lead: Toxic Caves B1.\n"
            "stage2_l1=Smiley is safe; report back to Buckner House.\n"
            "stage2_l3=Talk to Mrs. Buckner in Klamath Downtown.\n"
            "\n"
            "[Quest.KlamathRpuOnly]\n"
            "stage1_l1=RPU exclusive clue.\n";

        QuestHintsDb hints;
        std::string err;
        CHECK(hints.parse(hintsIni, &err));
        CHECK(hints.questCount() == 2);

        // HF162D/RPU gets default L1/L3 with inline ';' and '#' preserved and '\n' unescaped.
        const std::string* rpuL1 = hints.getStageL1Hint("Quest.KlamathSmiley", 1, QuestGuidanceProfile::Fo2Hf162dRpu);
        CHECK(rpuL1 != nullptr && rpuL1->find("boots #1.") != std::string::npos && rpuL1->find(';') != std::string::npos);
        const std::string* rpuL3 = hints.getStageL3Hint("Quest.KlamathSmiley", 1, QuestGuidanceProfile::Fo2Hf162dRpu);
        CHECK(rpuL3 != nullptr && rpuL3->find('\n') != std::string::npos);

        // Vanilla profile gets *_vanilla override when present, and falls back to base when absent.
        const std::string* vanL1 = hints.getStageL1Hint("Quest.KlamathSmiley", 1, QuestGuidanceProfile::Fo2Vanilla);
        CHECK(vanL1 != nullptr && *vanL1 == "Vanilla note: head west to Toxic Caves.");
        const std::string* vanL3 = hints.getStageL3Hint("Quest.KlamathSmiley", 1, QuestGuidanceProfile::Fo2Vanilla);
        CHECK(vanL3 != nullptr && *vanL3 == "Vanilla lead: Toxic Caves B1.");
        const std::string* vanS2 = hints.getStageL1Hint("Quest.KlamathSmiley", 2, QuestGuidanceProfile::Fo2Vanilla);
        CHECK(vanS2 != nullptr && vanS2->find("Buckner House") != std::string::npos);

        // Unknown stage or quest returns nullptr.
        CHECK(hints.getStageL1Hint("Quest.KlamathSmiley", 3, QuestGuidanceProfile::Fo2Hf162dRpu) == nullptr);
        CHECK(hints.getStageL1Hint("Quest.DoesNotExist", 1, QuestGuidanceProfile::Fo2Hf162dRpu) == nullptr);
    }

    // 7. Phase 4B-1: Mode visibility matrix (Modes 0..3) & 3-second Sense Pulse curve (#15).
    {
        // Mode 0 (Progressive Explorer): 0 persistent !/? and 0 persistent compass.
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::AvailableAmberExclaim, 3, false, false));
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::TurnInGoldQuestion, 0, false, false));
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::TrackedTurnInGold, 3, true, false));
        CHECK(!questShouldShowEdgeCompass(QuestGuidanceMode::ProgressiveExplorer, 3, false));

        // Mode 0 during 3s Sense Pulse: visible turn-in ? at L0/L1; portal/compass at L2; exact diamond + elevator at L3.
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::AvailableAmberExclaim, 3, false, true));
        CHECK(questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::TurnInGoldQuestion, 0, false, true));
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::TrackedTargetDiamond, 2, true, true));
        CHECK(questShouldShowWorldNpcMarker(QuestGuidanceMode::ProgressiveExplorer, OverheadMarkerKind::TrackedTargetDiamond, 3, true, true));

        bool softDir = false;
        CHECK(!questShouldShowWorldPrimaryWaypoint(QuestGuidanceMode::ProgressiveExplorer, RouteStatus::PortalHop, 1, true, &softDir));
        CHECK(questShouldShowWorldPrimaryWaypoint(QuestGuidanceMode::ProgressiveExplorer, RouteStatus::PortalHop, 2, true, &softDir) && softDir);
        CHECK(!questShouldShowWorldPrimaryWaypoint(QuestGuidanceMode::ProgressiveExplorer, RouteStatus::DirectTarget, 2, true, &softDir));
        CHECK(questShouldShowWorldPrimaryWaypoint(QuestGuidanceMode::ProgressiveExplorer, RouteStatus::DirectTarget, 3, true, &softDir) && !softDir);

        CHECK(!questShouldShowEdgeCompass(QuestGuidanceMode::ProgressiveExplorer, 1, true));
        CHECK(questShouldShowEdgeCompass(QuestGuidanceMode::ProgressiveExplorer, 2, true));
        CHECK(!questShouldShowElevatorHighlight(QuestGuidanceMode::ProgressiveExplorer, 2));
        CHECK(questShouldShowElevatorHighlight(QuestGuidanceMode::ProgressiveExplorer, 3));
        CHECK(questMapDisplayLevel(QuestGuidanceMode::ProgressiveExplorer, 1) == QuestMapDisplayLevel::None);
        CHECK(questMapDisplayLevel(QuestGuidanceMode::ProgressiveExplorer, 2) == QuestMapDisplayLevel::AreaCircle);
        CHECK(questMapDisplayLevel(QuestGuidanceMode::ProgressiveExplorer, 3) == QuestMapDisplayLevel::Exact);

        // Mode 1 (Modern CRPG): no persistent !; persistent turn-in ?; auto L2 circles; pulse-only compass; elevator active.
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::ModernCrpg, OverheadMarkerKind::AvailableAmberExclaim, 0, false, true));
        CHECK(questShouldShowWorldNpcMarker(QuestGuidanceMode::ModernCrpg, OverheadMarkerKind::TurnInGoldQuestion, 0, false, false));
        CHECK(!questShouldShowEdgeCompass(QuestGuidanceMode::ModernCrpg, 0, false));
        CHECK(questShouldShowEdgeCompass(QuestGuidanceMode::ModernCrpg, 0, true));
        CHECK(questShouldShowElevatorHighlight(QuestGuidanceMode::ModernCrpg, 0));
        CHECK(questMapDisplayLevel(QuestGuidanceMode::ModernCrpg, 0) == QuestMapDisplayLevel::AreaCircle);
        CHECK(questMapDisplayLevel(QuestGuidanceMode::ModernCrpg, 3) == QuestMapDisplayLevel::Exact);

        // Mode 2 (Classic Guided) & Mode 3 (Off / Purist).
        CHECK(questShouldShowWorldNpcMarker(QuestGuidanceMode::ClassicGuided, OverheadMarkerKind::AvailableAmberExclaim, 0, false, false));
        CHECK(questShouldShowEdgeCompass(QuestGuidanceMode::ClassicGuided, 0, false));
        CHECK(!questShouldShowWorldNpcMarker(QuestGuidanceMode::Off, OverheadMarkerKind::TrackedTurnInGold, 3, true, true));
        CHECK(!questShouldShowEdgeCompass(QuestGuidanceMode::Off, 3, true));
        CHECK(!questShouldShowElevatorHighlight(QuestGuidanceMode::Off, 3));
        CHECK(questMapDisplayLevel(QuestGuidanceMode::Off, 3) == QuestMapDisplayLevel::None);

        // 3-second Sense Pulse curve (200ms fade-in, 2000ms hold, 800ms fade-out) + rapid tap refresh + reduceMotion.
        QuestSensePulseState pulse;
        CHECK(!pulse.isActive(1000u));
        CHECK(pulse.alpha(1000u, false) == 0.0f);

        pulse.trigger(1000u, 3000u);
        CHECK(pulse.isActive(1000u));
        CHECK(std::fabs(pulse.alpha(1100u, false) - 0.5f) < 0.01f);  // mid fade-in
        CHECK(std::fabs(pulse.alpha(1200u, false) - 1.0f) < 0.01f);  // hold start
        CHECK(std::fabs(pulse.alpha(2500u, false) - 1.0f) < 0.01f);  // hold mid
        CHECK(std::fabs(pulse.alpha(3600u, false) - 0.5f) < 0.01f);  // mid fade-out (400ms remaining / 800ms)
        CHECK(!pulse.isActive(4000u));
        CHECK(pulse.alpha(4000u, false) == 0.0f);

        // reduceMotion: instant full alpha while active, 0 when expired.
        pulse.trigger(5000u, 3000u);
        CHECK(pulse.alpha(5010u, true) == 1.0f);
        CHECK(pulse.alpha(7950u, true) == 1.0f);
        CHECK(pulse.alpha(8000u, true) == 0.0f);

        // Rapid re-tap during hold extends endMs cleanly without dropping alpha back to 0.
        pulse.trigger(10000u, 3000u);
        CHECK(std::fabs(pulse.alpha(11500u, false) - 1.0f) < 0.01f);
        pulse.trigger(11500u, 3000u);
        CHECK(pulse.endMs == 14500u);
        CHECK(std::fabs(pulse.alpha(11550u, false) - 1.0f) < 0.01f);
        pulse.cancel();
        CHECK(!pulse.isActive(11550u));
        CHECK(pulse.alpha(11550u, false) == 0.0f);
    }

    // 8. Phase 4B-1: Progressive Manager — Barter-safe dialog (#1), 10-min/map/6h maturity (#2),
    //    combat/hostile/failed abort (#3), multi-quest coalesce (#4), stage advance reset (#5),
    //    manual 0->1->2->3 stepping & hide (#6/#14), third-party turnin (#7), RPU skip (#13),
    //    and handheld_meta.ini roundtrip & backward compat (#10/#11).
    {
        const std::string progQuestsIni =
            "[Quest.BucknerOne]\n"
            "location_msg=1502\n"
            "gvar=197\n"
            "display_val=1\n"
            "completed_val=3\n"
            "rpu_only=0\n"
            "town_enemy_gvar=68\n"
            "hostile_lvar=5\n"
            "failed_cond=gvar(205)==1\n"
            "giver_map=9\n"
            "giver_elev=0\n"
            "giver_script=76\n"
            "giver_pid=16777275\n"
            "giver_cond=gvar(197)==0\n"
            "stage1_cond=gvar(197)==1\n"
            "stage1_map=12\n"
            "stage1_tile=15000\n"
            "stage1_turnin_map=9\n"
            "stage1_turnin_script=76\n"
            "stage1_turnin_pid=16777275\n"
            "stage2_cond=gvar(197)==2\n"
            "stage2_map=9\n"
            "stage2_tile=18500\n"
            "stage2_turnin_map=9\n"
            "stage2_turnin_script=76\n"
            "stage2_turnin_pid=16777275\n"
            "stage2_ready_to_turnin=1\n"
            "\n"
            "[Quest.BucknerTwo]\n"
            "location_msg=1502\n"
            "gvar=233\n"
            "display_val=1\n"
            "completed_val=3\n"
            "rpu_only=0\n"
            "giver_map=9\n"
            "giver_elev=0\n"
            "giver_script=76\n"
            "giver_pid=16777275\n"
            "giver_cond=gvar(233)==0\n"
            "stage1_cond=gvar(233)==1\n"
            "stage1_map=9\n"
            "stage1_tile=18600\n"
            "stage1_turnin_map=9\n"
            "stage1_turnin_script=76\n"
            "stage1_turnin_pid=16777275\n"
            "\n"
            "[Quest.ThirdPartyTurnin]\n"
            "location_msg=1502\n"
            "gvar=250\n"
            "display_val=1\n"
            "completed_val=2\n"
            "rpu_only=0\n"
            "giver_map=9\n"
            "giver_script=10\n"
            "giver_pid=16777210\n"
            "giver_cond=gvar(250)==0\n"
            "stage1_cond=gvar(250)==1\n"
            "stage1_map=9\n"
            "stage1_tile=18700\n"
            "stage1_turnin_map=9\n"
            "stage1_turnin_script=99\n"
            "stage1_turnin_pid=16777299\n"
            "\n"
            "[Quest.RpuOnlyClue]\n"
            "location_msg=1502\n"
            "gvar=700\n"
            "display_val=1\n"
            "completed_val=2\n"
            "rpu_only=1\n"
            "giver_map=9\n"
            "giver_script=76\n"
            "giver_pid=16777275\n"
            "giver_cond=gvar(700)==0\n"
            "stage1_cond=gvar(700)==1\n"
            "stage1_map=9\n"
            "stage1_tile=18800\n";

        const std::string progHintsIni =
            "[Quest.BucknerOne]\n"
            "stage1_l1=Look west toward the toxic caves.\n"
            "stage2_l1=Return to Mrs. Buckner now.\n"
            "[Quest.BucknerTwo]\n"
            "stage1_l1=Ask around the bathhouse.\n"
            "[Quest.ThirdPartyTurnin]\n"
            "stage1_l1=Check with the third-party contact.\n"
            "[Quest.RpuOnlyClue]\n"
            "stage1_l1=RPU only hint.\n";

        QuestGuidanceDb db;
        QuestHintsDb hints;
        MapGraph graph;
        std::string err;
        CHECK(graph.parse("M 9 2 0\nM 12 2 0\n", &err));
        CHECK(db.parse(progQuestsIni, &err));
        CHECK(hints.parse(progHintsIni, &err));

        // Verify unique tracker-field lookup.
        CHECK(db.findQuestIndexByTrackerFields(1502, 197, 1, 3) == 0);
        CHECK(db.findQuestIndexByTrackerFields(1502, 233, 1, 3) == 1);

        TestWorld w;
        QuestEvalCallbacks cbs = w.makeCallbacks();
        QuestEvalContext ctx;
        ctx.callbacks = &cbs;
        ctx.currentMap = 9;
        ctx.currentElev = 0;

        QuestGuidanceEvaluator eval;
        eval.prepare(graph, db, 16);
        QuestEvalOptions opts;
        PrimaryQuestSelector noPrimary;

        DialogSpeakerInfo buckner { 1001, 76, 16777275, true, false, "Mrs. Buckner" };
        DialogSpeakerInfo thirdParty { 1002, 99, 16777299, true, false, "Contact" };

        auto collectSnaps = [&]() {
            std::vector<ActiveQuestStageSnapshot> snaps;
            for (const QuestEvalResult& qr : eval.questStates()) {
                if (qr.state == QuestLifecycleState::ActiveStage && qr.activeStageIndex >= 0 && !qr.filteredByProfile) {
                    const QuestDef& q = db.quests()[static_cast<size_t>(qr.questIndex)];
                    snaps.push_back({ q.id, qr.questIndex, q.stages[static_cast<size_t>(qr.activeStageIndex)].stageNumber });
                }
            }
            return snaps;
        };

        // 8a. Newly accepted quest in same dialog MUST NOT upgrade to L1; immediate re-click (< 10 min, same map, < 6h) MUST NOT upgrade (#2).
        QuestProgressiveManager mgr;
        w.gvars[197] = 0;
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, 10000u);
        mgr.beginDialogSession(buckner, collectSnaps());
        w.gvars[197] = 1; // accepted during dialog!
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, 10050u);
        RevisitDialogResult r0 = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), 10050u, &ctx);
        CHECK(r0.upgradedCount == 0);
        CHECK(mgr.getHintTier("Quest.BucknerOne") == 0);

        // Short 30-minute in-game rest (18,000 ticks) & 9m59s real-time (599s) on SAME map -> STILL NOT mature!
        for (int i = 0; i < 119; ++i) {
            mgr.advanceRealTimeMs(5000u); // 595s
        }
        mgr.advanceRealTimeMs(4000u); // 599s
        mgr.onMapObserved(9); // same map
        mgr.beginDialogSession(buckner, collectSnaps());
        RevisitDialogResult rImmature = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), 10050u + 18000u, &ctx);
        CHECK(rImmature.upgradedCount == 0);
        CHECK(mgr.getHintTier("Quest.BucknerOne") == 0);

        // Barter round-trip inside dialog MUST NOT end session prematurely (#1).
        mgr.advanceRealTimeMs(1000u); // Now exactly 600s (10 minutes) -> mature!
        mgr.beginDialogSession(buckner, collectSnaps());
        mgr.setDialogInBarter(true);
        RevisitDialogResult rDuringBarter = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), 10050u + 18000u, &ctx);
        CHECK(rDuringBarter.upgradedCount == 0);
        CHECK(mgr.isInDialogSession());
        // Nested re-entry during dialog/barter also stays at depth 2 -> 1 without premature trigger.
        mgr.setDialogInBarter(false);
        mgr.beginDialogSession(buckner, collectSnaps());
        CHECK(mgr.dialogSessionDepth() == 2);
        RevisitDialogResult rInner = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), 10050u + 18000u, &ctx);
        CHECK(rInner.upgradedCount == 0);
        CHECK(mgr.dialogSessionDepth() == 1);
        // Outermost exit back to map triggers 10-minute real-time revisit L0 -> L1!
        RevisitDialogResult rOuter = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), 10050u + 18000u, &ctx);
        CHECK(rOuter.upgradedCount == 1);
        CHECK(rOuter.speakerName == "Mrs. Buckner");
        CHECK(mgr.getHintTier("Quest.BucknerOne") == 1);

        // 8b. Stage-advance auto-reset (#5): stage 1 (hintTier=3) -> stage 2 resets to hintTier=0 & visitedOtherMap=false!
        CHECK(mgr.stepHintTier("Quest.BucknerOne", 1, 9, 30000u) == 2);
        CHECK(mgr.stepHintTier("Quest.BucknerOne", 1, 9, 30000u) == 3);
        mgr.onMapObserved(12); // visited other map on stage 1
        CHECK(mgr.getEntry("Quest.BucknerOne")->visitedOtherMap);
        w.gvars[197] = 2; // advances to Stage 2!
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, 50000u);
        CHECK(mgr.getHintTier("Quest.BucknerOne") == 0);
        CHECK(!mgr.getEntry("Quest.BucknerOne")->visitedOtherMap);
        CHECK(mgr.getEntry("Quest.BucknerOne")->accumRealSec == 0u);
        CHECK(mgr.getEntry("Quest.BucknerOne")->stageStartGameTicks == 50000u);

        // 8c. Combat / hostile / hostile-LVAR / failed abort (#3), plus 6-hour game-time maturity (216,000 ticks).
        const uint32_t sixHoursLater = 50000u + kQuestRevisitMaturityGameTicks;
        // Combat abort:
        mgr.beginDialogSession(buckner, collectSnaps());
        CHECK(mgr.endDialogSession(QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            true, buckner, db, hints, eval.questStates(), sixHoursLater, &ctx).upgradedCount == 0);
        // Hostile speaker abort:
        DialogSpeakerInfo hostileBuckner = buckner;
        hostileBuckner.hostile = true;
        mgr.beginDialogSession(buckner, collectSnaps());
        CHECK(mgr.endDialogSession(QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, hostileBuckner, db, hints, eval.questStates(), sixHoursLater, &ctx).upgradedCount == 0);
        // Hostile LVAR abort:
        w.setLvar(1001, 5, 1);
        mgr.beginDialogSession(buckner, collectSnaps());
        CHECK(mgr.endDialogSession(QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), sixHoursLater, &ctx).upgradedCount == 0);
        w.setLvar(1001, 5, 0);
        // Failed quest abort:
        mgr.beginDialogSession(buckner, collectSnaps());
        w.gvars[205] = 1; // failed_cond triggers!
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, sixHoursLater);
        CHECK(mgr.endDialogSession(QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, buckner, db, hints, eval.questStates(), sixHoursLater, &ctx).upgradedCount == 0);
        w.gvars[205] = 0;

        // 8d. Multi-quest same-NPC coalescing (#4) + visitedOtherMap maturity + RPU skip under Vanilla (#13).
        w.gvars[197] = 2;
        w.gvars[233] = 1;
        w.gvars[700] = 1; // RPU-only quest on same NPC
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, 100000u);
        mgr.onMapObserved(12); // visited other map -> all active quests now mature!
        mgr.onMapObserved(9);  // returned to map 9

        // Under Vanilla profile, RPU-only quest must NOT upgrade; the 2 vanilla quests coalesce to upgradedCount==2!
        opts.profile = QuestGuidanceProfile::Fo2Vanilla;
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.beginDialogSession(buckner, collectSnaps());
        RevisitDialogResult rMulti = mgr.endDialogSession(
            QuestGuidanceMode::ProgressiveExplorer, QuestGuidanceProfile::Fo2Vanilla,
            false, buckner, db, hints, eval.questStates(), 100100u, &ctx);
        CHECK(rMulti.upgradedCount == 2);
        CHECK(mgr.getHintTier("Quest.BucknerOne") == 1);
        CHECK(mgr.getHintTier("Quest.BucknerTwo") == 1);
        CHECK(mgr.getHintTier("Quest.RpuOnlyClue") == 0);
        opts.profile = QuestGuidanceProfile::Fo2Hf162dRpu;

        // 8e. Third-party turn-in NPC revisit (#7) via 6-hour game-time threshold.
        w.gvars[250] = 1;
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        mgr.syncActiveStages(collectSnaps(), 9, 200000u);
        mgr.beginDialogSession(thirdParty, collectSnaps());
        RevisitDialogResult rTurnin = mgr.endDialogSession(
            QuestGuidanceMode::ModernCrpg, QuestGuidanceProfile::Fo2Hf162dRpu,
            false, thirdParty, db, hints, eval.questStates(), 200000u + kQuestRevisitMaturityGameTicks, &ctx);
        CHECK(rTurnin.upgradedCount == 1);
        CHECK(mgr.getHintTier("Quest.ThirdPartyTurnin") == 1);

        // 8f. Manual stepped 0->1->2->3 (strictly +1, never skips) & Hide/Reset to 0 (#6/#14).
        CHECK(mgr.resetHintTier("Quest.ThirdPartyTurnin"));
        CHECK(mgr.getHintTier("Quest.ThirdPartyTurnin") == 0);
        CHECK(mgr.stepHintTier("Quest.ThirdPartyTurnin", 1, 9, 300000u) == 1);
        CHECK(mgr.stepHintTier("Quest.ThirdPartyTurnin", 1, 9, 300000u) == 2);
        CHECK(mgr.stepHintTier("Quest.ThirdPartyTurnin", 1, 9, 300000u) == 3);
        CHECK(mgr.stepHintTier("Quest.ThirdPartyTurnin", 1, 9, 300000u) == 3); // capped at 3
        CHECK(mgr.resetHintTier("Quest.ThirdPartyTurnin"));
        CHECK(mgr.getHintTier("Quest.ThirdPartyTurnin") == 0);

        // 8g. handheld_meta.ini [quest_guidance] roundtrip, 4-field legacy compat, old-save tolerance & S/L pruning (#10/#11).
        CHECK(mgr.stepHintTier("Quest.BucknerTwo", 1, 9, 100000u) == 2); // tier 1 -> 2
        const std::string savedIni = "[quest_tracker]\nnext_seq=4\npinned=1\n\n" + mgr.serializeMetaSection();
        CHECK(savedIni.find("[quest_guidance]") != std::string::npos);
        CHECK(savedIni.find("version=1") != std::string::npos);
        CHECK(savedIni.find("Quest.BucknerTwo=1,2,1,100000,0") != std::string::npos);

        QuestProgressiveManager reloaded;
        CHECK(reloaded.deserializeMetaSection(savedIni));
        CHECK(reloaded.getHintTier("Quest.BucknerTwo") == 2);
        CHECK(reloaded.getEntry("Quest.BucknerTwo")->visitedOtherMap);

        // 4-field backward-compat format (without accumRealSec) parses cleanly.
        QuestProgressiveManager compat4;
        CHECK(compat4.deserializeMetaSection("[quest_guidance]\nversion=1\nQuest.BucknerOne=1,2,1,184200\n"));
        CHECK(compat4.getHintTier("Quest.BucknerOne") == 2);
        CHECK(compat4.getEntry("Quest.BucknerOne")->accumRealSec == 0u);

        // Old v1.3.4 save without [quest_guidance] cleanly resets to empty / hintTier=0.
        CHECK(!reloaded.deserializeMetaSection("[quest_tracker]\nnext_seq=2\npinned=\n"));
        CHECK(reloaded.entryCount() == 0);
        CHECK(reloaded.getHintTier("Quest.BucknerTwo") == 0);

        // S/L pruning: loading a save whose stage/active state no longer matches discards stale hintTier!
        CHECK(reloaded.deserializeMetaSection(savedIni));
        w.gvars[233] = 0; // S/L to before Quest.BucknerTwo was accepted!
        w.gvars[197] = 1; // S/L to earlier Stage 1 (saved had Stage 2, tier 1)!
        eval.evaluateCached(graph, db, ctx, opts, noPrimary, nullptr, 0);
        reloaded.syncActiveStages(collectSnaps(), 9, 1000u);
        CHECK(reloaded.getEntry("Quest.BucknerTwo") == nullptr);
        CHECK(reloaded.getHintTier("Quest.BucknerTwo") == 0);
        CHECK(reloaded.getHintTier("Quest.BucknerOne") == 0); // Stage mismatch reset to L0!
    }

    // Completion override decision matrix (completed wins; failure -> 2 closed-not-completed).
    {
        CHECK(questGuidanceDecideCompletionOverride(true, true, true, true) == 1);
        CHECK(questGuidanceDecideCompletionOverride(true, true, true, false) == 1);
        CHECK(questGuidanceDecideCompletionOverride(false, false, true, true) == 2);
        CHECK(questGuidanceDecideCompletionOverride(true, false, true, true) == 2);
        CHECK(questGuidanceDecideCompletionOverride(false, false, true, false) == 0);
        CHECK(questGuidanceDecideCompletionOverride(false, false, false, false) == 0);
        CHECK(questGuidanceDecideCompletionOverride(false, false, false, true) == 0);
        CHECK(questGuidanceDecideCompletionOverride(true, false, true, false) == -1);
        CHECK(questGuidanceDecideCompletionOverride(true, false, false, false) == -1);
    }

    std::printf("quest_guidance_test: ok\n");
    return EXIT_SUCCESS;
}
