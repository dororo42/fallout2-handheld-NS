#include "quest_guidance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if !defined(QUEST_GUIDANCE_LOGIC_ONLY)
#include <SDL.h>

#include "art.h"
#include "combat.h"
#include "combat_tactics.h"
#include "critter.h"
#include "db.h"
#include "debug.h"
#include "exploration_ux.h"
#include "game.h"
#include "game_charset.h"
#include "game_vars.h"
#include "hud_layout.h"
#include "input.h"
#include "inventory.h"
#include "map.h"
#include "message.h"
#include "mui.h"
#include "mui_draw.h"
#include "mui_notify.h"
#include "mui_screens.h"
#include "mui_skin.h"
#include "object.h"
#include "party_member.h"
#include "perk.h"
#include "proto.h"
#include "quest_tracker.h"
#include "scripts.h"
#include "settings.h"
#include "skill.h"
#include "stat.h"
#include "svga.h"
#include "text_object.h"
#include "tile.h"
#include "touch_hud.h"
#include "window_manager.h"
#include "world_view.h"
#include "worldmap.h"
#endif

namespace fallout {

// Pure read-only bounds-checked LVAR probe.
// Never mutates or allocates map local variable storage.
bool questPeekLvarFromTable(
    int scriptType,
    int localVarsOffset,
    int localVarsCount,
    const int* mapLocalVars,
    int mapLocalVarsLength,
    int lvarIdx,
    int* outVal)
{
    if (outVal != nullptr) {
        *outVal = 0;
    }
    // Reject invalid or system/map scripts (only spatial/timed/item/critter have local vars).
    if (scriptType <= 0) {
        return false;
    }
    if (lvarIdx < 0 || localVarsCount <= 0 || lvarIdx >= localVarsCount) {
        return false;
    }
    if (localVarsOffset < 0 || mapLocalVars == nullptr || mapLocalVarsLength <= 0) {
        return false;
    }
    // Overflow-safe upper bound check against gMapLocalVarsLength.
    if (localVarsOffset >= mapLocalVarsLength || lvarIdx >= mapLocalVarsLength - localVarsOffset) {
        return false;
    }
    const int val = mapLocalVars[localVarsOffset + lvarIdx];
    if (outVal != nullptr) {
        *outVal = val;
    }
    return true;
}

#if !defined(QUEST_GUIDANCE_LOGIC_ONLY)

namespace {

    constexpr uint32_t kEvalThrottleMs = 200u;
    constexpr size_t kMaxVfsFileBytes = 4u * 1024u * 1024u;
    constexpr size_t kMaxFrameBindings = 512u;
    constexpr size_t kMaxRoofFadeSlots = 32u;
    constexpr uint32_t kRoofRevealFadeMs = 180u;
    constexpr float kPi = 3.14159265f;

    // Runtime state (strictly NO raw Object* cached across frames).
    MapGraph gMapGraph;
    QuestGuidanceDb gQuestDb;
    QuestHintsDb gQuestHintsDb;
    QuestGuidanceEvaluator gEvaluator;
    QuestProgressiveManager gProgressive;
    QuestSensePulseState gSensePulse;

    bool gAssetsAttempted = false;
    bool gAssetsLoaded = false;
    bool gHintsAttempted = false;
    std::string gLoadedHintsLangTag;
    bool gProfileChecked = false;
    QuestGuidanceProfile gActiveProfile = QuestGuidanceProfile::Unsupported;

    bool gCacheDirty = true;
    uint32_t gLastEvalMs = 0;
    uint32_t gLastRealTickMs = 0;
    int gLastEvalMap = -1;
    int gLastEvalElev = -1;
    bool gLastEvalInCombat = false;
    int gLastPrimaryKey = -1;
    int gLastGuidanceMode = -1;
    int gLastOverheadMode = -1;
    bool gLastCompassEnabled = true;

    // Deferred dialog session end (used when dialog script queued pending combat/map request).
    bool gPendingDialogEnd = false;
    int gPendingDialogSpeakerSid = -1;

    // Fixed-size roof-lift smooth fade table (zero heap allocations).
    struct RoofFadeSlot {
        int objectId = -1;
        bool wasOccluded = false;
        uint32_t revealStartMs = 0;
        uint32_t lastSeenFrame = 0;
    };
    RoofFadeSlot gRoofFadeSlots[kMaxRoofFadeSlots];
    uint32_t gOverlayFrameCounter = 0;

    // One-shot radius entry notification state.
    int gNotifiedRadiusQuestIdx = -1;
    int gNotifiedRadiusStageIdx = -1;
    bool gWasInRadiusZone = false;

    // Pre-allocated scratch buffers reused across frames (zero hot-path heap allocation).
    std::vector<MapNpcSnapshot> gNpcSnapshots;
    std::vector<ActiveQuestStageSnapshot> gActiveStageSnapshots;
    std::vector<MuiRect> gHudAvoidRects;
    std::vector<SDL_FPoint> gPolyScratch;
    std::u32string gCachedCompassLabel;
    std::u32string gCachedPortalHint;
    bool gHasCachedMinimapRect = false;
    MuiRect gCachedMinimapNormRect {};

    QuestGuidanceOverlayStats gLastOverlayStats {};

    QuestGuidanceMode currentGuidanceMode()
    {
        return questGuidanceModeFromInt(settings.handheld.quest_guidance_mode);
    }

    void resetRoofFadeSlots()
    {
        for (size_t i = 0; i < kMaxRoofFadeSlots; ++i) {
            gRoofFadeSlots[i] = RoofFadeSlot {};
        }
        gOverlayFrameCounter = 0;
    }

    RoofFadeSlot* acquireRoofFadeSlot(int objectId)
    {
        size_t emptyIdx = kMaxRoofFadeSlots;
        size_t oldestIdx = 0;
        uint32_t oldestFrame = gRoofFadeSlots[0].lastSeenFrame;
        for (size_t i = 0; i < kMaxRoofFadeSlots; ++i) {
            if (gRoofFadeSlots[i].objectId == objectId) {
                gRoofFadeSlots[i].lastSeenFrame = gOverlayFrameCounter;
                return &gRoofFadeSlots[i];
            }
            if (gRoofFadeSlots[i].objectId == -1 && emptyIdx == kMaxRoofFadeSlots) {
                emptyIdx = i;
            }
            if (gRoofFadeSlots[i].lastSeenFrame < oldestFrame) {
                oldestFrame = gRoofFadeSlots[i].lastSeenFrame;
                oldestIdx = i;
            }
        }
        size_t slotIdx = (emptyIdx < kMaxRoofFadeSlots) ? emptyIdx : oldestIdx;
        gRoofFadeSlots[slotIdx] = RoofFadeSlot {};
        gRoofFadeSlots[slotIdx].objectId = objectId;
        gRoofFadeSlots[slotIdx].lastSeenFrame = gOverlayFrameCounter;
        return &gRoofFadeSlots[slotIdx];
    }

    bool equalsIgnoreCaseAsciiLocal(const char* a, const char* b)
    {
        if (a == nullptr || b == nullptr) {
            return false;
        }
        while (*a != '\0' && *b != '\0') {
            unsigned char ca = static_cast<unsigned char>(*a);
            unsigned char cb = static_cast<unsigned char>(*b);
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + ('a' - 'A'));
            if (ca != cb) {
                return false;
            }
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    }

    std::string resolveHintsLanguageTag()
    {
        auto classify = [](const char* lang) -> const char* {
            if (lang == nullptr || lang[0] == '\0') {
                return nullptr;
            }
            if (equalsIgnoreCaseAsciiLocal(lang, "cht")
                || equalsIgnoreCaseAsciiLocal(lang, "tchinese")
                || equalsIgnoreCaseAsciiLocal(lang, "traditional")) {
                return "cht";
            }
            if (equalsIgnoreCaseAsciiLocal(lang, "chinese")
                || equalsIgnoreCaseAsciiLocal(lang, "chs")
                || equalsIgnoreCaseAsciiLocal(lang, "schinese")
                || equalsIgnoreCaseAsciiLocal(lang, "simplified")) {
                return "chs";
            }
            if (equalsIgnoreCaseAsciiLocal(lang, "english")
                || equalsIgnoreCaseAsciiLocal(lang, "en")) {
                return "en";
            }
            return nullptr;
        };

        if (const char* tag = classify(settings.system.language.c_str())) {
            return tag;
        }
        if (const char* tag = classify(gameCharsetUiLanguage())) {
            return tag;
        }
        return "en";
    }

    // Stack-only transient object lookup used strictly inside questGuidanceUpdateFrame().
    struct FrameObjectBindings {
        int ids[kMaxFrameBindings];
        Object* objs[kMaxFrameBindings];
        size_t count = 0;
    };

    int effectiveObjectId(const Object* obj)
    {
        if (obj == nullptr) {
            return -1;
        }
        if (obj->id > 0) {
            return obj->id;
        }
        if (obj->sid > 0) {
            // Preserve script type bits (24..27) so critter/item/scenery SIDs never collide.
            return -(100000 + (obj->sid & 0x0FFFFFFF));
        }
        return -(0x20000000 + std::max(0, obj->tile));
    }

    int resolveObjectScriptIndexReadOnly(Object* obj)
    {
        if (obj == nullptr) {
            return -1;
        }
        if (obj->sid != -1 && obj->sid != 0) {
            ScriptType st = scriptTypeFromSid(obj->sid);
            if (st > SCRIPT_TYPE_SYSTEM && st < SCRIPT_TYPE_COUNT) {
                Script* script = nullptr;
                if (scriptGetScript(obj->sid, &script) == 0 && script != nullptr && script->index >= 0) {
                    return script->index;
                }
            }
        }
        return obj->scriptIndex;
    }

    void stripExtensionInPlace(char* buf)
    {
        if (buf == nullptr) {
            return;
        }
        char* dot = std::strchr(buf, '.');
        if (dot != nullptr) {
            *dot = '\0';
        }
    }

    bool readVfsTextFile(const char* primaryPath, const char* altPath, std::string* out)
    {
        if (out == nullptr) {
            return false;
        }
        out->clear();
        File* stream = fileOpen(primaryPath, "rb");
        if (stream == nullptr && altPath != nullptr) {
            stream = fileOpen(altPath, "rb");
        }
        if (stream == nullptr) {
            return false;
        }
        char chunk[4096];
        for (;;) {
            size_t n = fileRead(chunk, 1, sizeof(chunk), stream);
            if (n == 0) {
                break;
            }
            if (out->size() + n > kMaxVfsFileBytes) {
                fileClose(stream);
                out->clear();
                return false;
            }
            out->append(chunk, n);
        }
        fileClose(stream);
        return !out->empty();
    }

    void detectGameProfile()
    {
        gProfileChecked = true;
        gActiveProfile = QuestGuidanceProfile::Unsupported;

        char arroyoName[64] = {};
        char klamathName[64] = {};
        char denName[64] = {};
        char script10[64] = {};
        char script76[64] = {};

        if (wmMapIdxToName(MAP_ARROYO_VILLAGE, arroyoName, sizeof(arroyoName)) != 0
            || wmMapIdxToName(MAP_KLAMATH_1, klamathName, sizeof(klamathName)) != 0
            || wmMapIdxToName(MAP_DEN_ENTRANCE, denName, sizeof(denName)) != 0) {
            return;
        }
        stripExtensionInPlace(arroyoName);
        stripExtensionInPlace(klamathName);
        stripExtensionInPlace(denName);

        if (scriptsGetFileName(10, script10, sizeof(script10)) != 0
            || scriptsGetFileName(76, script76, sizeof(script76)) != 0) {
            return;
        }

        gActiveProfile = detectQuestGuidanceProfile(
            gGameGlobalVarsLength,
            wmMapMaxCount(),
            scriptsGetListLength(),
            arroyoName,
            klamathName,
            denName,
            script10,
            script76);

        debugPrint("\nQuestGuidance: profile=%s (gvars=%d maps=%d scripts=%d)\n",
            questGuidanceProfileName(gActiveProfile),
            gGameGlobalVarsLength,
            wmMapMaxCount(),
            scriptsGetListLength());
    }

    void ensureAssetsLoaded()
    {
        if (gAssetsAttempted) {
            return;
        }
        gAssetsAttempted = true;
        gAssetsLoaded = false;

        std::string portalsText;
        std::string questsText;
        if (!readVfsTextFile("quests\\map_portals.dat", "quests/map_portals.dat", &portalsText)) {
            debugPrint("\nQuestGuidance: quests\\map_portals.dat not found in VFS; guidance disabled.\n");
            return;
        }
        if (!readVfsTextFile("quests\\quest_guidance.ini", "quests/quest_guidance.ini", &questsText)) {
            debugPrint("\nQuestGuidance: quests\\quest_guidance.ini not found in VFS; guidance disabled.\n");
            return;
        }

        std::string err;
        if (!gMapGraph.parse(portalsText, &err)) {
            debugPrint("\nQuestGuidance: failed to parse map_portals.dat: %s\n", err.c_str());
            gMapGraph.clear();
            return;
        }
        if (!gQuestDb.parse(questsText, &err)) {
            debugPrint("\nQuestGuidance: failed to parse quest_guidance.ini: %s\n", err.c_str());
            gMapGraph.clear();
            gQuestDb.clear();
            return;
        }

        gEvaluator.prepare(gMapGraph, gQuestDb, 256);
        gNpcSnapshots.reserve(256);
        gActiveStageSnapshots.reserve(64);
        gHudAvoidRects.reserve(static_cast<size_t>(HudElementId::Count) + 4);
        gPolyScratch.reserve(16);
        gAssetsLoaded = true;

        debugPrint("\nQuestGuidance: loaded %zu maps, %zu portal edges, %zu quests.\n",
            gMapGraph.mapCount(),
            gMapGraph.edgeCount(),
            gQuestDb.questCount());
    }

