#ifndef FALLOUT_QUEST_GUIDANCE_H_
#define FALLOUT_QUEST_GUIDANCE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "quest_guidance_logic.h"

namespace fallout {

class MuiContext;
struct Object;
struct RichMapMarker;

// Lightweight screen-space rectangle mirrored to MuiRect without pulling SDL headers.
struct QuestScreenRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float centerX() const { return x + w * 0.5f; }
    float centerY() const { return y + h * 0.5f; }
};

// Read-only diagnostic snapshot populated during frame update & world overlay render
// for Tier 2 automated benchmarks (BENCHMARK.md §3).
struct QuestGuidanceOverlayStats {
    int overheadMarkersDrawn = 0;
    int floatingTextAvoidedCount = 0;
    int roofOccludedCount = 0;
    bool compassDrawn = false;
    QuestScreenRect lastCompassRect {};
    int activeMapMarkersCount = 0;
    bool radiusZoneActive = false;
    bool inRadiusZone = false;
    int remainingTargets = 0;
    RouteStatus primaryRouteStatus = RouteStatus::None;
    PortalEdgeKind primaryFirstEdgeKind = PortalEdgeKind::ExitGrid;
    int primaryFirstEdgeNextMap = -1;
    int primaryFirstEdgeNextElev = 0;
    int primaryFirstEdgeElevatorId = -1;
    int primaryFirstEdgeElevatorLevel = -1;
    bool primaryPortalBlocked = false;
    bool sensePulseActive = false;
    float sensePulseAlpha = 0.0f;
};

struct QuestPipboyCardGuidance {
    bool available = false;
    int questIndex = -1;
    int stageNumber = -1;
    int hintTier = 0;
    std::string l1HintUtf8;
    std::string l3HintUtf8;
    bool hasL1Hint = false;
    bool hasL3Hint = false;
};

// Pure strictly read-only LVAR slice lookup (zero writes, zero allocations).
// Separated for direct memory-byte invariance verification in quest_guidance_test.
bool questPeekLvarFromTable(
    int scriptType,
    int localVarsOffset,
    int localVarsCount,
    const int* mapLocalVars,
    int mapLocalVarsLength,
    int lvarIdx,
    int* outVal);

#if !defined(QUEST_GUIDANCE_LOGIC_ONLY)

// Strictly read-only object LVAR probe: never initializes unallocated script LVARs,
// never reallocates gMapLocalVars, and performs zero writes.
bool questPeekObjectLvar(Object* obj, int lvarIdx, int* outVal);

// Strictly read-only physical roof occlusion probe (enforced in ALL modes).
bool questIsObjectOccludedByRoof(const Object* obj);

// Lifecycle (main loop / non-render pass only).
void questGuidanceInit();
void questGuidanceReset();
void questGuidanceOnGameLoaded();
void questGuidanceOnMapChanged();
void questGuidanceInvalidateCache();
void questGuidanceUpdateFrame(bool forceImmediate = false);

// 3-second Sense Pulse (triggered by left Eye button / explorationUxTriggerSearchPulse).
void questGuidanceTriggerSensePulse(uint32_t durationMs = kQuestSensePulseDefaultDurationMs);
void questGuidanceCancelSensePulse();
bool questGuidanceIsSensePulseActive();

// Barter-safe dialog session hooks (invoked ONLY from core game_dialog.cc).
void questGuidanceOnDialogSessionBegin(Object* speaker);
void questGuidanceOnDialogSessionEnd(int speakerSid, bool dialogWindowOpened);

// Sidecar persistence ([quest_guidance] in SLOTxx/handheld_meta.ini).
std::string questGuidanceSerializeMetaIni();
bool questGuidanceDeserializeMetaIni(const std::string& iniText);

// Pip-Boy stepped clue controls & hint lookup.
QuestPipboyCardGuidance questGuidanceGetPipboyCardInfo(
    int locationMsgId,
    int gvar,
    int displayVal,
    int completedVal);
int questGuidanceStepHintTier(int questIndex);
bool questGuidanceResetHintTier(int questIndex);

// Authoritative completion override for QuestTracker (works even when visual guidance is Off).
// Returns:  0 = no completed_cond override (use quests.txt completedThreshold),
//          -1 = still active (objective reached vanilla threshold before NPC turn-in!),
//          +1 = completed (or terminally failed past vanilla threshold).
int questGuidanceEvalCompletionOverride(
    int locationMsgId,
    int gvar,
    int displayVal,
    int completedVal);

// Read-only state queries (safe during MUI build() render pass).
QuestGuidanceProfile questGuidanceGetActiveProfile();
bool questGuidanceIsEnabled();
int questGuidanceGetRecommendedElevatorLevel(int elevatorId);
WorldmapGuidanceTarget questGuidanceGetPrimaryWorldmapTarget();

// Four-surface render hooks (strictly read-only, zero hot-path heap allocation).
void questGuidanceDrawWorldOverlay(MuiContext& ui);
void questGuidanceAppendMapMarkers(int elevation, std::vector<RichMapMarker>* outMarkers);
void questGuidanceDrawMapOverlay(
    MuiContext& ui,
    float centerX,
    float centerY,
    float cxTile,
    float cyTile,
    float pxPerTile,
    float clipRadiusOrW,
    float clipH,
    bool isMinimap);

// Read-only diagnostic inspection helpers for Tier 2 headless benchmarks.
QuestGuidanceOverlayStats questGuidanceGetLastOverlayStats();
OverheadMarkerKind questGuidanceGetCachedOverheadKindForObjectId(int objectId);
OverheadMarkerKind questGuidanceGetCachedOverheadKindForScript(int scriptIndex, int pid = -1);
size_t questGuidanceGetCachedMarkerCount();

#endif // !defined(QUEST_GUIDANCE_LOGIC_ONLY)

} // namespace fallout

#endif /* FALLOUT_QUEST_GUIDANCE_H_ */
