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

#include "combat.h"
#include "combat_tactics.h"
#include "critter.h"
#include "db.h"
#include "debug.h"
#include "exploration_ux.h"
#include "game.h"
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
    constexpr float kPi = 3.14159265f;

    // Runtime state (strictly NO raw Object* cached across frames).
    MapGraph gMapGraph;
    QuestGuidanceDb gQuestDb;
    QuestGuidanceEvaluator gEvaluator;

    bool gAssetsAttempted = false;
    bool gAssetsLoaded = false;
    bool gProfileChecked = false;
    QuestGuidanceProfile gActiveProfile = QuestGuidanceProfile::Unsupported;

    bool gCacheDirty = true;
    uint32_t gLastEvalMs = 0;
    int gLastEvalMap = -1;
    int gLastEvalElev = -1;
    bool gLastEvalInCombat = false;
    int gLastPrimaryKey = -1;
    int gLastOverheadMode = -1;
    bool gLastCompassEnabled = true;

    // One-shot radius entry notification state.
    int gNotifiedRadiusQuestIdx = -1;
    int gNotifiedRadiusStageIdx = -1;
    bool gWasInRadiusZone = false;

    // Pre-allocated scratch buffers reused across frames (zero hot-path heap allocation).
    std::vector<MapNpcSnapshot> gNpcSnapshots;
    std::vector<MuiRect> gHudAvoidRects;
    std::vector<SDL_FPoint> gPolyScratch;
    std::u32string gCachedCompassLabel;
    std::u32string gCachedPortalHint;
    bool gHasCachedMinimapRect = false;
    MuiRect gCachedMinimapNormRect {};

    QuestGuidanceOverlayStats gLastOverlayStats {};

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
        gHudAvoidRects.reserve(static_cast<size_t>(HudElementId::Count) + 4);
        gPolyScratch.reserve(16);
        gAssetsLoaded = true;

        debugPrint("\nQuestGuidance: loaded %zu maps, %zu portal edges, %zu quests.\n",
            gMapGraph.mapCount(),
            gMapGraph.edgeCount(),
            gQuestDb.questCount());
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

    void drawOverheadBadge(
        MuiContext& ui,
        float cx,
        float cy,
        OverheadMarkerKind kind,
        float alphaScale,
        bool reduceMotion)
    {
        const MuiTheme& theme = muiTheme();
        const MuiThemePalette& pal = muiSkinPalette();

        static const std::u32string kExclaim = U"!";
        static const std::u32string kQuestion = U"?";

        const float badgeH = ui.dp(18.0f);
        const float radius = badgeH * 0.5f;
        const float pulse = reduceMotion
            ? 0.5f
            : (0.5f + 0.5f * std::sin(static_cast<float>(ui.now) * 0.006f));
        const float bobY = reduceMotion
            ? 0.0f
            : (-ui.dp(1.8f) * pulse);

        switch (kind) {
        case OverheadMarkerKind::AvailableAmberExclaim: {
            float y = cy + bobY * 0.5f;
            MuiColor halo = scaleAlpha(pal.warningAccent.withAlpha(64), alphaScale);
            muiFillCircle(cx, y, radius + ui.dp(2.0f + 1.4f * pulse), halo);
            muiFillCircle(cx, y, radius, scaleAlpha(pal.warningAccent, alphaScale));
            muiStrokeCircle(cx, y, radius, ui.dp(1.3f), scaleAlpha(pal.crtShadow, alphaScale));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kExclaim, textRect, ui.dp(13.5f), scaleAlpha(pal.crtShadow, alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TurnInGoldQuestion: {
            float y = cy + bobY;
            MuiColor halo = scaleAlpha(pal.focusBracket.withAlpha(static_cast<Uint8>(75 + 55 * pulse)), alphaScale);
            muiFillCircle(cx, y, radius + ui.dp(2.5f + 2.0f * pulse), halo);
            muiFillCircle(cx, y, radius, scaleAlpha(pal.focusBracket, alphaScale));
            muiStrokeCircle(cx, y, radius, ui.dp(1.4f), scaleAlpha(pal.crtShadow, alphaScale));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(13.5f), scaleAlpha(pal.crtShadow, alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TrackedTurnInGold: {
            float y = cy + bobY;
            // Diamond backing + pulsing gold '?'
            drawDiamondShape(
                cx, y,
                radius + ui.dp(3.5f + 1.5f * pulse),
                radius + ui.dp(3.5f + 1.5f * pulse),
                scaleAlpha(pal.crtBg.withAlpha(220), alphaScale),
                scaleAlpha(pal.warningAccent, alphaScale),
                ui.dp(1.5f));
            muiFillCircle(cx, y, radius * 0.88f, scaleAlpha(pal.focusBracket, alphaScale));
            MuiRect textRect = { cx - radius, y - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(13.0f), scaleAlpha(pal.crtShadow, alphaScale), MuiAlign::Center, MuiAlign::Center);
            break;
        }
        case OverheadMarkerKind::TrackedTargetDiamond: {
            float y = cy + bobY * 0.6f;
            drawDiamondShape(
                cx, y,
                radius * 0.95f,
                radius * 1.05f,
                scaleAlpha(pal.warningAccent, alphaScale),
                scaleAlpha(pal.crtShadow, alphaScale),
                ui.dp(1.5f));
            drawDiamondShape(
                cx, y,
                radius * 0.42f,
                radius * 0.46f,
                scaleAlpha(pal.focusBracket, alphaScale),
                scaleAlpha(pal.focusBracket, 0.0f),
                0.0f);
            break;
        }
        case OverheadMarkerKind::InProgressSilverQuestion: {
            MuiColor bg = scaleAlpha(pal.panelBg.withAlpha(225), alphaScale);
            MuiColor rim = scaleAlpha(theme.textDim.withAlpha(210), alphaScale);
            muiFillCircle(cx, cy, radius * 0.92f, bg);
            muiStrokeCircle(cx, cy, radius * 0.92f, ui.dp(1.2f), rim);
            MuiRect textRect = { cx - radius, cy - radius, badgeH, badgeH };
            muiDrawTextAligned(kQuestion, textRect, ui.dp(12.5f), scaleAlpha(theme.textDim, alphaScale), MuiAlign::Center, MuiAlign::Center);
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

    void collectVisibleHudRects(const MuiContext& ui)
    {
        gHudAvoidRects.clear();
        for (int i = 0; i < static_cast<int>(HudElementId::Count); ++i) {
            MuiRect r {};
            if (touchHudGetElementRect(static_cast<HudElementId>(i), &r) && r.w > 0.0f && r.h > 0.0f) {
                gHudAvoidRects.push_back(r);
            }
        }
        // Also avoid the HUD minimap box when visible (cached during updateFrame for zero render-pass allocs).
        if (settings.handheld.hud_minimap && gHasCachedMinimapRect && gCachedMinimapNormRect.w > 0.0f && gCachedMinimapNormRect.h > 0.0f) {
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

} // namespace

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
    gHudAvoidRects.reserve(static_cast<size_t>(HudElementId::Count) + 4);
    gPolyScratch.reserve(16);
    gAssetsAttempted = false;
    gAssetsLoaded = false;
    gProfileChecked = false;
    gActiveProfile = QuestGuidanceProfile::Unsupported;
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gLastEvalInCombat = false;
    gLastPrimaryKey = -1;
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
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gLastEvalInCombat = false;
    gLastPrimaryKey = -1;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    gNpcSnapshots.clear();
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
    gCacheDirty = true;
    gLastEvalMs = 0;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    detectGameProfile();
    if (gActiveProfile != QuestGuidanceProfile::Unsupported) {
        ensureAssetsLoaded();
        if (gAssetsLoaded) {
            questGuidanceUpdateFrame(true);
        }
    }
}

void questGuidanceOnMapChanged()
{
    gCacheDirty = true;
    gLastEvalMs = 0;
    gLastEvalMap = -1;
    gLastEvalElev = -1;
    gNotifiedRadiusQuestIdx = -1;
    gNotifiedRadiusStageIdx = -1;
    gWasInRadiusZone = false;
    gHasCachedMinimapRect = false;
}

void questGuidanceInvalidateCache()
{
    gCacheDirty = true;
    gLastEvalMs = 0;
}

void questGuidanceUpdateFrame(bool forceImmediate)
{
    if (!gGameLoaded || gDude == nullptr || mapIsLoading()) {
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
    if (!gAssetsLoaded) {
        return;
    }

    const int curMap = static_cast<int>(mapGetCurrentMap());
    const int curElev = static_cast<int>(gElevation);
    const bool inCombat = isInCombat();
    const int overheadMode = std::clamp(settings.handheld.quest_overhead_markers, 0, 2);
    const bool compassEnabled = settings.handheld.quest_compass_tracker;

    QuestItemView primaryItem {};
    const bool hasPrimary = questTrackerGetPrimaryPinnedQuest(&primaryItem);
    const int primaryKey = hasPrimary ? primaryItem.questKey : -1;

    const uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
    const bool stateChanged = forceImmediate
        || gCacheDirty
        || curMap != gLastEvalMap
        || curElev != gLastEvalElev
        || inCombat != gLastEvalInCombat
        || primaryKey != gLastPrimaryKey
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
    opts.overheadMarkersMode = overheadMode;
    opts.compassTrackerEnabled = compassEnabled;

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

    if (gLastOverlayStats.radiusZoneActive) {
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
    return gActiveProfile != QuestGuidanceProfile::Unsupported
        && gAssetsLoaded
        && gEvaluator.isEnabled()
        && (settings.handheld.quest_overhead_markers > 0 || settings.handheld.quest_compass_tracker);
}

int questGuidanceGetRecommendedElevatorLevel(int elevatorId)
{
    if (!questGuidanceIsEnabled() || !settings.handheld.quest_compass_tracker || isInCombat()) {
        return -1;
    }
    return gEvaluator.recommendedElevatorLevel(elevatorId);
}

WorldmapGuidanceTarget questGuidanceGetPrimaryWorldmapTarget()
{
    if (!questGuidanceIsEnabled() || !settings.handheld.quest_compass_tracker) {
        return WorldmapGuidanceTarget {};
    }
    return gEvaluator.worldmapTarget();
}

void questGuidanceDrawWorldOverlay(MuiContext& ui)
{
    gLastOverlayStats.overheadMarkersDrawn = 0;
    gLastOverlayStats.floatingTextAvoidedCount = 0;
    gLastOverlayStats.compassDrawn = false;
    gLastOverlayStats.lastCompassRect = QuestScreenRect {};

    if (!gGameLoaded || gDude == nullptr || mapIsLoading() || isInCombat()
        || muiHasModal() || windowIsModalShown() || !questGuidanceIsEnabled()) {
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

    const auto& markers = gEvaluator.npcMarkers();
    const PrimaryGuidanceState& ps = gEvaluator.primaryState();

    // 1. Safe live-object scan: NEVER dereferences cached raw Object* across frames!
    // Matches cached objectIds against live objects present at gElevation right now.
    bool livePrimaryBoundFound = false;
    int livePrimaryBoundTile = -1;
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
            if (ps.valid && ps.boundTargetObjectId != -1 && oid == ps.boundTargetObjectId) {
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
                continue;
            }
            if (matched->scriptIndex >= 0 && resolveObjectScriptIndexReadOnly(obj) != matched->scriptIndex) {
                continue;
            }

            if (ps.valid && ps.boundTargetObjectId != -1 && oid == ps.boundTargetObjectId) {
                primaryTargetAlreadyBadged = true;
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

            float alphaScale = 1.0f;
            float liftPx = 0.0f;
            if (hasNearbyAboveTileFloatingText(obj->tile)) {
                alphaScale = 0.35f;
                liftPx = ui.dp(22.0f);
                gLastOverlayStats.floatingTextAvoidedCount++;
            }

            const float cx = objRect.centerX();
            const float cy = objRect.y - ui.dp(12.0f) - liftPx;
            drawOverheadBadge(ui, cx, cy, matched->kind, alphaScale, reduceMotion);
            gLastOverlayStats.overheadMarkersDrawn++;
        }
    }

    // 2. Primary waypoint world marker / radius zone / off-screen edge compass.
    if (!settings.handheld.quest_compass_tracker || !ps.valid) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    const RouteResult& route = ps.route;

    int waypointTile = -1;
    bool drawWorldDiamondAtTile = false;
    if (route.status == RouteStatus::DirectTarget || route.status == RouteStatus::MultiTarget) {
        if (ps.boundTargetObjectId != -1) {
            if (livePrimaryBoundFound) {
                waypointTile = livePrimaryBoundTile;
                drawWorldDiamondAtTile = !primaryTargetAlreadyBadged;
            } else {
                // Bound entity disappeared / was destroyed; avoid drawing an orphan marker.
                return;
            }
        } else {
            waypointTile = route.targetTile;
            drawWorldDiamondAtTile = tileIsValid(waypointTile);
        }
    } else if (route.status == RouteStatus::RadiusZone) {
        waypointTile = route.targetTile;
        float rcx = 0.0f;
        float rcy = 0.0f;
        if (tileToOutputXY(waypointTile, scale, &rcx, &rcy)) {
            const float radiusPx = std::max(ui.dp(28.0f), static_cast<float>(std::max(1, route.targetRadius)) * 28.0f * worldViewGetZoom() * scale);
            muiFillCircle(rcx, rcy, radiusPx, pal.warningAccent.withAlpha(24));
            muiStrokeCircle(rcx, rcy, radiusPx, ui.dp(1.8f), pal.warningAccent.withAlpha(175));
        }
    } else if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
        waypointTile = route.firstEdge.tile;
        drawWorldDiamondAtTile = tileIsValid(waypointTile);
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
        const float badgeY = targetSy - ui.dp(26.0f);
        drawOverheadBadge(ui, targetSx, badgeY, OverheadMarkerKind::TrackedTargetDiamond, 1.0f, reduceMotion);
        gLastOverlayStats.overheadMarkersDrawn++;
    }

    // 3. Off-screen edge compass (clamped inside safeRect and strictly avoiding ALL HUD rects).
    if (!onScreen && !(route.status == RouteStatus::RadiusZone && route.inRadiusZone)) {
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
            const MuiColor accentCol = route.portalBlocked ? pal.dangerBorder : pal.warningAccent;
            const MuiColor arrowCol = route.portalBlocked ? pal.dangerFg : pal.focusBracket;
            const MuiColor bgCol = pal.crtBg.withAlpha(232);
            const MuiColor txtCol = route.portalBlocked ? pal.dangerFg : pal.textPrimary;

            muiFillRoundRect(compassRect, compassRect.h * 0.5f, bgCol);
            muiStrokeRoundRect(compassRect, compassRect.h * 0.5f, ui.dp(1.4f), accentCol);

            const float arrowCx = compassRect.x + padX + arrowSize * 0.5f;
            const float arrowCy = compassRect.centerY();
            drawRotatedCompassArrow(arrowCx, arrowCy, arrowSize, angle, arrowCol, pal.crtShadow);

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
    if (outMarkers == nullptr || !gGameLoaded || isInCombat() || !questGuidanceIsEnabled()) {
        return;
    }
    if (elevation != static_cast<int>(gElevation)
        || static_cast<int>(mapGetCurrentMap()) != gLastEvalMap
        || elevation != gLastEvalElev) {
        return;
    }

    const MuiTheme& theme = muiTheme();
    const MuiThemePalette& pal = muiSkinPalette();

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
            rm.radiusDp = 3.4f;
            rm.category = RichMarkerCategory::QuestAvailable;
            break;
        case OverheadMarkerKind::TurnInGoldQuestion:
        case OverheadMarkerKind::TrackedTurnInGold:
            rm.color = pal.focusBracket;
            rm.radiusDp = 3.8f;
            rm.category = RichMarkerCategory::QuestTurnIn;
            break;
        case OverheadMarkerKind::TrackedTargetDiamond:
            rm.color = pal.warningAccent;
            rm.radiusDp = 3.6f;
            rm.category = RichMarkerCategory::QuestTarget;
            break;
        case OverheadMarkerKind::InProgressSilverQuestion:
            rm.color = theme.textDim;
            rm.radiusDp = 2.8f;
            rm.category = RichMarkerCategory::QuestTurnIn;
            break;
        case OverheadMarkerKind::None:
            continue;
        }
        outMarkers->push_back(rm);
    }

    // Primary waypoint / next-hop portal / radius perimeter markers.
    const PrimaryGuidanceState& ps = gEvaluator.primaryState();
    if (settings.handheld.quest_compass_tracker && ps.valid) {
        const RouteResult& route = ps.route;
        if (route.status == RouteStatus::RadiusZone && tileIsValid(route.targetTile)) {
            const float cx = static_cast<float>(HEX_GRID_WIDTH - 1 - (route.targetTile % HEX_GRID_WIDTH));
            const float cy = static_cast<float>(route.targetTile / HEX_GRID_WIDTH);
            const float r = static_cast<float>(std::max(3, route.targetRadius));
            constexpr int kRingPts = 8;
            for (int i = 0; i < kRingPts; ++i) {
                float a = static_cast<float>(i) * (2.0f * kPi / static_cast<float>(kRingPts));
                float rx = std::clamp(cx + std::cos(a) * r, 0.0f, static_cast<float>(HEX_GRID_WIDTH - 1));
                float ry = std::clamp(cy + std::sin(a) * r, 0.0f, static_cast<float>(HEX_GRID_HEIGHT - 1));
                outMarkers->push_back({ rx, ry, pal.warningAccent.withAlpha(190), 2.0f, RichMarkerCategory::QuestTarget });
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
                    3.8f,
                    RichMarkerCategory::QuestTarget,
                });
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
    if (!gGameLoaded || isInCombat() || !questGuidanceIsEnabled() || pxPerTile <= 0.0f) {
        return;
    }
    if (static_cast<int>(mapGetCurrentMap()) != gLastEvalMap || static_cast<int>(gElevation) != gLastEvalElev) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    const float halfW = (isMinimap ? clipRadiusOrW * 0.5f : clipRadiusOrW * 0.5f) - ui.dp(5.0f);
    const float halfH = (clipH > 0.0f ? clipH * 0.5f : clipRadiusOrW * 0.5f) - ui.dp(5.0f);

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

    // 1. Radius search zone circle on minimap/automap.
    const PrimaryGuidanceState& ps = gEvaluator.primaryState();
    if (settings.handheld.quest_compass_tracker && ps.valid) {
        const RouteResult& route = ps.route;
        if (route.status == RouteStatus::RadiusZone) {
            float sx = 0.0f;
            float sy = 0.0f;
            if (tileToMapScreen(route.targetTile, &sx, &sy)) {
                const float radiusPx = std::max(ui.dp(6.0f), static_cast<float>(std::max(1, route.targetRadius)) * pxPerTile);
                muiFillCircle(sx, sy, radiusPx, pal.warningAccent.withAlpha(36));
                muiStrokeCircle(sx, sy, radiusPx, ui.dp(1.4f), pal.warningAccent.withAlpha(210));
            }
        }

        // 2. Primary target / next-hop portal diamond (clamped to radar edge if off-minimap).
        int targetTile = -1;
        if (route.status == RouteStatus::PortalHop || route.status == RouteStatus::WorldmapExit) {
            targetTile = route.firstEdge.tile;
        } else if (route.status == RouteStatus::DirectTarget || route.status == RouteStatus::MultiTarget) {
            targetTile = route.targetTile;
        }
        float sx = 0.0f;
        float sy = 0.0f;
        if (tileToMapScreen(targetTile, &sx, &sy)) {
            float dx = sx - centerX;
            float dy = sy - centerY;
            if (halfW > 1.0f && halfH > 1.0f && (std::fabs(dx) > halfW || std::fabs(dy) > halfH)) {
                float tx = (std::fabs(dx) > 1e-3f) ? (halfW / std::fabs(dx)) : 1e9f;
                float ty = (std::fabs(dy) > 1e-3f) ? (halfH / std::fabs(dy)) : 1e9f;
                float t = std::min(tx, ty);
                sx = centerX + dx * t;
                sy = centerY + dy * t;
            }
            const float dRad = ui.dp(isMinimap ? 4.2f : 5.5f);
            drawDiamondShape(
                sx, sy, dRad, dRad,
                route.portalBlocked ? pal.dangerFg : pal.focusBracket,
                pal.crtShadow,
                ui.dp(1.0f));
        }
    }

    // 3. Highlight high-priority ! / ? NPCs inside map bounds.
    for (const NpcOverheadMarker& m : gEvaluator.npcMarkers()) {
        if (m.elevation != static_cast<int>(gElevation)) {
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
        if (std::fabs(sx - centerX) > halfW || std::fabs(sy - centerY) > halfH) {
            continue;
        }
        const MuiColor col = (m.kind == OverheadMarkerKind::TurnInGoldQuestion || m.kind == OverheadMarkerKind::TrackedTurnInGold)
            ? pal.focusBracket
            : pal.warningAccent;
        const float r = ui.dp(isMinimap ? 3.2f : 4.2f);
        muiFillCircle(sx, sy, r + ui.dp(1.2f), pal.crtShadow.withAlpha(200));
        muiFillCircle(sx, sy, r, col);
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