    void ensureHintsLoaded()
    {
        const std::string tag = resolveHintsLanguageTag();
        if (gHintsAttempted && gLoadedHintsLangTag == tag) {
            return;
        }
        gHintsAttempted = true;
        gLoadedHintsLangTag = tag;
        gQuestHintsDb.clear();

        auto tryLoadTag = [&](const std::string& langTag) -> bool {
            std::string winPath = "quests\\quest_hints_" + langTag + ".ini";
            std::string posixPath = "quests/quest_hints_" + langTag + ".ini";
            std::string content;
            if (!readVfsTextFile(winPath.c_str(), posixPath.c_str(), &content)) {
                return false;
            }
            std::string err;
            if (!gQuestHintsDb.parse(content, &err)) {
                debugPrint("\nQuestGuidance: failed to parse %s: %s\n", posixPath.c_str(), err.c_str());
                gQuestHintsDb.clear();
                return false;
            }
            debugPrint("\nQuestGuidance: loaded %zu quest hint entries from %s.\n",
                gQuestHintsDb.questCount(), posixPath.c_str());
            return true;
        };

        if (!tryLoadTag(tag) && tag != "en") {
            tryLoadTag("en");
        }
    }

    std::string formatRawCeInt(int msgId, const char* fallback, int value)
    {
        const char* pattern = muiText(msgId, fallback);
        std::string out;
        if (pattern != nullptr) {
            bool used = false;
            for (const char* p = pattern; *p != '\0'; ++p) {
                if (*p == '%' && p[1] == 'd' && !used) {
                    out += std::to_string(value);
                    used = true;
                    ++p;
                } else if (*p == '%' && p[1] == '%') {
                    out.push_back('%');
                    ++p;
                } else {
                    out.push_back(*p);
                }
            }
        }
        return out;
    }

    std::string formatRawCeStr(int msgId, const char* fallback, const char* arg)
    {
        const char* pattern = muiText(msgId, fallback);
        std::string out;
        if (pattern != nullptr) {
            bool used = false;
            for (const char* p = pattern; *p != '\0'; ++p) {
                if (*p == '%' && p[1] == 's' && !used) {
                    if (arg != nullptr) {
                        out += arg;
                    }
                    used = true;
                    ++p;
                } else if (*p == '%' && p[1] == '%') {
                    out.push_back('%');
                    ++p;
                } else {
                    out.push_back(*p);
                }
            }
        }
        return out;
    }

    // Safe message substitution without raw format string UB.
    std::u32string formatCeInt(int msgId, const char* fallback, int value)
    {
        const char* pattern = muiText(msgId, fallback);
        std::string out;
        if (pattern != nullptr) {
            bool used = false;
            for (const char* p = pattern; *p != '\0'; ++p) {
                if (*p == '%' && p[1] == 'd' && !used) {
                    out += std::to_string(value);
                    used = true;
                    ++p;
                } else if (*p == '%' && p[1] == '%') {
                    out.push_back('%');
                    ++p;
                } else {
                    out.push_back(*p);
                }
            }
        }
        return muiDecodeGameText(out.c_str());
    }

    std::u32string formatCeStr(int msgId, const char* fallback, const char* arg)
    {
        const char* pattern = muiText(msgId, fallback);
        std::string out;
        if (pattern != nullptr) {
            bool used = false;
            for (const char* p = pattern; *p != '\0'; ++p) {
                if (*p == '%' && p[1] == 's' && !used) {
                    if (arg != nullptr) {
                        out += arg;
                    }
                    used = true;
                    ++p;
                } else if (*p == '%' && p[1] == '%') {
                    out.push_back('%');
                    ++p;
                } else {
                    out.push_back(*p);
                }
            }
        }
        return muiDecodeGameText(out.c_str());
    }

    std::u32string asciiToU32(const std::string& s)
    {
        return std::u32string(s.begin(), s.end());
    }

    const char* lookupCityNameRaw(int cityId)
    {
        if (!cityIsValid(cityId)) {
            return nullptr;
        }
        MessageListItem item {};
        item.num = 1500 + cityId;
        if (messageListGetItem(&gMapMessageList, &item) && item.text != nullptr && item.text[0] != '\0') {
            return item.text;
        }
        return nullptr;
    }

    void rebuildCachedCompassLabels()
    {
        gCachedCompassLabel.clear();
        gCachedPortalHint.clear();

        const PrimaryGuidanceState& ps = gEvaluator.primaryState();
        if (!ps.valid || gDude == nullptr) {
            return;
        }

        const RouteResult& route = ps.route;
        int refTile = -1;
        if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
            refTile = route.firstEdge.tile;
        } else {
            refTile = route.targetTile;
        }

        int distHex = (tileIsValid(gDude->tile) && tileIsValid(refTile))
            ? questHexTileDistance(gDude->tile, refTile)
            : -1;
        std::u32string distText;
        if (distHex >= 0 && distHex < 10000) {
            distText = asciiToU32(std::to_string(distHex) + "m");
        }

        if (route.portalBlocked) {
            gCachedPortalHint = muiDecodeGameText(muiText(1914, "Path Locked - Check Prerequisites"));
        } else if (route.status == RouteStatus::WorldmapExit) {
            if (route.worldmapTarget.valid && route.worldmapTarget.cityKnown) {
                const char* cityRaw = lookupCityNameRaw(route.worldmapTarget.targetCity);
                if (cityRaw != nullptr) {
                    gCachedPortalHint = formatCeStr(1908, "Exit Area -> %s", cityRaw);
                } else {
                    gCachedPortalHint = formatCeStr(1908, "Exit Area -> %s", muiText(320, "World Map"));
                }
            } else if (route.worldmapTarget.valid && !route.worldmapTarget.cityKnown) {
                gCachedPortalHint = muiDecodeGameText(muiText(1912, "Location Unknown - Investigate Clues"));
            } else {
                gCachedPortalHint = formatCeStr(1908, "Exit Area -> %s", muiText(320, "World Map"));
            }
        } else if (route.status == RouteStatus::PortalHop && route.hasFirstEdge) {
            if (route.firstEdge.kind == PortalEdgeKind::Elevator && route.firstEdge.elevatorLevel >= 0) {
                gCachedPortalHint = formatCeInt(1910, "Elevator -> Level %d", route.firstEdge.elevatorLevel + 1);
            } else if (mapIsValid(route.firstEdge.nextMap)) {
                char* nextMapName = mapGetName(static_cast<Map>(route.firstEdge.nextMap), static_cast<MapElevation>(route.firstEdge.nextElev));
                if (nextMapName != nullptr && nextMapName[0] != '\0') {
                    gCachedPortalHint = formatCeStr(1909, "Go to: %s", nextMapName);
                } else {
                    gCachedPortalHint = muiDecodeGameText(muiText(1399, "Exit"));
                }
            } else {
                gCachedPortalHint = muiDecodeGameText(muiText(1399, "Exit"));
            }
        } else if (route.status == RouteStatus::MultiTarget && ps.remainingTargets > 0) {
            gCachedPortalHint = formatCeInt(1913, "%d targets remaining", ps.remainingTargets);
        }

        if (!gCachedPortalHint.empty() && !distText.empty()) {
            gCachedCompassLabel = distText + U" · " + gCachedPortalHint;
        } else if (!gCachedPortalHint.empty()) {
            gCachedCompassLabel = gCachedPortalHint;
        } else if (!distText.empty()) {
            gCachedCompassLabel = distText;
        } else {
            gCachedCompassLabel = muiDecodeGameText(muiText(1907, "Active Waypoint"));
        }
    }

    // Engine read-only evaluation callbacks.
    int cbGetGvar(void* /*ud*/, int idx)
    {
        return (gGameGlobalVars != nullptr && idx >= 0 && idx < gGameGlobalVarsLength)
            ? gGameGlobalVars[idx]
            : 0;
    }

    int cbGetMvar(void* /*ud*/, int idx)
    {
        return (gMapGlobalVars != nullptr && idx >= 0 && idx < gMapGlobalVarsLength)
            ? gMapGlobalVars[idx]
            : 0;
    }

    int cbGetLvar(void* ud, int objectId, int idx)
    {
        if (ud == nullptr || objectId == -1 || idx < 0) {
            return 0;
        }
        const auto* bindings = static_cast<const FrameObjectBindings*>(ud);
        Object* found = nullptr;
        for (size_t i = 0; i < bindings->count; ++i) {
            if (bindings->ids[i] == objectId) {
                found = bindings->objs[i];
                break;
            }
        }
        if (found == nullptr && bindings->count >= kMaxFrameBindings) {
            // Rare fallback for maps with >512 scripted objects at one elevation.
            for (Object* obj = objectFindFirstAtElevation(gElevation); obj != nullptr; obj = objectFindNextAtElevation()) {
                if (effectiveObjectId(obj) == objectId) {
                    found = obj;
                    break;
                }
            }
        }
        if (found == nullptr) {
            return 0;
        }
        int val = 0;
        if (!questPeekObjectLvar(found, idx, &val)) {
            return 0;
        }
        return val;
    }

    int cbGetStat(void* /*ud*/, int statIdx)
    {
        if (gDude == nullptr || statIdx < STAT_FIRST || statIdx >= STAT_COUNT) {
            return 0;
        }
        return critterGetStat(gDude, static_cast<Stat>(statIdx));
    }

    int cbGetSkill(void* /*ud*/, int skillIdx)
    {
        if (gDude == nullptr || skillIdx < SKILL_FIRST || skillIdx >= SKILL_COUNT) {
            return 0;
        }
        return skillGetValue(gDude, static_cast<Skill>(skillIdx));
    }

    int cbGetItemCount(void* /*ud*/, int pid)
    {
        if (gDude == nullptr || pid <= 0) {
            return 0;
        }
        return objectGetCarriedQuantityByProtoId(gDude, ProtoId(pid));
    }

    int cbGetPartyItemCount(void* /*ud*/, int pid)
    {
        if (gDude == nullptr || pid <= 0) {
            return 0;
        }
        int total = objectGetCarriedQuantityByProtoId(gDude, ProtoId(pid));
        std::vector<Object*> members = get_all_party_members_objects(false);
        for (Object* member : members) {
            if (member != nullptr && member != gDude && !critterIsDead(member)) {
                total += objectGetCarriedQuantityByProtoId(member, ProtoId(pid));
            }
        }
        return total;
    }

    int cbGetPerkRank(void* /*ud*/, int perkIdx)
    {
        if (gDude == nullptr || perkIdx < PERK_FIRST || perkIdx >= PERK_COUNT) {
            return 0;
        }
        return perkGetRank(gDude, static_cast<Perk>(perkIdx));
    }

    int cbGetLevel(void* /*ud*/)
    {
        return (gDude != nullptr) ? pcGetStat(PC_STAT_LEVEL) : 1;
    }

    int cbGetKarma(void* /*ud*/)
    {
        return (gGameGlobalVars != nullptr && GVAR_PLAYER_REPUTATION < gGameGlobalVarsLength)
            ? gGameGlobalVars[GVAR_PLAYER_REPUTATION]
            : 0;
    }

    int cbGetTimeHour(void* /*ud*/)
    {
        return gameTimeGetHour() / 100;
    }

    bool cbIsAreaKnown(void* /*ud*/, int areaId)
    {
        return cityIsValid(areaId) && wmAreaIsKnown(static_cast<City>(areaId));
    }

    // Geometry & rendering helpers (zero heap allocation).
    bool tileToOutputXY(int tile, float scale, float* outX, float* outY)
    {
        if (!tileIsValid(tile) || outX == nullptr || outY == nullptr) {
            return false;
        }
        int worldX = 0;
        int worldY = 0;
        if (tileToScreenXY(tile, &worldX, &worldY) != 0) {
            return false;
        }
        int screenX = 0;
        int screenY = 0;
        worldViewWorldToScreen(worldX + 16, worldY + 8, &screenX, &screenY);
        *outX = screenX * scale;
        *outY = screenY * scale;
        return true;
    }

    MuiColor scaleAlpha(MuiColor c, float factor)
    {
        int a = static_cast<int>(std::lround(static_cast<float>(c.a) * std::clamp(factor, 0.0f, 1.0f)));
        return c.withAlpha(static_cast<Uint8>(std::clamp(a, 0, 255)));
    }

    void drawDiamondShape(float cx, float cy, float halfW, float halfH, MuiColor fill, MuiColor stroke, float strokeW)
    {
        gPolyScratch.clear();
        gPolyScratch.push_back({ cx, cy - halfH });
        gPolyScratch.push_back({ cx + halfW, cy });
        gPolyScratch.push_back({ cx, cy + halfH });
        gPolyScratch.push_back({ cx - halfW, cy });
        muiFillConvex(gPolyScratch, fill);
        if (strokeW > 0.0f) {
            muiDrawPolyline(gPolyScratch, strokeW, stroke, true);
        }
    }

    // Zero-heap-allocation vector dashed circle using gPolyScratch.
    void drawDashedCircle(float cx, float cy, float radiusPx, float strokeW, MuiColor color)
    {
        if (radiusPx <= 1.0f || color.a == 0) {
            return;
        }
        constexpr int kDashCount = 16;
        constexpr int kArcSteps = 2;
        const float stepRad = (2.0f * kPi) / static_cast<float>(kDashCount);
        const float dashSpan = stepRad * 0.58f;
        for (int i = 0; i < kDashCount; ++i) {
            const float a0 = static_cast<float>(i) * stepRad;
            gPolyScratch.clear();
            for (int s = 0; s <= kArcSteps; ++s) {
                const float a = a0 + dashSpan * (static_cast<float>(s) / static_cast<float>(kArcSteps));
                gPolyScratch.push_back({ cx + std::cos(a) * radiusPx, cy + std::sin(a) * radiusPx });
            }
            muiDrawPolyline(gPolyScratch, strokeW, color, false);
        }
    }

