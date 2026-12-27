#ifndef FALLOUT_QUEST_GUIDANCE_H_
#define FALLOUT_QUEST_GUIDANCE_H_

#include <cstddef>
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

// Lifecycle (main loop / non-render pass only).
void questGuidanceInit();
void questGuidanceReset();
void questGuidanceOnGameLoaded();
void questGuidanceOnMapChanged();
void questGuidanceInvalidateCache();
void questGuidanceUpdateFrame(bool forceImmediate = false);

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