    // Strictly read-only, bounds-checked roof tile check at a map hex tile.
    bool questIsTileOccludedByRoof(int tile, MapElevation elevation)
    {
        if (!tileRoofIsVisible() || !tileIsValid(tile)) {
            return false;
        }
        const int elev = static_cast<int>(elevation);
        if (!elevationIsValid(elev) || _square[elev] == nullptr) {
            return false;
        }
        const int sqTile = squareTileFromTile(tile);
        if (!squareGridTileIsValid(sqTile)) {
            return false;
        }
        const RoofTileFrmId roofFrm(_square[elev]->tileFid[sqTile]);
        TileFrameId frameId = roofFrm.frameId<TileFrameId>();
        if (frameId == TileFrameId::Invalid) {
            frameId = TileFrameId::Last;
        }
        return frameId != TileFrameId::Grid
            && (roofFrm.flags() & TileFlags::TemporarilyHidden) == TileFlags::None;
    }

    // Strictly read-only, bounds-checked roof pixel opacity check in world-buffer space.
    bool questRoofPixelOccludesWorldPoint(int wx, int wy, MapElevation elevation)
    {
        if (!tileRoofIsVisible()) {
            return false;
        }
        const int elev = static_cast<int>(elevation);
        if (!elevationIsValid(elev) || _square[elev] == nullptr) {
            return false;
        }
        int tileX = 0;
        int tileY = 0;
        squareTileScreenToCoordRoof(wx, wy, elevation, &tileX, &tileY);
        if (tileX < 0 || tileX >= SQUARE_GRID_WIDTH || tileY < 0 || tileY >= SQUARE_GRID_HEIGHT) {
            return false;
        }
        const int idx = SQUARE_GRID_WIDTH * tileY + tileX;
        if (!squareGridTileIsValid(idx)) {
            return false;
        }
        const RoofTileFrmId roofFrm(_square[elev]->tileFid[idx]);
        TileFrameId frameId = roofFrm.frameId<TileFrameId>();
        if (frameId == TileFrameId::Invalid) {
            frameId = TileFrameId::Last;
        }
        if (frameId == TileFrameId::Grid
            || (roofFrm.flags() & TileFlags::TemporarilyHidden) != TileFlags::None) {
            return false;
        }
        CacheEntry* handle = nullptr;
        Art* art = artLock(frameId, &handle);
        if (art == nullptr) {
            return false;
        }
        bool hit = false;
        unsigned char* data = artGetFrameData(art);
        if (data != nullptr) {
            int rx = 0;
            int ry = 0;
            if (squareTileToRoofScreenXY(idx, &rx, &ry, elevation) == 0) {
                const int width = artGetWidth(art);
                const int height = artGetHeight(art);
                const int lx = wx - rx;
                const int ly = wy - ry;
                if (width > 0 && height > 0 && lx >= 0 && lx < width && ly >= 0 && ly < height) {
                    hit = (data[width * ly + lx] != 0);
                }
            }
        }
        artUnlock(handle);
        return hit;
    }

    // Restrained 1998 CRT retro phosphor badges (dark translucent backing + thin amber/gold rim).
    void drawOverheadBadge(
        MuiContext& ui,
        float cx,
        float cy,
        OverheadMarkerKind kind,
        float alphaScale,
        bool reduceMotion)
    {
        if (alphaScale <= 0.01f) {
            return;
        }
        const MuiTheme& theme = muiTheme();
        const MuiThemePalette& pal = muiSkinPalette();

        static const std::u32string kExclaim = U"!";
        static const std::u32string kQuestion = U"?";

        const float pulse = reduceMotion
            ? 0.5f
            : (0.5f + 0.5f * std::sin(static_cast<float>(ui.now) * 0.0045f));
        const float bobY = reduceMotion
            ? 0.0f
            : (-ui.dp(1.2f) * pulse);

        switch (kind) {
        case OverheadMarkerKind::AvailableAmberExclaim: {
            const float badgeH = ui.dp(15.5f);
            const float radius = badgeH * 0.5f;
            const float y = cy + bobY * 0.45f;
            muiFillCircle(cx, y, radius, scaleAlpha(pal.crtBg.withAlpha(192), alphaScale));
            muiStrokeCircle(cx, y, radius, ui.dp(1.35f), scaleAlpha(pal.warningAccent.withAlpha(215), alphaScale));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kExclaim, textRect, ui.dp(11.5f), scaleAlpha(pal.warningAccent.withAlpha(235), alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TurnInGoldQuestion: {
            const float badgeH = ui.dp(17.0f);
            const float radius = badgeH * 0.5f;
            const float y = cy + bobY * 0.8f;
            MuiColor halo = scaleAlpha(pal.focusBracket.withAlpha(static_cast<Uint8>(28 + 22 * pulse)), alphaScale);
            muiFillCircle(cx, y, radius + ui.dp(2.0f + 0.9f * pulse), halo);
            muiFillCircle(cx, y, radius, scaleAlpha(pal.crtBg.withAlpha(210), alphaScale));
            muiStrokeCircle(cx, y, radius, ui.dp(1.5f), scaleAlpha(pal.focusBracket.withAlpha(235), alphaScale));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(12.2f), scaleAlpha(pal.focusBracket, alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TrackedTurnInGold: {
            const float badgeH = ui.dp(18.5f);
            const float radius = badgeH * 0.5f;
            const float y = cy + bobY;
            MuiColor aura = scaleAlpha(pal.warningAccent.withAlpha(static_cast<Uint8>(36 + 26 * pulse)), alphaScale);
            muiFillCircle(cx, y, radius + ui.dp(2.6f + 1.0f * pulse), aura);
            drawDiamondShape(
                cx, y,
                radius + ui.dp(2.2f),
                radius + ui.dp(2.2f),
                scaleAlpha(pal.crtBg.withAlpha(218), alphaScale),
                scaleAlpha(pal.focusBracket, alphaScale),
                ui.dp(1.5f));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(12.8f), scaleAlpha(pal.focusBracket, alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TrackedTargetDiamond: {
            const float halfW = ui.dp(7.5f);
            const float halfH = ui.dp(8.5f);
            const float y = cy + bobY * 0.55f;
            drawDiamondShape(
                cx, y,
                halfW,
                halfH,
                scaleAlpha(pal.crtBg.withAlpha(202), alphaScale),
                scaleAlpha(pal.warningAccent.withAlpha(230), alphaScale),
                ui.dp(1.5f));
            drawDiamondShape(
                cx, y,
                halfW * 0.38f,
                halfH * 0.38f,
                scaleAlpha(pal.focusBracket.withAlpha(235), alphaScale),
                scaleAlpha(pal.focusBracket, 0.0f),
                0.0f);
            break;
        }
        case OverheadMarkerKind::InProgressSilverQuestion: {
            const float badgeH = ui.dp(14.5f);
            const float radius = badgeH * 0.5f;
            muiFillCircle(cx, cy, radius, scaleAlpha(pal.panelBg.withAlpha(170), alphaScale));
            muiStrokeCircle(cx, cy, radius, ui.dp(1.1f), scaleAlpha(theme.textDim.withAlpha(165), alphaScale));
            MuiRect textRect = { cx - radius, cy - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(10.8f), scaleAlpha(theme.textDim.withAlpha(200), alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::None:
            break;
        }
    }

    bool hasNearbyAboveTileFloatingText(int tile)
    {
        if (!tileIsValid(tile)) {
            return false;
        }
        const int count = textObjectsGetCount();
        for (int i = 0; i < count; ++i) {
            TextObjectView view {};
            if (!textObjectGetView(i, &view)) {
                continue;
            }
            if (view.aboveTile && tileIsValid(view.tile) && questHexTileDistance(tile, view.tile) <= 1) {
                return true;
            }
        }
        return false;
    }

    float rectIntersectionArea(const MuiRect& a, const MuiRect& b)
    {
        float x1 = std::max(a.x, b.x);
        float y1 = std::max(a.y, b.y);
        float x2 = std::min(a.right(), b.right());
        float y2 = std::min(a.bottom(), b.bottom());
        if (x2 <= x1 || y2 <= y1) {
            return 0.0f;
        }
        return (x2 - x1) * (y2 - y1);
    }

    bool rectOverlapsWithPad(const MuiRect& a, const MuiRect& b, float pad)
    {
        return a.x < b.right() + pad && a.right() + pad > b.x
            && a.y < b.bottom() + pad && a.bottom() + pad > b.y;
    }

    void collectVisibleHudRects(MuiContext& ui)
    {
        gHudAvoidRects.clear();
        touchHudCollectVisibleRects(&gHudAvoidRects);
        // Also avoid the live HUD minimap box (supports both circular Retro radar and Classic minimap).
        MuiRect miniBox {};
        if (explorationUxGetHudMinimapRect(ui, &miniBox) && miniBox.w > 0.0f && miniBox.h > 0.0f) {
            gHudAvoidRects.push_back(miniBox);
        } else if (settings.handheld.hud_minimap && gHasCachedMinimapRect && gCachedMinimapNormRect.w > 0.0f && gCachedMinimapNormRect.h > 0.0f) {
            MuiRect scr = ui.screenRect();
            gHudAvoidRects.push_back({
                gCachedMinimapNormRect.x * scr.w,
                gCachedMinimapNormRect.y * scr.h,
                gCachedMinimapNormRect.w * scr.w,
                gCachedMinimapNormRect.h * scr.h,
            });
        }
    }

    bool overlapsAnyHudRect(const MuiRect& cand, float pad)
    {
        for (const MuiRect& r : gHudAvoidRects) {
            if (pad > 0.0f) {
                if (rectOverlapsWithPad(cand, r, pad)) {
                    return true;
                }
            } else {
                if (rectIntersectionArea(cand, r) > 0.0f) {
                    return true;
                }
            }
        }
        return false;
    }

    // Finds a non-overlapping compass rectangle inside [bounds] as close as possible
    // to the ideal ray-edge position (idealX, idealY). Guarantees zero intersection
    // with all visible HUD rects in gHudAvoidRects.
    bool placeCompassAvoidingHud(
        const MuiRect& bounds,
        float idealCenterX,
        float idealCenterY,
        float pillW,
        float pillH,
        float preferredPad,
        MuiRect* outRect)
    {
        const float minX = bounds.x;
        const float maxX = std::max(bounds.x, bounds.right() - pillW);
        const float minY = bounds.y;
        const float maxY = std::max(bounds.y, bounds.bottom() - pillH);

        auto clampRect = [&](float cx, float cy) -> MuiRect {
            return {
                std::clamp(cx - pillW * 0.5f, minX, maxX),
                std::clamp(cy - pillH * 0.5f, minY, maxY),
                pillW,
                pillH,
            };
        };

        MuiRect ideal = clampRect(idealCenterX, idealCenterY);
        if (!overlapsAnyHudRect(ideal, preferredPad)) {
            *outRect = ideal;
            return true;
        }

        const float pads[3] = { preferredPad, 1.0f, 0.0f };
        for (float pad : pads) {
            bool found = false;
            float bestDist2 = 1e30f;
            MuiRect best {};

            auto tryCandidate = [&](float cx, float cy) {
                MuiRect c = clampRect(cx, cy);
                if (overlapsAnyHudRect(c, pad)) {
                    return;
                }
                float dx = c.centerX() - ideal.centerX();
                float dy = c.centerY() - ideal.centerY();
                float d2 = dx * dx + dy * dy;
                if (!found || d2 < bestDist2) {
                    found = true;
                    bestDist2 = d2;
                    best = c;
                }
            };

            // Sample perimeter along all 4 edges (16 steps per edge) plus 2 inward bands.
            constexpr int kSteps = 16;
            const float spanX = std::max(1.0f, maxX - minX);
            const float spanY = std::max(1.0f, maxY - minY);
            const float insetFracs[3] = { 0.0f, 0.14f, 0.28f };
            for (float frac : insetFracs) {
                float lx = minX + spanX * frac + pillW * 0.5f;
                float rx = maxX - spanX * frac + pillW * 0.5f;
                float ty = minY + spanY * frac + pillH * 0.5f;
                float by = maxY - spanY * frac + pillH * 0.5f;
                if (lx > rx) {
                    lx = rx = (minX + maxX + pillW) * 0.5f;
                }
                if (ty > by) {
                    ty = by = (minY + maxY + pillH) * 0.5f;
                }
                for (int s = 0; s <= kSteps; ++s) {
                    float t = static_cast<float>(s) / static_cast<float>(kSteps);
                    float px = lx + (rx - lx) * t;
                    float py = ty + (by - ty) * t;
                    tryCandidate(px, ty);
                    tryCandidate(px, by);
                    tryCandidate(lx, py);
                    tryCandidate(rx, py);
                }
            }

            if (found) {
                // Final strict zero-intersection invariant check.
                if (!overlapsAnyHudRect(best, 0.0f)) {
                    *outRect = best;
                    return true;
                }
            }
        }
        return false;
    }

    void drawRotatedCompassArrow(float cx, float cy, float size, float angleRad, MuiColor fill, MuiColor rim)
    {
        const float rTip = size * 0.52f;
        const float rBack = size * 0.36f;
        const float ca = std::cos(angleRad);
        const float sa = std::sin(angleRad);
        const float px = -sa;
        const float py = ca;

        gPolyScratch.clear();
        gPolyScratch.push_back({ cx + ca * rTip, cy + sa * rTip });
        gPolyScratch.push_back({ cx - ca * rBack + px * (size * 0.36f), cy - sa * rBack + py * (size * 0.36f) });
        gPolyScratch.push_back({ cx - ca * (rBack * 0.35f), cy - sa * (rBack * 0.35f) });
        gPolyScratch.push_back({ cx - ca * rBack - px * (size * 0.36f), cy - sa * rBack - py * (size * 0.36f) });

        // Split non-convex chevron into two convex triangles for muiFillConvex.
        const SDL_FPoint tip = gPolyScratch[0];
        const SDL_FPoint left = gPolyScratch[1];
        const SDL_FPoint notch = gPolyScratch[2];
        const SDL_FPoint right = gPolyScratch[3];

        gPolyScratch.clear();
        gPolyScratch.push_back(tip);
        gPolyScratch.push_back(left);
        gPolyScratch.push_back(notch);
        muiFillConvex(gPolyScratch, fill);

        gPolyScratch.clear();
        gPolyScratch.push_back(tip);
        gPolyScratch.push_back(notch);
        gPolyScratch.push_back(right);
        muiFillConvex(gPolyScratch, fill);

        gPolyScratch.clear();
        gPolyScratch.push_back(tip);
        gPolyScratch.push_back(left);
        gPolyScratch.push_back(notch);
        gPolyScratch.push_back(right);
        muiDrawPolyline(gPolyScratch, std::max(1.0f, size * 0.08f), rim, true);
    }

    int getQuestHintTierByIndex(int questIndex)
    {
        if (questIndex < 0 || static_cast<size_t>(questIndex) >= gQuestDb.quests().size()) {
            return 0;
        }
        return gProgressive.getHintTier(gQuestDb.quests()[static_cast<size_t>(questIndex)].id);
    }

    int getPrimaryQuestHintTier()
    {
        const PrimaryGuidanceState& ps = gEvaluator.primaryState();
        if (!ps.valid) {
            return 0;
        }
        return getQuestHintTierByIndex(ps.questIndex);
    }

    void collectActiveStageSnapshots(std::vector<ActiveQuestStageSnapshot>* out)
    {
        out->clear();
        const auto& quests = gQuestDb.quests();
        for (const QuestEvalResult& qr : gEvaluator.questStates()) {
            if (qr.questIndex < 0 || static_cast<size_t>(qr.questIndex) >= quests.size()) {
                continue;
            }
            if (qr.filteredByProfile || qr.state != QuestLifecycleState::ActiveStage || qr.activeStageIndex < 0) {
                continue;
            }
            const QuestDef& q = quests[static_cast<size_t>(qr.questIndex)];
            if (static_cast<size_t>(qr.activeStageIndex) >= q.stages.size()) {
                continue;
            }
            ActiveQuestStageSnapshot snap;
            snap.questKey = q.id;
            snap.questIndex = qr.questIndex;
            snap.stageIndex = q.stages[static_cast<size_t>(qr.activeStageIndex)].stageNumber;
            out->push_back(std::move(snap));
        }
    }

    // Resolves an L2 search circle (center tile + radius in hexes) or L3 exact tile for an active quest
    // on the current map & elevation.
    bool resolveActiveQuestMapAnchor(
        int questIndex,
        const QuestEvalResult& qr,
        int curMap,
        int curElev,
        bool fuzzyOffset,
        int* outTile,
        int* outRadius,
        bool* outIsPortal)
    {
        if (outTile == nullptr || outRadius == nullptr || outIsPortal == nullptr) {
            return false;
        }
        *outTile = -1;
        *outRadius = 12;
        *outIsPortal = false;

        const auto& quests = gQuestDb.quests();
        if (questIndex < 0 || static_cast<size_t>(questIndex) >= quests.size()
            || qr.filteredByProfile || qr.townSuppressed
            || qr.state != QuestLifecycleState::ActiveStage || qr.activeStageIndex < 0) {
            return false;
        }
        const QuestDef& q = quests[static_cast<size_t>(questIndex)];
        if (static_cast<size_t>(qr.activeStageIndex) >= q.stages.size()) {
            return false;
        }
        const QuestStageDef& st = q.stages[static_cast<size_t>(qr.activeStageIndex)];

        int anchorMap = st.map;
        int anchorElev = st.elev;
        int anchorTile = st.tile;
        int radius = (st.mode == QuestStageMode::Radius && st.radius > 0) ? st.radius : 12;

        if (qr.readyToTurnIn && (st.turninMap >= 0 || st.turninScript >= 0)) {
            if (st.turninMap >= 0) {
                anchorMap = st.turninMap;
                anchorElev = st.turninElev;
            }
            if (st.turninTile >= 0) {
                anchorTile = st.turninTile;
            }
        }

        // Prefer live primary route tile when this is the primary tracked quest.
        const PrimaryGuidanceState& ps = gEvaluator.primaryState();
        if (ps.valid && ps.questIndex == questIndex) {
            const RouteResult& route = ps.route;
            if (route.status == RouteStatus::PortalHop) {
                if (route.hasFirstEdge && tileIsValid(route.firstEdge.tile)) {
                    *outTile = route.firstEdge.tile;
                    *outRadius = 10;
                    *outIsPortal = true;
                    return true;
                }
            } else if (route.status == RouteStatus::WorldmapExit) {
                // Edge Case #12: Never draw a portal circle for an undiscovered city!
                if (route.worldmapTarget.cityKnown && route.hasFirstEdge && tileIsValid(route.firstEdge.tile)) {
                    *outTile = route.firstEdge.tile;
                    *outRadius = 10;
                    *outIsPortal = true;
                    return true;
                }
                return false;
            } else if (tileIsValid(route.targetTile)
                && (route.status == RouteStatus::DirectTarget
                    || route.status == RouteStatus::MultiTarget
                    || route.status == RouteStatus::RadiusZone)) {
                anchorMap = curMap;
                anchorElev = curElev;
                anchorTile = route.targetTile;
                if (route.status == RouteStatus::RadiusZone && route.targetRadius > 0) {
                    radius = route.targetRadius;
                }
            }
        }

        if (anchorMap != curMap || anchorElev != curElev || !tileIsValid(anchorTile)) {
            return false;
        }

        int finalTile = anchorTile;
        if (fuzzyOffset && st.mode != QuestStageMode::Radius) {
            // Deterministic 2-hex offset so L2 circle naturally encloses indoor NPCs without dead-centering the exact pixel.
            int col = anchorTile % HEX_GRID_WIDTH;
            int row = anchorTile / HEX_GRID_WIDTH;
            const int dCol = ((questIndex * 7 + st.stageNumber * 3) % 5) - 2;
            const int dRow = ((questIndex * 11 + st.stageNumber * 5) % 5) - 2;
            col = std::clamp(col + dCol, 0, HEX_GRID_WIDTH - 1);
            row = std::clamp(row + dRow, 0, HEX_GRID_HEIGHT - 1);
            finalTile = row * HEX_GRID_WIDTH + col;
        }

        *outTile = finalTile;
        *outRadius = std::clamp(radius, 8, 16);
        *outIsPortal = false;
        return true;
    }

    void finalizePendingDialogSession(int speakerSid)
    {
        gPendingDialogEnd = false;
        gPendingDialogSpeakerSid = -1;

        if (!gProgressive.isInDialogSession()) {
            return;
        }
        if (!gGameLoaded || gDude == nullptr || mapIsLoading()
            || !gAssetsLoaded || gActiveProfile == QuestGuidanceProfile::Unsupported) {
            gProgressive.cancelDialogSession();
            return;
        }

        const QuestGuidanceMode mode = currentGuidanceMode();
        if (mode == QuestGuidanceMode::Off) {
            gProgressive.cancelDialogSession();
            return;
        }

        // Re-evaluate post-dialog GVARs & sync stage changes BEFORE revisit checks.
        questGuidanceUpdateFrame(true);

        // Locate live speaker safely by SID (NEVER dereference a pre-dialog Object*!).
        Object* liveSpeaker = nullptr;
        if (speakerSid != -1 && speakerSid != 0) {
            for (Object* obj = objectFindFirstAtElevation(gElevation); obj != nullptr; obj = objectFindNextAtElevation()) {
                if (obj->sid == speakerSid) {
                    liveSpeaker = obj;
                    break;
                }
            }
        }

        DialogSpeakerInfo speakerAfter {};
        FrameObjectBindings singleBinding {};
        if (liveSpeaker != nullptr && (liveSpeaker->flags & OBJECT_HIDDEN) == 0) {
            const ObjectType objType = FrmId(liveSpeaker).objectType();
            speakerAfter.objectId = effectiveObjectId(liveSpeaker);
            speakerAfter.scriptIndex = resolveObjectScriptIndexReadOnly(liveSpeaker);
            speakerAfter.pid = liveSpeaker->pid;
            speakerAfter.alive = (objType != OBJ_TYPE_CRITTER) || !critterIsDead(liveSpeaker);
            speakerAfter.hostile = (objType == OBJ_TYPE_CRITTER)
                && !objectIsPartyMember(liveSpeaker)
                && combatTacticsIsEnemy(liveSpeaker);
            const char* nm = objectGetName(liveSpeaker);
            if (nm != nullptr) {
                speakerAfter.name = nm;
            }
            singleBinding.ids[0] = speakerAfter.objectId;
            singleBinding.objs[0] = liveSpeaker;
            singleBinding.count = 1;
        } else {
            speakerAfter.alive = false;
        }

        QuestEvalCallbacks callbacks {};
        callbacks.userData = &singleBinding;
        callbacks.getLvar = cbGetLvar;

        QuestEvalContext evalCtx {};
        evalCtx.callbacks = &callbacks;
        evalCtx.currentMap = static_cast<int>(mapGetCurrentMap());
        evalCtx.currentElev = static_cast<int>(gElevation);
        evalCtx.inCombat = isInCombat();

        const RevisitDialogResult res = gProgressive.endDialogSession(
            mode,
            gActiveProfile,
            isInCombat(),
            speakerAfter,
            gQuestDb,
            gQuestHintsDb,
            gEvaluator.questStates(),
            gameTimeGetTime(),
            &evalCtx);

        if (res.upgradedCount == 1) {
            std::string toast = formatRawCeStr(
                1928,
                "New clue noted after talking with %s",
                res.speakerName.empty() ? "NPC" : res.speakerName.c_str());
            questTrackerPushCustomToast(toast);
            questGuidanceInvalidateCache();
        } else if (res.upgradedCount >= 2) {
            std::string toast = formatRawCeInt(
                1929,
                "New clues noted in Pip-Boy (%d quests)",
                res.upgradedCount);
            questTrackerPushCustomToast(toast);
            questGuidanceInvalidateCache();
        }
    }

} // namespace

bool questIsObjectOccludedByRoof(const Object* obj)
{
    if (!tileRoofIsVisible() || obj == nullptr || !tileIsValid(obj->tile)) {
        return false;
    }
    const MapElevation elev = obj->elevation;
    if (!elevationIsValid(static_cast<int>(elev))) {
        return false;
    }

    // Primary O(1) check: closed roof tile directly over the NPC's square tile (95% of indoor NPCs).
    if (questIsTileOccludedByRoof(obj->tile, elev)) {
        return true;
    }

    // Secondary check: outdoor NPC tucked visually behind a tall north building roof.
    // Samples upper-torso center (0.35 of sprite height) rather than top head edge to avoid porch false positives.
    Rect worldRect {};
    objectGetRect(const_cast<Object*>(obj), &worldRect);
    if (worldRect.right >= worldRect.left && worldRect.bottom >= worldRect.top) {
        const int sampleX = (worldRect.left + worldRect.right) / 2;
        const int sampleY = worldRect.top
            + static_cast<int>(static_cast<float>(worldRect.bottom - worldRect.top) * 0.35f);
        if (questRoofPixelOccludesWorldPoint(sampleX, sampleY, elev)) {
            return true;
        }
    }
    return false;
}

bool questPeekObjectLvar(Object* obj, int lvarIdx, int* outVal)
{
    if (outVal != nullptr) {
        *outVal = 0;
    }
    if (obj == nullptr || obj->sid == -1 || obj->sid == 0 || lvarIdx < 0) {
        return false;
    }
    const ScriptType scriptType = scriptTypeFromSid(obj->sid);
    if (scriptType <= SCRIPT_TYPE_SYSTEM || scriptType >= SCRIPT_TYPE_COUNT) {
        return false;
    }
    Script* script = nullptr;
    if (scriptGetScript(obj->sid, &script) == -1 || script == nullptr) {
        return false;
    }
    return questPeekLvarFromTable(
        static_cast<int>(scriptType),
        script->localVarsOffset,
        script->localVarsCount,
        gMapLocalVars,
        gMapLocalVarsLength,
        lvarIdx,
        outVal);
}

void questGuidanceInit()
{
    gNpcSnapshots.reserve(256);
    gActiveStageSnapshots.reserve(64);
    gHudAvoidRects.reserve(static_cast<size_t>(HudElementId::Count) + 4);
    gPolyScratch.reserve(16);
    gAssetsAttempted = false;
    gAssetsLoaded = false;
    gHintsAttempted = false;
    gLoadedHintsLangTag.clear();
    gQuestHintsDb.clear();
    gProfileChecked = false;
    gActiveProfile = QuestGuidanceProfile::Unsupported;
    gProgressive.reset();
    gSensePulse.cancel();
    resetRoofFadeSlots();
    gPendingDialogEnd = false;
    gPendingDialogSpeakerSid = -1;
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastRealTickMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gLastEvalInCombat = false;
    gLastPrimaryKey = -1;
    gLastGuidanceMode = -1;
    gLastOverheadMode = -1;
    gLastCompassEnabled = true;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    gCachedCompassLabel.clear();
    gCachedPortalHint.clear();
    gHasCachedMinimapRect = false;
    gCachedMinimapNormRect = MuiRect {};
    gLastOverlayStats = QuestGuidanceOverlayStats {};
}

void questGuidanceReset()
{
    gProfileChecked = false;
    gActiveProfile = QuestGuidanceProfile::Unsupported;
    gProgressive.reset();
    gSensePulse.cancel();
    resetRoofFadeSlots();
    gPendingDialogEnd = false;
    gPendingDialogSpeakerSid = -1;
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastRealTickMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gLastEvalInCombat = false;
    gLastPrimaryKey = -1;
    gLastGuidanceMode = -1;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    gNpcSnapshots.clear();
    gActiveStageSnapshots.clear();
    gCachedCompassLabel.clear();
    gCachedPortalHint.clear();
    gHasCachedMinimapRect = false;
    gCachedMinimapNormRect = MuiRect {};
    gLastOverlayStats = QuestGuidanceOverlayStats {};

    // Clear evaluator outputs without freeing pre-allocated capacities.
    if (gAssetsLoaded) {
        QuestEvalContext emptyCtx {};
        QuestEvalOptions offOpts {};
        offOpts.profile = QuestGuidanceProfile::Unsupported;
        PrimaryQuestSelector noPrimary {};
        gEvaluator.evaluateCached(gMapGraph, gQuestDb, emptyCtx, offOpts, noPrimary, nullptr, 0);
    }
}

void questGuidanceOnGameLoaded()
{
    gProfileChecked = false;
    gProgressive.reset();
    gSensePulse.cancel();
    resetRoofFadeSlots();
    gPendingDialogEnd = false;
    gPendingDialogSpeakerSid = -1;
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastRealTickMs = 0;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    detectGameProfile();
    if (gActiveProfile != QuestGuidanceProfile::Unsupported) {
        ensureAssetsLoaded();
        ensureHintsLoaded();
        const std::string& loadedMeta = questTrackerGetLoadedQuestGuidanceMetaIni();
        if (!loadedMeta.empty()) {
            gProgressive.deserializeMetaSection(loadedMeta);
        }
        if (gAssetsLoaded && currentGuidanceMode() != QuestGuidanceMode::Off) {
            questGuidanceUpdateFrame(true);
        }
    }
}

void questGuidanceOnMapChanged()
{
    gSensePulse.cancel();
    resetRoofFadeSlots();
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    gHasCachedMinimapRect = false;
    if (gGameLoaded) {
        gProgressive.onMapObserved(static_cast<int>(mapGetCurrentMap()));
    }
}

void questGuidanceInvalidateCache()
{
    gCacheDirty = true;
    gLastEvalMs = 0;
}

void questGuidanceTriggerSensePulse(uint32_t durationMs)
{
    if (!gGameLoaded || gDude == nullptr || mapIsLoading() || isInCombat()
        || currentGuidanceMode() == QuestGuidanceMode::Off || !questGuidanceIsEnabled()) {
        return;
    }
    const uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
    gSensePulse.trigger(now, durationMs);
    questGuidanceInvalidateCache();
}

void questGuidanceCancelSensePulse()
{
    gSensePulse.cancel();
}

bool questGuidanceIsSensePulseActive()
{
    if (currentGuidanceMode() == QuestGuidanceMode::Off || !questGuidanceIsEnabled()) {
        return false;
    }
    return gSensePulse.isActive(static_cast<uint32_t>(SDL_GetTicks()));
}

void questGuidanceOnDialogSessionBegin(Object* speaker)
{
    if (!gGameLoaded || gDude == nullptr || speaker == nullptr || mapIsLoading()) {
        return;
    }
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (mode == QuestGuidanceMode::Off) {
        return;
    }
    if (!gProfileChecked) {
        detectGameProfile();
    }
    if (gActiveProfile == QuestGuidanceProfile::Unsupported) {
        return;
    }
    if (!gAssetsAttempted) {
        ensureAssetsLoaded();
    }
    ensureHintsLoaded();
    if (!gAssetsLoaded) {
        return;
    }

    // Flush any pending deferred end from an earlier dialog first.
    if (gPendingDialogEnd) {
        finalizePendingDialogSession(gPendingDialogSpeakerSid);
    }

    // Snapshot pre-dialog active quests before talk_p_proc can mutate GVARs.
    if (!gProgressive.isInDialogSession()) {
        questGuidanceUpdateFrame(true);
    }

    DialogSpeakerInfo info {};
    const ObjectType objType = FrmId(speaker).objectType();
    info.objectId = effectiveObjectId(speaker);
    info.scriptIndex = resolveObjectScriptIndexReadOnly(speaker);
    info.pid = speaker->pid;
    info.alive = (objType != OBJ_TYPE_CRITTER) || !critterIsDead(speaker);
    info.hostile = (objType == OBJ_TYPE_CRITTER)
        && !objectIsPartyMember(speaker)
        && combatTacticsIsEnemy(speaker);
    const char* nm = objectGetName(speaker);
    if (nm != nullptr) {
        info.name = nm;
    }

    collectActiveStageSnapshots(&gActiveStageSnapshots);
    gProgressive.beginDialogSession(info, gActiveStageSnapshots);
}

void questGuidanceOnDialogSessionEnd(int speakerSid, bool /*dialogWindowOpened*/)
{
    if (!gProgressive.isInDialogSession()) {
        return;
    }
    // Nested re-entry: just pop one depth level without evaluating until outermost ends.
    if (gProgressive.dialogSessionDepth() > 1) {
        DialogSpeakerInfo dummy {};
        gProgressive.endDialogSession(
            currentGuidanceMode(),
            gActiveProfile,
            isInCombat(),
            dummy,
            gQuestDb,
            gQuestHintsDb,
            gEvaluator.questStates(),
            gameTimeGetTime(),
            nullptr);
        return;
    }

    // If talk_p_proc queued a pending combat/map/dialog request (e.g., attack(dude_obj)),
    // defer evaluation by one main-loop frame so scriptsHandleRequests() runs first!
    if (scriptsHasPendingRequests()) {
        gPendingDialogEnd = true;
        gPendingDialogSpeakerSid = speakerSid;
        return;
    }

    finalizePendingDialogSession(speakerSid);
}

std::string questGuidanceSerializeMetaIni()
{
    if (!gAssetsLoaded || gActiveProfile == QuestGuidanceProfile::Unsupported || gProgressive.entryCount() == 0) {
        return std::string();
    }
    return gProgressive.serializeMetaSection();
}

bool questGuidanceDeserializeMetaIni(const std::string& iniText)
{
    return gProgressive.deserializeMetaSection(iniText);
}

QuestPipboyCardGuidance questGuidanceGetPipboyCardInfo(
    int locationMsgId,
    int gvar,
    int displayVal,
    int completedVal)
{
    QuestPipboyCardGuidance out {};
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (mode == QuestGuidanceMode::Off || !gGameLoaded || !gAssetsLoaded
        || gActiveProfile == QuestGuidanceProfile::Unsupported) {
        return out;
    }
    ensureHintsLoaded();

    const int qi = gQuestDb.findQuestIndexByTrackerFields(locationMsgId, gvar, displayVal, completedVal);
    if (qi < 0 || static_cast<size_t>(qi) >= gQuestDb.quests().size()) {
        return out;
    }
    const QuestDef& q = gQuestDb.quests()[static_cast<size_t>(qi)];
    if (gActiveProfile == QuestGuidanceProfile::Fo2Vanilla && q.rpuOnly) {
        return out;
    }

    int stageNum = -1;
    const auto& states = gEvaluator.questStates();
    if (static_cast<size_t>(qi) < states.size()) {
        const QuestEvalResult& qr = states[static_cast<size_t>(qi)];
        if (qr.state == QuestLifecycleState::ActiveStage
            && qr.activeStageIndex >= 0
            && static_cast<size_t>(qr.activeStageIndex) < q.stages.size()) {
            stageNum = q.stages[static_cast<size_t>(qr.activeStageIndex)].stageNumber;
        }
    }
    if (stageNum <= 0 && !q.stages.empty()) {
        stageNum = q.stages.front().stageNumber;
    }
    if (stageNum <= 0) {
        return out;
    }

    out.available = true;
    out.questIndex = qi;
    out.stageNumber = stageNum;
    out.hintTier = gProgressive.getHintTier(q.id);

    const std::string* l1 = gQuestHintsDb.getStageL1Hint(q.id, stageNum, gActiveProfile);
    const std::string* l3 = gQuestHintsDb.getStageL3Hint(q.id, stageNum, gActiveProfile);
    out.hasL1Hint = (l1 != nullptr && !l1->empty());
    out.hasL3Hint = (l3 != nullptr && !l3->empty());

    if (out.hintTier >= 1 && out.hasL1Hint) {
        out.l1HintUtf8 = *l1;
    }
    if (out.hintTier >= 3 && out.hasL3Hint) {
        out.l3HintUtf8 = *l3;
    }
    return out;
}

int questGuidanceStepHintTier(int questIndex)
{
    if (!gGameLoaded || !gAssetsLoaded || gActiveProfile == QuestGuidanceProfile::Unsupported
        || currentGuidanceMode() == QuestGuidanceMode::Off) {
        return 0;
    }
    if (questIndex < 0 || static_cast<size_t>(questIndex) >= gQuestDb.quests().size()) {
        return 0;
    }
    const QuestDef& q = gQuestDb.quests()[static_cast<size_t>(questIndex)];
    int stageNum = -1;
    const auto& states = gEvaluator.questStates();
    if (static_cast<size_t>(questIndex) < states.size()) {
        const QuestEvalResult& qr = states[static_cast<size_t>(questIndex)];
        if (qr.state == QuestLifecycleState::ActiveStage
            && qr.activeStageIndex >= 0
            && static_cast<size_t>(qr.activeStageIndex) < q.stages.size()) {
            stageNum = q.stages[static_cast<size_t>(qr.activeStageIndex)].stageNumber;
        }
    }
    if (stageNum <= 0 && !q.stages.empty()) {
        stageNum = q.stages.front().stageNumber;
    }
    if (stageNum <= 0) {
        return 0;
    }

    const int newTier = gProgressive.stepHintTier(
        q.id,
        stageNum,
        static_cast<int>(mapGetCurrentMap()),
        gameTimeGetTime());
    questGuidanceInvalidateCache();
    return newTier;
}

bool questGuidanceResetHintTier(int questIndex)
{
    if (!gAssetsLoaded || questIndex < 0 || static_cast<size_t>(questIndex) >= gQuestDb.quests().size()) {
        return false;
    }
    const bool changed = gProgressive.resetHintTier(gQuestDb.quests()[static_cast<size_t>(questIndex)].id);
    if (changed) {
        questGuidanceInvalidateCache();
    }
    return changed;
}

int questGuidanceEvalCompletionOverride(
    int locationMsgId,
    int gvar,
    int displayVal,
    int completedVal)
{
    if (!gGameLoaded || gGameGlobalVars == nullptr) {
        return 0;
    }
    if (!gProfileChecked) {
        detectGameProfile();
    }
    if (gActiveProfile == QuestGuidanceProfile::Unsupported) {
        return 0;
    }
    if (!gAssetsLoaded) {
        ensureAssetsLoaded();
    }
    if (!gAssetsLoaded) {
        return 0;
    }

    const int qi = gQuestDb.findQuestIndexByTrackerFields(locationMsgId, gvar, displayVal, completedVal);
    if (qi < 0 || static_cast<size_t>(qi) >= gQuestDb.quests().size()) {
        return 0;
    }
    const QuestDef& q = gQuestDb.quests()[static_cast<size_t>(qi)];
    if (gActiveProfile == QuestGuidanceProfile::Fo2Vanilla && q.rpuOnly) {
        return 0;
    }
    QuestEvalCallbacks callbacks {};
    callbacks.userData = nullptr;
    callbacks.getGvar = cbGetGvar;
    callbacks.getMvar = cbGetMvar;
    callbacks.getStat = cbGetStat;
    callbacks.getSkill = cbGetSkill;
    callbacks.getItemCount = cbGetItemCount;
    callbacks.getPartyItemCount = cbGetPartyItemCount;
    callbacks.getPerkRank = cbGetPerkRank;
    callbacks.getLevel = cbGetLevel;
    callbacks.getKarma = cbGetKarma;
    callbacks.getTimeHour = cbGetTimeHour;
    callbacks.isAreaKnown = cbIsAreaKnown;

    QuestEvalContext ctx {};
    ctx.callbacks = &callbacks;
    ctx.currentMap = static_cast<int>(mapGetCurrentMap());
    ctx.currentElev = gElevation;
    ctx.currentTile = (gDude != nullptr) ? gDude->tile : -1;
    ctx.inCombat = isInCombat();

    const auto& pool = gQuestDb.exprPool();
    const bool hasCompletedCond = !q.completedCond.isEmpty();
    const bool completedMatched = hasCompletedCond && evalExprFromPool(pool, q.completedCond, ctx, false);
    const bool hasFailedCond = !q.failedCond.isEmpty();
    // A failed quest is terminally closed (override 2: neither Active nor Completed),
    // regardless of whether completed_cond is empty or gvar value vs completedVal.
    const bool failedMatched = (!completedMatched && hasFailedCond)
        ? evalExprFromPool(pool, q.failedCond, ctx, false)
        : false;
    return questGuidanceDecideCompletionOverride(hasCompletedCond, completedMatched, hasFailedCond, failedMatched);
}

void questGuidanceUpdateFrame(bool forceImmediate)
{
    if (!gGameLoaded || gDude == nullptr || mapIsLoading()) {
        return;
    }

    const int modeInt = std::clamp(settings.handheld.quest_guidance_mode, 0, 3);
    const QuestGuidanceMode mode = questGuidanceModeFromInt(modeInt);
    if (mode == QuestGuidanceMode::Off) {
        if (gLastGuidanceMode != modeInt) {
            gSensePulse.cancel();
            gLastGuidanceMode = modeInt;
            gLastOverlayStats = QuestGuidanceOverlayStats {};
        }
        return;
    }

    if (!gProfileChecked) {
        detectGameProfile();
    }
    if (gActiveProfile == QuestGuidanceProfile::Unsupported) {
        return;
    }
    if (!gAssetsAttempted) {
        ensureAssetsLoaded();
    }
    ensureHintsLoaded();
    if (!gAssetsLoaded) {
        return;
    }

    const uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
    if (gLastRealTickMs != 0u && !muiHasModal() && !windowIsModalShown()) {
        uint32_t deltaMs = static_cast<uint32_t>(now - gLastRealTickMs);
        gProgressive.advanceRealTimeMs(deltaMs);
    }
    gLastRealTickMs = now;

    // Complete any deferred dialog session end now that scriptsHandleRequests() has run.
    if (gPendingDialogEnd && !scriptsHasPendingRequests()) {
        finalizePendingDialogSession(gPendingDialogSpeakerSid);
        return;
    }

    const int curMap = static_cast<int>(mapGetCurrentMap());
    const int curElev = static_cast<int>(gElevation);
    const bool inCombat = isInCombat();
    if (inCombat) {
        gSensePulse.cancel();
    }
    const int overheadMode = std::clamp(settings.handheld.quest_overhead_markers, 0, 2);
    const bool compassEnabled = settings.handheld.quest_compass_tracker;

    QuestItemView primaryItem {};
    const bool hasPrimary = questTrackerGetPrimaryPinnedQuest(&primaryItem);
    const int primaryKey = hasPrimary ? primaryItem.questKey : -1;

    const bool stateChanged = forceImmediate
        || gCacheDirty
        || curMap != gLastEvalMap
        || curElev != gLastEvalElev
        || inCombat != gLastEvalInCombat
        || primaryKey != gLastPrimaryKey
        || modeInt != gLastGuidanceMode
        || overheadMode != gLastOverheadMode
        || compassEnabled != gLastCompassEnabled;

    if (!stateChanged && static_cast<uint32_t>(now - gLastEvalMs) < kEvalThrottleMs) {
        if (settings.handheld.hud_minimap && !gHasCachedMinimapRect) {
            gHasCachedMinimapRect = muiGetWidgetRect("minimap.open_automap", &gCachedMinimapNormRect);
        }
        return;
    }

    gCacheDirty = false;
    gLastEvalMs = now;
    gLastEvalMap = curMap;
    gLastEvalElev = curElev;
    gLastEvalInCombat = inCombat;
    gLastPrimaryKey = primaryKey;
    gLastGuidanceMode = modeInt;
    gLastOverheadMode = overheadMode;
    gLastCompassEnabled = compassEnabled;

    // Collect live map entities on current elevation using stack-local temporary pointer
    // bindings (NEVER stored across frames!).
    gNpcSnapshots.clear();
    FrameObjectBindings frameBindings {};

    if (!inCombat && mapIsValid(curMap)) {
        for (Object* obj = objectFindFirstAtElevation(gElevation); obj != nullptr; obj = objectFindNextAtElevation()) {
            if (obj == gDude || (obj->flags & OBJECT_HIDDEN) != 0 || !tileIsValid(obj->tile)) {
                continue;
            }
            const ObjectType type = FrmId(obj).objectType();
            const int scriptIdx = resolveObjectScriptIndexReadOnly(obj);
            if (type == OBJ_TYPE_CRITTER) {
                if (scriptIdx < 0) {
                    continue;
                }
                MapNpcSnapshot snap;
                snap.objectId = effectiveObjectId(obj);
                snap.scriptIndex = scriptIdx;
                snap.pid = obj->pid;
                snap.tile = obj->tile;
                snap.elevation = static_cast<int>(obj->elevation);
                snap.alive = !critterIsDead(obj);
                snap.hostile = !objectIsPartyMember(obj) && combatTacticsIsEnemy(obj);
                gNpcSnapshots.push_back(snap);
                if (frameBindings.count < kMaxFrameBindings) {
                    frameBindings.ids[frameBindings.count] = snap.objectId;
                    frameBindings.objs[frameBindings.count] = obj;
                    ++frameBindings.count;
                }
            } else if ((type == OBJ_TYPE_SCENERY || type == OBJ_TYPE_ITEM) && scriptIdx >= 0) {
                MapNpcSnapshot snap;
                snap.objectId = effectiveObjectId(obj);
                snap.scriptIndex = scriptIdx;
                snap.pid = obj->pid;
                snap.tile = obj->tile;
                snap.elevation = static_cast<int>(obj->elevation);
                snap.alive = true;
                snap.hostile = false;
                gNpcSnapshots.push_back(snap);
                if (frameBindings.count < kMaxFrameBindings) {
                    frameBindings.ids[frameBindings.count] = snap.objectId;
                    frameBindings.objs[frameBindings.count] = obj;
                    ++frameBindings.count;
                }
            }
        }
    }

    QuestEvalCallbacks callbacks {};
    callbacks.userData = &frameBindings;
    callbacks.getGvar = cbGetGvar;
    callbacks.getMvar = cbGetMvar;
    callbacks.getLvar = cbGetLvar;
    callbacks.getStat = cbGetStat;
    callbacks.getSkill = cbGetSkill;
    callbacks.getItemCount = cbGetItemCount;
    callbacks.getPartyItemCount = cbGetPartyItemCount;
    callbacks.getPerkRank = cbGetPerkRank;
    callbacks.getLevel = cbGetLevel;
    callbacks.getKarma = cbGetKarma;
    callbacks.getTimeHour = cbGetTimeHour;
    callbacks.isAreaKnown = cbIsAreaKnown;

    QuestEvalContext ctx {};
    ctx.callbacks = &callbacks;
    ctx.currentMap = curMap;
    ctx.currentElev = curElev;
    ctx.currentTile = gDude->tile;
    ctx.inCombat = inCombat;

    QuestEvalOptions opts {};
    opts.profile = gActiveProfile;
    if (mode == QuestGuidanceMode::ClassicGuided) {
        opts.overheadMarkersMode = overheadMode;
        opts.compassTrackerEnabled = compassEnabled;
    } else {
        // Modes 0 & 1 compute full ground-truth states/routes, then filter per-surface by mode + tier + sense pulse.
        opts.overheadMarkersMode = 2;
        opts.compassTrackerEnabled = true;
    }

    PrimaryQuestSelector primarySel {};
    if (hasPrimary) {
        primarySel.active = true;
        primarySel.locationMsgId = primaryItem.locationMsgId;
        primarySel.gvar = primaryItem.gvar;
        primarySel.displayVal = primaryItem.displayThreshold;
        primarySel.completedVal = primaryItem.completedThreshold;
    }

    gEvaluator.evaluateCached(
        gMapGraph,
        gQuestDb,
        ctx,
        opts,
        primarySel,
        gNpcSnapshots.data(),
        gNpcSnapshots.size());

    // Sync active quest stages & auto-reset hintTier to 0 on stage advance.
    collectActiveStageSnapshots(&gActiveStageSnapshots);
    gProgressive.syncActiveStages(gActiveStageSnapshots, curMap, gameTimeGetTime());

    // Update non-render diagnostics and radius entry notification.
    const PrimaryGuidanceState& ps = gEvaluator.primaryState();
    gLastOverlayStats.activeMapMarkersCount = static_cast<int>(gEvaluator.npcMarkers().size());
    gLastOverlayStats.radiusZoneActive = ps.valid && ps.route.status == RouteStatus::RadiusZone;
    gLastOverlayStats.inRadiusZone = gLastOverlayStats.radiusZoneActive && ps.route.inRadiusZone;
    gLastOverlayStats.remainingTargets = ps.valid ? ps.remainingTargets : 0;
    gLastOverlayStats.primaryRouteStatus = ps.valid ? ps.route.status : RouteStatus::None;
    gLastOverlayStats.primaryFirstEdgeKind = (ps.valid && ps.route.hasFirstEdge) ? ps.route.firstEdge.kind : PortalEdgeKind::ExitGrid;
    gLastOverlayStats.primaryFirstEdgeNextMap = (ps.valid && ps.route.hasFirstEdge) ? ps.route.firstEdge.nextMap : -1;
    gLastOverlayStats.primaryFirstEdgeNextElev = (ps.valid && ps.route.hasFirstEdge) ? ps.route.firstEdge.nextElev : 0;
    gLastOverlayStats.primaryFirstEdgeElevatorId = (ps.valid && ps.route.hasFirstEdge) ? ps.route.firstEdge.elevatorId : -1;
    gLastOverlayStats.primaryFirstEdgeElevatorLevel = (ps.valid && ps.route.hasFirstEdge) ? ps.route.firstEdge.elevatorLevel : -1;
    gLastOverlayStats.primaryPortalBlocked = ps.valid && ps.route.portalBlocked;

    const bool allowRadiusToast = (mode == QuestGuidanceMode::ClassicGuided)
        || (mode == QuestGuidanceMode::ModernCrpg)
        || (mode == QuestGuidanceMode::ProgressiveExplorer && getPrimaryQuestHintTier() >= 2);
    if (gLastOverlayStats.radiusZoneActive && allowRadiusToast) {
        if (ps.questIndex != gNotifiedRadiusQuestIdx || ps.stageIndex != gNotifiedRadiusStageIdx) {
            gWasInRadiusZone = false;
        }
        if (ps.route.inRadiusZone && !gWasInRadiusZone) {
            gWasInRadiusZone = true;
            gNotifiedRadiusQuestIdx = ps.questIndex;
            gNotifiedRadiusStageIdx = ps.stageIndex;
            muiNotify(muiText(1911, "Entered Quest Search Area"), MuiNoticeKind::Log);
        } else if (!ps.route.inRadiusZone) {
            gWasInRadiusZone = false;
        }
    } else {
        gWasInRadiusZone = false;
    }

    rebuildCachedCompassLabels();
    if (settings.handheld.hud_minimap) {
        gHasCachedMinimapRect = muiGetWidgetRect("minimap.open_automap", &gCachedMinimapNormRect);
    } else {
        gHasCachedMinimapRect = false;
    }
}

QuestGuidanceProfile questGuidanceGetActiveProfile()
{
    return gActiveProfile;
}

bool questGuidanceIsEnabled()
{
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (mode == QuestGuidanceMode::Off) {
        return false;
    }
    if (gActiveProfile == QuestGuidanceProfile::Unsupported || !gAssetsLoaded || !gEvaluator.isEnabled()) {
        return false;
    }
    if (mode == QuestGuidanceMode::ClassicGuided) {
        return settings.handheld.quest_overhead_markers > 0 || settings.handheld.quest_compass_tracker;
    }
    return true;
}

int questGuidanceGetRecommendedElevatorLevel(int elevatorId)
{
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (!questGuidanceIsEnabled() || isInCombat()) {
        return -1;
    }
    if (mode == QuestGuidanceMode::ClassicGuided && !settings.handheld.quest_compass_tracker) {
        return -1;
    }
    if (!questShouldShowElevatorHighlight(mode, getPrimaryQuestHintTier())) {
        return -1;
    }
    return gEvaluator.recommendedElevatorLevel(elevatorId);
}

WorldmapGuidanceTarget questGuidanceGetPrimaryWorldmapTarget()
{
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (!questGuidanceIsEnabled()) {
        return WorldmapGuidanceTarget {};
    }
    if (mode == QuestGuidanceMode::ClassicGuided && !settings.handheld.quest_compass_tracker) {
        return WorldmapGuidanceTarget {};
    }
    if (!questShouldShowWorldmapTarget(mode, getPrimaryQuestHintTier())) {
        return WorldmapGuidanceTarget {};
    }
    return gEvaluator.worldmapTarget();
}

void questGuidanceDrawWorldOverlay(MuiContext& ui)
{
    gLastOverlayStats.overheadMarkersDrawn = 0;
    gLastOverlayStats.floatingTextAvoidedCount = 0;
    gLastOverlayStats.roofOccludedCount = 0;
    gLastOverlayStats.compassDrawn = false;
    gLastOverlayStats.lastCompassRect = QuestScreenRect {};
    gLastOverlayStats.sensePulseActive = false;
    gLastOverlayStats.sensePulseAlpha = 0.0f;

    if (!gGameLoaded || gDude == nullptr || mapIsLoading() || isInCombat()
        || muiHasModal() || windowIsModalShown()) {
        if (isInCombat() || muiHasModal() || windowIsModalShown()) {
            gSensePulse.cancel();
        }
        return;
    }

    const QuestGuidanceMode mode = currentGuidanceMode();
    if (mode == QuestGuidanceMode::Off || !questGuidanceIsEnabled()) {
        return;
    }
    if (static_cast<int>(mapGetCurrentMap()) != gLastEvalMap || static_cast<int>(gElevation) != gLastEvalElev) {
        return;
    }

    const int screenW = screenGetWidth();
    if (screenW <= 0) {
        return;
    }
    const float scale = ui.screenRect().w / static_cast<float>(screenW);
    const bool reduceMotion = muiReduceMotion();
    const MuiRect screenRect = ui.screenRect();

    const float pulseAlpha = gSensePulse.alpha(ui.now, reduceMotion);
    const bool pulseActive = (pulseAlpha > 0.001f);
    gLastOverlayStats.sensePulseActive = pulseActive;
    gLastOverlayStats.sensePulseAlpha = pulseAlpha;

    ++gOverlayFrameCounter;

    const auto& markers = gEvaluator.npcMarkers();
    const PrimaryGuidanceState& ps = gEvaluator.primaryState();

    // 1. Safe live-object scan: NEVER dereferences cached raw Object* across frames!
    // Evaluates physical roof occlusion LIVE every frame (O(1) lookup, zero 200ms lag).
    bool livePrimaryBoundFound = false;
    int livePrimaryBoundTile = -1;
    bool livePrimaryBoundRoofOccluded = false;
    bool primaryTargetAlreadyBadged = false;

    if (!markers.empty() || (ps.valid && ps.boundTargetObjectId != -1)) {
        for (Object* obj = objectFindFirstAtElevation(gElevation); obj != nullptr; obj = objectFindNextAtElevation()) {
            if (obj == gDude || (obj->flags & OBJECT_HIDDEN) != 0 || !tileIsValid(obj->tile)) {
                continue;
            }
            const ObjectType objType = FrmId(obj).objectType();
            if (objType == OBJ_TYPE_CRITTER && critterIsDead(obj)) {
                continue;
            }

            const int oid = effectiveObjectId(obj);
            const bool isPrimaryBoundObj = (ps.valid && ps.boundTargetObjectId != -1 && oid == ps.boundTargetObjectId);
            if (isPrimaryBoundObj) {
                livePrimaryBoundFound = true;
                livePrimaryBoundTile = obj->tile;
            }

            const NpcOverheadMarker* matched = nullptr;
            for (const NpcOverheadMarker& m : markers) {
                if (m.objectId == oid) {
                    matched = &m;
                    break;
                }
            }
            if (matched == nullptr) {
                if (isPrimaryBoundObj) {
                    livePrimaryBoundRoofOccluded = questIsObjectOccludedByRoof(obj);
                }
                continue;
            }
            if (matched->scriptIndex >= 0 && resolveObjectScriptIndexReadOnly(obj) != matched->scriptIndex) {
                continue;
            }

            MuiRect objRect {};
            if (!muiObjectRect(obj, &objRect)) {
                continue;
            }
            if (objRect.right() < screenRect.x - ui.dp(24.0f)
                || objRect.x > screenRect.right() + ui.dp(24.0f)
                || objRect.bottom() < screenRect.y - ui.dp(24.0f)
                || objRect.y > screenRect.bottom() + ui.dp(24.0f)) {
                continue;
            }

            // IRON RULE (ALL MODES): strictly enforce physical roof occlusion!
            RoofFadeSlot* fadeSlot = acquireRoofFadeSlot(oid);
            const bool roofOccluded = questIsObjectOccludedByRoof(obj);
            if (isPrimaryBoundObj) {
                livePrimaryBoundRoofOccluded = roofOccluded;
            }
            if (roofOccluded) {
                if (fadeSlot != nullptr) {
                    fadeSlot->wasOccluded = true;
                    fadeSlot->revealStartMs = 0u;
                }
                gLastOverlayStats.roofOccludedCount++;
                continue;
            }

            float roofFadeAlpha = 1.0f;
            if (fadeSlot != nullptr) {
                if (fadeSlot->wasOccluded) {
                    fadeSlot->wasOccluded = false;
                    fadeSlot->revealStartMs = ui.now;
                }
                if (!reduceMotion && fadeSlot->revealStartMs != 0u) {
                    const uint32_t revealElapsed = static_cast<uint32_t>(ui.now - fadeSlot->revealStartMs);
                    if (revealElapsed < kRoofRevealFadeMs) {
                        roofFadeAlpha = static_cast<float>(revealElapsed) / static_cast<float>(kRoofRevealFadeMs);
                    } else {
                        fadeSlot->revealStartMs = 0u;
                    }
                }
            }

            const int markerTier = getQuestHintTierByIndex(matched->questIndex);
            const bool isPrimaryQuest = (ps.valid && matched->questIndex == ps.questIndex);
            float modeAlphaMult = 1.0f;
            if (!questShouldShowWorldNpcMarker(mode, matched->kind, markerTier, isPrimaryQuest, pulseActive, &modeAlphaMult)) {
                continue;
            }

            if (isPrimaryBoundObj) {
                primaryTargetAlreadyBadged = true;
            }

            float alphaScale = modeAlphaMult * roofFadeAlpha;
            if (mode == QuestGuidanceMode::ProgressiveExplorer) {
                alphaScale *= pulseAlpha;
            } else if (mode == QuestGuidanceMode::ModernCrpg
                && matched->kind == OverheadMarkerKind::TrackedTargetDiamond) {
                alphaScale *= pulseAlpha;
            }

            float liftPx = 0.0f;
            if (hasNearbyAboveTileFloatingText(obj->tile)) {
                alphaScale *= 0.35f;
                liftPx = ui.dp(22.0f);
                gLastOverlayStats.floatingTextAvoidedCount++;
            }

            if (alphaScale <= 0.01f) {
                continue;
            }

            const float cx = objRect.centerX();
            const float cy = objRect.y - ui.dp(12.0f) - liftPx;
            drawOverheadBadge(ui, cx, cy, matched->kind, alphaScale, reduceMotion);
            gLastOverlayStats.overheadMarkersDrawn++;
        }
    }

    // 2. Primary waypoint world marker / radius zone / off-screen edge compass.
    if (!ps.valid) {
        return;
    }
    if (mode == QuestGuidanceMode::ClassicGuided && !settings.handheld.quest_compass_tracker) {
        return;
    }

    const int primaryTier = getPrimaryQuestHintTier();
    const RouteResult& route = ps.route;
    bool softDirOnly = false;
    const bool showWaypoint = questShouldShowWorldPrimaryWaypoint(mode, route.status, primaryTier, pulseActive, &softDirOnly);
    const bool showCompass = questShouldShowEdgeCompass(mode, primaryTier, pulseActive);
    if (!showWaypoint && !showCompass) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();

    int waypointTile = -1;
    bool drawWorldDiamondAtTile = false;
    if (route.status == RouteStatus::DirectTarget || route.status == RouteStatus::MultiTarget) {
        if (ps.boundTargetObjectId != -1) {
            if (livePrimaryBoundFound) {
                waypointTile = livePrimaryBoundTile;
                drawWorldDiamondAtTile = showWaypoint && !primaryTargetAlreadyBadged && !livePrimaryBoundRoofOccluded;
            } else {
                // Bound entity disappeared / was destroyed; avoid drawing an orphan marker.
                return;
            }
        } else {
            waypointTile = route.targetTile;
            drawWorldDiamondAtTile = showWaypoint && tileIsValid(waypointTile) && !questIsTileOccludedByRoof(waypointTile, gElevation);
        }
    } else if (route.status == RouteStatus::RadiusZone) {
        waypointTile = route.targetTile;
        // World-space radius circle is Classic Guided only; Modes 0/1 display L2 circles cleanly on Automap/Minimap.
        if (mode == QuestGuidanceMode::ClassicGuided) {
            float rcx = 0.0f;
            float rcy = 0.0f;
            if (tileToOutputXY(waypointTile, scale, &rcx, &rcy)) {
                const float radiusPx = std::max(ui.dp(28.0f), static_cast<float>(std::max(1, route.targetRadius)) * 28.0f * worldViewGetZoom() * scale);
                muiFillCircle(rcx, rcy, radiusPx, pal.warningAccent.withAlpha(20));
                drawDashedCircle(rcx, rcy, radiusPx, ui.dp(1.5f), pal.warningAccent.withAlpha(165));
            }
        }
    } else if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
        waypointTile = route.firstEdge.tile;
        drawWorldDiamondAtTile = showWaypoint && tileIsValid(waypointTile) && !questIsTileOccludedByRoof(waypointTile, gElevation);
    }

    if (!tileIsValid(waypointTile)) {
        return;
    }

    float targetSx = 0.0f;
    float targetSy = 0.0f;
    if (!tileToOutputXY(waypointTile, scale, &targetSx, &targetSy)) {
        return;
    }

    const MuiRect safe = ui.safeRect();
    const MuiRect visibleInner = safe.inset(ui.dp(20.0f));
    const bool onScreen = visibleInner.contains(targetSx, targetSy);

    if (onScreen && drawWorldDiamondAtTile) {
        const float wpAlpha = (mode == QuestGuidanceMode::ClassicGuided)
            ? 1.0f
            : (softDirOnly ? pulseAlpha * 0.82f : pulseAlpha);
        if (wpAlpha > 0.01f) {
            const float badgeY = targetSy - ui.dp(26.0f);
            drawOverheadBadge(ui, targetSx, badgeY, OverheadMarkerKind::TrackedTargetDiamond, wpAlpha, reduceMotion);
            gLastOverlayStats.overheadMarkersDrawn++;
        }
    }

    // 3. Off-screen edge compass (clamped inside safeRect and strictly avoiding ALL HUD rects).
    if (showCompass && !onScreen && !(route.status == RouteStatus::RadiusZone && route.inRadiusZone)) {
        const float compassAlpha = (mode == QuestGuidanceMode::ClassicGuided)
            ? 1.0f
            : ((mode == QuestGuidanceMode::ProgressiveExplorer && primaryTier == 2) ? pulseAlpha * 0.88f : pulseAlpha);
        if (compassAlpha <= 0.01f) {
            return;
        }

        const bool compact = (safe.w / std::max(ui.pixelsPerDp, 0.1f)) < 500.0f;
        const MuiRect bounds = safe.inset(ui.dp(compact ? 4.0f : 8.0f));
        const float fontSize = ui.dp(compact ? 10.5f : 11.5f);
        const float arrowSize = ui.dp(16.0f);
        const float padX = ui.dp(compact ? 6.0f : 8.0f);
        const float pillH = ui.dp(compact ? 24.0f : 28.0f);
        const float maxPillW = std::min(ui.dp(compact ? 148.0f : 196.0f), bounds.w * 0.44f);
        const float textW = gCachedCompassLabel.empty() ? 0.0f : muiTextWidth(gCachedCompassLabel, fontSize);
        const float pillW = std::clamp(padX * 2.0f + arrowSize + ui.dp(6.0f) + textW, ui.dp(68.0f), std::max(ui.dp(68.0f), maxPillW));

        const float dx = targetSx - bounds.centerX();
        const float dy = targetSy - bounds.centerY();
        const float angle = std::atan2(dy, dx);

        const float halfW = std::max(1.0f, (bounds.w - pillW) * 0.5f);
        const float halfH = std::max(1.0f, (bounds.h - pillH) * 0.5f);
        float tRay = 1.0f;
        if (std::fabs(dx) > 1e-3f || std::fabs(dy) > 1e-3f) {
            const float tx = (std::fabs(dx) > 1e-3f) ? (halfW / std::fabs(dx)) : 1e9f;
            const float ty = (std::fabs(dy) > 1e-3f) ? (halfH / std::fabs(dy)) : 1e9f;
            tRay = std::min(tx, ty);
        }
        const float idealCx = bounds.centerX() + dx * tRay;
        const float idealCy = bounds.centerY() + dy * tRay;

        collectVisibleHudRects(ui);
        MuiRect compassRect {};
        bool placed = placeCompassAvoidingHud(bounds, idealCx, idealCy, pillW, pillH, ui.dp(4.0f), &compassRect);
        if (!placed && pillW > ui.dp(72.0f)) {
            placed = placeCompassAvoidingHud(bounds, idealCx, idealCy, ui.dp(72.0f), pillH, ui.dp(2.0f), &compassRect);
        }
        if (placed) {
            const MuiColor accentCol = scaleAlpha(route.portalBlocked ? pal.dangerBorder : pal.warningAccent, compassAlpha);
            const MuiColor arrowCol = scaleAlpha(route.portalBlocked ? pal.dangerFg : pal.focusBracket, compassAlpha);
            const MuiColor bgCol = scaleAlpha(pal.crtBg.withAlpha(220), compassAlpha);
            const MuiColor txtCol = scaleAlpha(route.portalBlocked ? pal.dangerFg : pal.textPrimary, compassAlpha);

            muiFillRoundRect(compassRect, compassRect.h * 0.5f, bgCol);
            muiStrokeRoundRect(compassRect, compassRect.h * 0.5f, ui.dp(1.3f), accentCol);

            const float arrowCx = compassRect.x + padX + arrowSize * 0.5f;
            const float arrowCy = compassRect.centerY();
            drawRotatedCompassArrow(arrowCx, arrowCy, arrowSize, angle, arrowCol, scaleAlpha(pal.crtShadow, compassAlpha));

            if (!gCachedCompassLabel.empty()) {
                MuiRect labelRect = {
                    arrowCx + arrowSize * 0.5f + ui.dp(5.0f),
                    compassRect.y,
                    std::max(ui.dp(12.0f), compassRect.right() - (arrowCx + arrowSize * 0.5f + ui.dp(5.0f)) - padX),
                    compassRect.h,
                };
                float fitSz = muiFitTextSize(gCachedCompassLabel, labelRect.w, fontSize, ui.dp(8.5f));
                muiPushClip(labelRect);
                muiDrawTextAligned(gCachedCompassLabel, labelRect, fitSz, txtCol, MuiAlign::Start, MuiAlign::Center);
                muiPopClip();
            }

            gLastOverlayStats.compassDrawn = true;
            gLastOverlayStats.lastCompassRect = { compassRect.x, compassRect.y, compassRect.w, compassRect.h };
        }
    }
}

void questGuidanceAppendMapMarkers(int elevation, std::vector<RichMapMarker>* outMarkers)
{
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (outMarkers == nullptr || mode == QuestGuidanceMode::Off || !gGameLoaded || isInCombat() || !questGuidanceIsEnabled()) {
        return;
    }
    if (elevation != static_cast<int>(gElevation)
        || static_cast<int>(mapGetCurrentMap()) != gLastEvalMap
        || elevation != gLastEvalElev) {
        return;
    }

    const MuiTheme& theme = muiTheme();
    const MuiThemePalette& pal = muiSkinPalette();
    const int curMap = static_cast<int>(mapGetCurrentMap());

    if (mode == QuestGuidanceMode::ClassicGuided) {
        for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
            if (m.elevation != elevation || !tileIsValid(m.tile)) {
                continue;
            }
            const float mx = static_cast<float>(HEX_GRID_WIDTH - 1 - (m.tile % HEX_GRID_WIDTH));
            const float my = static_cast<float>(m.tile / HEX_GRID_WIDTH);

            RichMapMarker rm {};
            rm.x = mx;
            rm.y = my;
            switch (m.kind) {
            case OverheadMarkerKind::AvailableAmberExclaim:
                rm.color = pal.warningAccent;
                rm.radiusDp = 3.2f;
                rm.category = RichMarkerCategory::QuestAvailable;
                break;
            case OverheadMarkerKind::TurnInGoldQuestion:
            case OverheadMarkerKind::TrackedTurnInGold:
                rm.color = pal.focusBracket;
                rm.radiusDp = 3.6f;
                rm.category = RichMarkerCategory::QuestTurnIn;
                break;
            case OverheadMarkerKind::TrackedTargetDiamond:
                rm.color = pal.warningAccent;
                rm.radiusDp = 3.4f;
                rm.category = RichMarkerCategory::QuestTarget;
                break;
            case OverheadMarkerKind::InProgressSilverQuestion:
                rm.color = theme.textDim;
                rm.radiusDp = 2.6f;
                rm.category = RichMarkerCategory::QuestTurnIn;
                break;
            case OverheadMarkerKind::None:
                continue;
            }
            outMarkers->push_back(rm);
        }

        const PrimaryGuidanceState& ps = gEvaluator.primaryState();
        if (settings.handheld.quest_compass_tracker && ps.valid) {
            const RouteResult& route = ps.route;
            if (route.status == RouteStatus::RadiusZone && tileIsValid(route.targetTile)) {
                const float cx = static_cast<float>(HEX_GRID_WIDTH - 1 - (route.targetTile % HEX_GRID_WIDTH));
                const float cy = static_cast<float>(route.targetTile / HEX_GRID_WIDTH);
                const float r = static_cast<float>(std::max(3, route.targetRadius));
                constexpr int kRingPts = 12;
                for (int i = 0; i < kRingPts; ++i) {
                    float a = static_cast<float>(i) * (2.0f * kPi / static_cast<float>(kRingPts));
                    float rx = std::clamp(cx + std::cos(a) * r, 0.0f, static_cast<float>(HEX_GRID_WIDTH - 1));
                    float ry = std::clamp(cy + std::sin(a) * r, 0.0f, static_cast<float>(HEX_GRID_HEIGHT - 1));
                    outMarkers->push_back({ rx, ry, pal.warningAccent.withAlpha(185), 1.9f, RichMarkerCategory::QuestTarget });
                }
            } else {
                int tile = -1;
                if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
                    tile = route.firstEdge.tile;
                } else if (route.status == RouteStatus::DirectTarget || route.status == RouteStatus::MultiTarget) {
                    tile = route.targetTile;
                }
                if (tileIsValid(tile)) {
                    const float mx = static_cast<float>(HEX_GRID_WIDTH - 1 - (tile % HEX_GRID_WIDTH));
                    const float my = static_cast<float>(tile / HEX_GRID_WIDTH);
                    outMarkers->push_back({
                        mx,
                        my,
                        route.portalBlocked ? pal.dangerFg : pal.focusBracket,
                        3.6f,
                        RichMarkerCategory::QuestTarget,
                    });
                }
            }
        }
        return;
    }

    // Modes 0 (Progressive Explorer) & 1 (Modern CRPG):
    // L2 / Modern CRPG active quests show soft dashed search area rings; L3 shows exact markers.
    for (const QuestEvalResult& qr : gEvaluator.questStates()) {
        if (qr.state != QuestLifecycleState::ActiveStage || qr.activeStageIndex < 0
            || qr.filteredByProfile || qr.townSuppressed) {
            continue;
        }
        const int tier = getQuestHintTierByIndex(qr.questIndex);
        const QuestMapDisplayLevel lvl = questMapDisplayLevel(mode, tier);
        if (lvl == QuestMapDisplayLevel::None) {
            continue;
        }

        int anchorTile = -1;
        int radius = 12;
        bool isPortal = false;
        if (!resolveActiveQuestMapAnchor(qr.questIndex, qr, curMap, elevation, lvl == QuestMapDisplayLevel::AreaCircle, &anchorTile, &radius, &isPortal)) {
            continue;
        }

        const float cx = static_cast<float>(HEX_GRID_WIDTH - 1 - (anchorTile % HEX_GRID_WIDTH));
        const float cy = static_cast<float>(anchorTile / HEX_GRID_WIDTH);
        if (lvl == QuestMapDisplayLevel::AreaCircle) {
            constexpr int kRingPts = 14;
            const float r = static_cast<float>(radius);
            for (int i = 0; i < kRingPts; ++i) {
                float a = static_cast<float>(i) * (2.0f * kPi / static_cast<float>(kRingPts));
                float rx = std::clamp(cx + std::cos(a) * r, 0.0f, static_cast<float>(HEX_GRID_WIDTH - 1));
                float ry = std::clamp(cy + std::sin(a) * r, 0.0f, static_cast<float>(HEX_GRID_HEIGHT - 1));
                outMarkers->push_back({ rx, ry, pal.warningAccent.withAlpha(175), 1.85f, RichMarkerCategory::QuestTarget });
            }
        } else {
            outMarkers->push_back({
                cx,
                cy,
                qr.readyToTurnIn ? pal.focusBracket : pal.warningAccent,
                3.6f,
                qr.readyToTurnIn ? RichMarkerCategory::QuestTurnIn : RichMarkerCategory::QuestTarget,
            });
        }
    }

    // Modern CRPG also shows turn-in markers for active ready-to-turn-in NPCs on current elevation.
    if (mode == QuestGuidanceMode::ModernCrpg) {
        for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
            if (m.elevation != elevation || !tileIsValid(m.tile)) {
                continue;
            }
            if (m.kind == OverheadMarkerKind::TurnInGoldQuestion || m.kind == OverheadMarkerKind::TrackedTurnInGold) {
                const float mx = static_cast<float>(HEX_GRID_WIDTH - 1 - (m.tile % HEX_GRID_WIDTH));
                const float my = static_cast<float>(m.tile / HEX_GRID_WIDTH);
                outMarkers->push_back({ mx, my, pal.focusBracket, 3.4f, RichMarkerCategory::QuestTurnIn });
            }
        }
    }
}

void questGuidanceDrawMapOverlay(
    MuiContext& ui,
    float centerX,
    float centerY,
    float cxTile,
    float cyTile,
    float pxPerTile,
    float clipRadiusOrW,
    float clipH,
    bool isMinimap)
{
    const QuestGuidanceMode mode = currentGuidanceMode();
    if (mode == QuestGuidanceMode::Off || !gGameLoaded || isInCombat() || !questGuidanceIsEnabled() || pxPerTile <= 0.0f) {
        return;
    }
    const int curMap = static_cast<int>(mapGetCurrentMap());
    const int curElev = static_cast<int>(gElevation);
    if (curMap != gLastEvalMap || curElev != gLastEvalElev) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    const bool circularRetro = isMinimap && muiSkinIsRetroTheme();
    const float halfW = clipRadiusOrW * 0.5f - ui.dp(5.0f);
    const float halfH = (clipH > 0.0f ? clipH * 0.5f : clipRadiusOrW * 0.5f) - ui.dp(5.0f);
    const float circularRad = std::max(1.0f, std::min(halfW, halfH));
    const float circularRadSq = circularRad * circularRad;

    auto tileToMapScreen = [&](int tile, float* outSx, float* outSy) -> bool {
        if (!tileIsValid(tile)) {
            return false;
        }
        const float mx = static_cast<float>(HEX_GRID_WIDTH - 1 - (tile % HEX_GRID_WIDTH));
        const float my = static_cast<float>(tile / HEX_GRID_WIDTH);
        *outSx = centerX + (mx - cxTile) * pxPerTile;
        *outSy = centerY + (my - cyTile) * pxPerTile;
        return true;
    };

    auto isInsideMapBounds = [&](float sx, float sy) -> bool {
        float dx = sx - centerX;
        float dy = sy - centerY;
        if (circularRetro) {
            return dx * dx + dy * dy <= circularRadSq;
        }
        return std::fabs(dx) <= halfW && std::fabs(dy) <= halfH;
    };

    auto clampToMapBounds = [&](float& sx, float& sy) {
        float dx = sx - centerX;
        float dy = sy - centerY;
        if (circularRetro) {
            float d2 = dx * dx + dy * dy;
            if (d2 > circularRadSq && d2 > 1e-4f) {
                float t = circularRad / std::sqrt(d2);
                sx = centerX + dx * t;
                sy = centerY + dy * t;
            }
            return;
        }
        if (halfW > 1.0f && halfH > 1.0f && (std::fabs(dx) > halfW || std::fabs(dy) > halfH)) {
            float tx = (std::fabs(dx) > 1e-3f) ? (halfW / std::fabs(dx)) : 1e9f;
            float ty = (std::fabs(dy) > 1e-3f) ? (halfH / std::fabs(dy)) : 1e9f;
            float t = std::min(tx, ty);
            sx = centerX + dx * t;
            sy = centerY + dy * t;
        }
    };

    const PrimaryGuidanceState& ps = gEvaluator.primaryState();

    if (mode == QuestGuidanceMode::ClassicGuided) {
        if (settings.handheld.quest_compass_tracker && ps.valid) {
            const RouteResult& route = ps.route;
            if (route.status == RouteStatus::RadiusZone) {
                float sx = 0.0f;
                float sy = 0.0f;
                if (tileToMapScreen(route.targetTile, &sx, &sy)) {
                    const float radiusPx = std::max(ui.dp(6.0f), static_cast<float>(std::max(1, route.targetRadius)) * pxPerTile);
                    muiFillCircle(sx, sy, radiusPx, pal.warningAccent.withAlpha(28));
                    drawDashedCircle(sx, sy, radiusPx, ui.dp(1.3f), pal.warningAccent.withAlpha(200));
                }
            }

            int targetTile = -1;
            if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
                targetTile = route.firstEdge.tile;
            } else if (route.status == RouteStatus::DirectTarget || route.status == RouteStatus::MultiTarget) {
                targetTile = route.targetTile;
            }
            float sx = 0.0f;
            float sy = 0.0f;
            if (tileToMapScreen(targetTile, &sx, &sy)) {
                clampToMapBounds(sx, sy);
                const float dRad = ui.dp(isMinimap ? 4.2f : 5.5f);
                drawDiamondShape(
                    sx, sy, dRad, dRad,
                    pal.crtBg.withAlpha(210),
                    route.portalBlocked ? pal.dangerFg : pal.focusBracket,
                    ui.dp(1.3f));
            }
        }

        for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
            if (m.elevation != curElev) {
                continue;
            }
            if (m.kind == OverheadMarkerKind::None || m.kind == OverheadMarkerKind::InProgressSilverQuestion) {
                continue;
            }
            float sx = 0.0f;
            float sy = 0.0f;
            if (!tileToMapScreen(m.tile, &sx, &sy)) {
                continue;
            }
            if (!isInsideMapBounds(sx, sy)) {
                continue;
            }
            const MuiColor col = (m.kind == OverheadMarkerKind::TurnInGoldQuestion || m.kind == OverheadMarkerKind::TrackedTurnInGold)
                ? pal.focusBracket
                : pal.warningAccent;
            const float r = ui.dp(isMinimap ? 3.0f : 4.0f);
            muiFillCircle(sx, sy, r + ui.dp(1.0f), pal.crtBg.withAlpha(200));
            muiStrokeCircle(sx, sy, r, ui.dp(1.2f), col);
        }
        return;
    }

    // Modes 0 (Progressive Explorer) & 1 (Modern CRPG):
    // Draw soft dashed L2 search circles & crisp L3 exact markers on minimap/automap.
    for (const QuestEvalResult& qr : gEvaluator.questStates()) {
        if (qr.state != QuestLifecycleState::ActiveStage || qr.activeStageIndex < 0
            || qr.filteredByProfile || qr.townSuppressed) {
            continue;
        }
        const int tier = getQuestHintTierByIndex(qr.questIndex);
        const QuestMapDisplayLevel lvl = questMapDisplayLevel(mode, tier);
        if (lvl == QuestMapDisplayLevel::None) {
            continue;
        }

        int anchorTile = -1;
        int radius = 12;
        bool isPortal = false;
        if (!resolveActiveQuestMapAnchor(qr.questIndex, qr, curMap, curElev, lvl == QuestMapDisplayLevel::AreaCircle, &anchorTile, &radius, &isPortal)) {
            continue;
        }

        float sx = 0.0f;
        float sy = 0.0f;
        if (!tileToMapScreen(anchorTile, &sx, &sy)) {
            continue;
        }

        const bool isPrimary = (ps.valid && ps.questIndex == qr.questIndex);
        if (lvl == QuestMapDisplayLevel::AreaCircle) {
            const float radiusPx = std::max(ui.dp(7.0f), static_cast<float>(radius) * pxPerTile);
            muiFillCircle(sx, sy, radiusPx, pal.warningAccent.withAlpha(isPrimary ? 28 : 18));
            drawDashedCircle(sx, sy, radiusPx, ui.dp(1.25f), pal.warningAccent.withAlpha(isPrimary ? 195 : 145));
        } else {
            if (isPrimary) {
                clampToMapBounds(sx, sy);
            } else if (!isInsideMapBounds(sx, sy)) {
                continue;
            }
            const float dRad = ui.dp(isMinimap ? 4.2f : 5.4f);
            const bool blocked = isPrimary && ps.route.portalBlocked;
            drawDiamondShape(
                sx, sy, dRad, dRad,
                pal.crtBg.withAlpha(212),
                blocked ? pal.dangerFg : (qr.readyToTurnIn ? pal.focusBracket : pal.warningAccent),
                ui.dp(1.3f));
        }
    }

    if (mode == QuestGuidanceMode::ModernCrpg) {
        for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
            if (m.elevation != curElev) {
                continue;
            }
            if (m.kind != OverheadMarkerKind::TurnInGoldQuestion && m.kind != OverheadMarkerKind::TrackedTurnInGold) {
                continue;
            }
            float sx = 0.0f;
            float sy = 0.0f;
            if (!tileToMapScreen(m.tile, &sx, &sy)) {
                continue;
            }
            if (!isInsideMapBounds(sx, sy)) {
                continue;
            }
            const float r = ui.dp(isMinimap ? 3.0f : 3.8f);
            muiFillCircle(sx, sy, r + ui.dp(0.8f), pal.crtBg.withAlpha(200));
            muiStrokeCircle(sx, sy, r, ui.dp(1.2f), pal.focusBracket);
        }
    }
}

QuestGuidanceOverlayStats questGuidanceGetLastOverlayStats()
{
    return gLastOverlayStats;
}

OverheadMarkerKind questGuidanceGetCachedOverheadKindForObjectId(int objectId)
{
    return gEvaluator.markerForObjectId(objectId);
}

OverheadMarkerKind questGuidanceGetCachedOverheadKindForScript(int scriptIndex, int pid)
{
    OverheadMarkerKind best = OverheadMarkerKind::None;
    for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
        if (m.scriptIndex != scriptIndex) {
            continue;
        }
        if (pid >= 0 && m.pid != pid) {
            continue;
        }
        best = mergeOverheadMarker(best, m.kind);
    }
    return best;
}

size_t questGuidanceGetCachedMarkerCount()
{
    return gEvaluator.npcMarkers().size();
}

#endif // !defined(QUEST_GUIDANCE_LOGIC_ONLY)

} // namespace fallout
