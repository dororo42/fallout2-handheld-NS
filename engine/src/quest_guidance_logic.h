#ifndef FALLOUT_QUEST_GUIDANCE_LOGIC_H_
#define FALLOUT_QUEST_GUIDANCE_LOGIC_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fallout {

// Supported game profiles (SPEC.md §3).
// Non-FO2 total conversions fail closed as Unsupported.
enum class QuestGuidanceProfile : uint8_t {
    Unsupported = 0,
    Fo2Vanilla = 1,
    Fo2Hf162dRpu = 2,
};

// Vanilla Fallout 2 hard upper bounds for INV-4 safety enforcement.
constexpr int kQuestVanillaMaxMapCount = 151;
constexpr int kQuestVanillaMaxScriptCount = 1303;
constexpr int kQuestMaxElevations = 3;
constexpr int kQuestMaxElevatorId = 28;
constexpr int kQuestMaxElevatorLevels = 4;
constexpr int kQuestBlockedEdgePenalty = 100;
constexpr int kQuestMaxExprDepth = 64;
constexpr int kQuestMaxExprNodes = 512;
constexpr size_t kQuestMaxExprLength = 4096;

// Single-NPC overhead badge kinds ordered strictly by arbitration priority:
// TrackedTurnInGold > TurnInGoldQuestion > AvailableAmberExclaim
//   > TrackedTargetDiamond > InProgressSilverQuestion > None.
enum class OverheadMarkerKind : uint8_t {
    None = 0,
    InProgressSilverQuestion = 1,
    TrackedTargetDiamond = 2,
    AvailableAmberExclaim = 3,
    TurnInGoldQuestion = 4,
    TrackedTurnInGold = 5,
};

enum class QuestStageMode : uint8_t {
    Exact = 0,
    MultiTarget = 1,
    Radius = 2,
};

// Matches SPEC.md §4.2 map_portals.dat kind integers 0..6.
enum class PortalEdgeKind : uint8_t {
    ExitGrid = 0,
    Stairs = 1,
    LadderUp = 2,
    LadderDown = 3,
    Elevator = 4,
    ScriptPortal = 5,
    WorldmapExit = 6,
};

enum class QuestLifecycleState : uint8_t {
    Hidden = 0,
    Available = 1,
    ActiveStage = 2,
    Failed = 3,
    Completed = 4,
};

enum class RouteStatus : uint8_t {
    None = 0,
    DirectTarget = 1,
    MultiTarget = 2,
    RadiusZone = 3,
    PortalHop = 4,
    WorldmapExit = 5,
    Unreachable = 6,
};

struct WorldmapGuidanceTarget {
    bool valid = false;
    int targetCity = -1;
    bool cityKnown = false;
    int locationMsgId = 0;
};

// Enum string / priority helpers.
int overheadMarkerPriority(OverheadMarkerKind kind);
OverheadMarkerKind mergeOverheadMarker(OverheadMarkerKind current, OverheadMarkerKind candidate);
const char* overheadMarkerKindName(OverheadMarkerKind kind);
bool parseOverheadMarkerKind(const std::string& name, OverheadMarkerKind* out);

const char* portalEdgeKindName(PortalEdgeKind kind);
bool parsePortalEdgeKind(const std::string& name, PortalEdgeKind* out);

const char* questStageModeName(QuestStageMode mode);
bool parseQuestStageMode(const std::string& name, QuestStageMode* out);

const char* questLifecycleStateName(QuestLifecycleState state);
bool parseQuestLifecycleState(const std::string& name, QuestLifecycleState* out);

const char* routeStatusName(RouteStatus status);
bool parseRouteStatus(const std::string& name, RouteStatus* out);

const char* questGuidanceProfileName(QuestGuidanceProfile profile);
bool parseQuestGuidanceProfile(const std::string& name, QuestGuidanceProfile* out);

// Pure fingerprint classifier matching SPEC.md §3.
QuestGuidanceProfile detectQuestGuidanceProfile(
    int globalVarsLength,
    int mapMaxCount,
    int scriptListLength,
    const char* arroyoVillageMapName,
    const char* klamathDowntownMapName,
    const char* denEntranceMapName,
    const char* script10FileName,
    const char* script76FileName);

// O(1) Fallout 2 200x200 hex-grid distance (returns 1000000 for invalid tiles).
int questHexTileDistance(int tileA, int tileB);

// ============================================================================
// Condition Expression Compiler & Evaluator (SPEC.md §4.4)
// ============================================================================

enum class ExprNodeKind : uint8_t {
    ConstBool = 0,
    Not,
    And,
    Or,
    Compare,
    BitTest,
    MapIs,
    ElevIs,
    NpcAlive,
};

enum class ExprValueSource : uint8_t {
    Gvar = 0,
    Mvar,
    Lvar,
    Stat,
    Skill,
    Item,
    Perk,
    Level,
    Karma,
    TimeHour,
    AreaKnown,
    PartyItem,
};

enum class ExprCmpOp : uint8_t {
    Eq = 0,
    Ne,
    Ge,
    Le,
    Gt,
    Lt,
};

struct ExprNode {
    ExprNodeKind kind = ExprNodeKind::ConstBool;
    ExprValueSource source = ExprValueSource::Gvar;
    ExprCmpOp cmpOp = ExprCmpOp::Eq;
    bool flag = false; // ConstBool truth value, or negate flag for *_nbit
    int32_t arg = 0;
    int32_t rhsValue = 0;
    uint32_t bitMask = 0;
    int32_t left = -1;
    int32_t right = -1;
};

// Lightweight reference into a shared flat ExprNode pool.
struct ExprRef {
    int32_t root = -1;
    bool empty = true;
    bool valid = true;

    bool isEmpty() const { return empty; }
    bool isValid() const { return valid; }
    bool hasCompiledExpr() const { return !empty && valid && root >= 0; }
};

// Standalone compiled expression owning its flat node vector.
struct CompiledExpr {
    std::vector<ExprNode> nodes;
    ExprRef ref;

    bool isEmpty() const { return ref.isEmpty(); }
    bool isValid() const { return ref.isValid(); }
    bool hasCompiledExpr() const { return ref.hasCompiledExpr(); }
};

// Zero-allocation read-only query interface for Wave 2A engine binding & tests.
struct QuestEvalCallbacks {
    void* userData = nullptr;
    int (*getGvar)(void* userData, int idx) = nullptr;
    int (*getMvar)(void* userData, int idx) = nullptr;
    // Must be strictly read-only and return 0 when uninitialized or OOB.
    int (*getLvar)(void* userData, int objectId, int idx) = nullptr;
    int (*getStat)(void* userData, int statIdx) = nullptr;
    int (*getSkill)(void* userData, int skillIdx) = nullptr;
    int (*getItemCount)(void* userData, int pid) = nullptr;
    int (*getPartyItemCount)(void* userData, int pid) = nullptr;
    int (*getPerkRank)(void* userData, int perkIdx) = nullptr;
    int (*getLevel)(void* userData) = nullptr;
    int (*getKarma)(void* userData) = nullptr;
    int (*getTimeHour)(void* userData) = nullptr;
    bool (*isAreaKnown)(void* userData, int areaId) = nullptr;
};

struct QuestEvalContext {
    const QuestEvalCallbacks* callbacks = nullptr;
    int currentMap = -1;
    int currentElev = 0;
    int currentTile = -1;
    int subjectObjectId = -1;
    bool subjectAlive = true;
    bool inCombat = false;

    int getGvar(int idx) const;
    int getMvar(int idx) const;
    int getLvar(int objectId, int idx) const;
    int getStat(int statIdx) const;
    int getSkill(int skillIdx) const;
    int getItemCount(int pid) const;
    int getPartyItemCount(int pid) const;
    int getPerkRank(int perkIdx) const;
    int getLevel() const;
    int getKarma() const;
    int getTimeHour() const;
    bool isAreaKnown(int areaId) const;
};

// Compiles [exprText] into flat [pool], returning an ExprRef.
// Whitespace-only input returns {root=-1, empty=true, valid=true}.
// Invalid/malformed/too-deep/overflowing input rolls back added nodes and
// returns {root=-1, empty=false, valid=false}.
ExprRef compileExprIntoPool(
    const std::string& exprText,
    std::vector<ExprNode>* pool,
    std::string* errorOut = nullptr);

CompiledExpr compileConditionExpr(
    const std::string& exprText,
    std::string* errorOut = nullptr);

// Zero-heap-allocation hot-path evaluator.
bool evalExprFromPool(
    const std::vector<ExprNode>& pool,
    ExprRef ref,
    const QuestEvalContext& ctx,
    bool defaultIfEmpty = true);

bool evalConditionExpr(
    const CompiledExpr& expr,
    const QuestEvalContext& ctx,
    bool defaultIfEmpty = true);

// ============================================================================
// Static Portal Topology Graph & Multi-Hop Router (SPEC.md §4.2)
// ============================================================================

struct PortalEdge {
    int fromMap = -1;
    int fromElev = 0;
    int toMap = -1; // -1 = WorldmapExit
    int toElev = 0;
    PortalEdgeKind kind = PortalEdgeKind::ExitGrid;
    int tile = -1;
    int pid = 0;
    int elevatorId = -1;
    int elevatorLevel = -1;
    bool rpuOnly = false;
    ExprRef condExpr;
};

struct MapMeta {
    int mapId = -1;
    int cityId = -1;
    bool rpuOnly = false;
};

struct RouteStepEdge {
    PortalEdgeKind kind = PortalEdgeKind::ExitGrid;
    int tile = -1;
    int pid = 0;
    int elevatorId = -1;
    int elevatorLevel = -1;
    int nextMap = -1;
    int nextElev = 0;
};

struct RouteRequest {
    int fromMap = -1;
    int fromElev = 0;
    int fromTile = -1;
    int targetMap = -1;
    int targetElev = 0;
    int targetCity = -1; // optional; auto-resolved via MapGraph if < 0
    int targetLocationMsgId = 0;
    QuestStageMode targetMode = QuestStageMode::Exact;
    int targetTile = -1;
    int targetRadius = 0;
    QuestGuidanceProfile profile = QuestGuidanceProfile::Fo2Hf162dRpu;
};

struct RouteResult {
    RouteStatus status = RouteStatus::None;
    bool hasFirstEdge = false;
    RouteStepEdge firstEdge;
    int hopCount = 0;
    bool portalBlocked = false;
    bool inRadiusZone = false;
    int targetTile = -1;
    int targetRadius = 0;
    WorldmapGuidanceTarget worldmapTarget;
};

// Reusable scratch buffers for zero-allocation Dijkstra / BFS queries.
struct RouteScratch {
    struct HeapItem {
        int32_t cost = 0;
        int32_t hops = 0;
        int32_t node = 0;
    };

    std::vector<int32_t> dist;
    std::vector<int32_t> hops;
    std::vector<int32_t> parentNode;
    std::vector<int32_t> parentEdge;
    std::vector<uint32_t> visitedStamp;
    std::vector<HeapItem> heap;
    uint32_t currentStamp = 0;

    void prepare(int nodeCount);
};

struct MapGraphNode {
    int mapId = -1;
    int elev = 0;
};

class MapGraph {
public:
    void clear();

    bool parse(const std::string& content, std::string* errorOut = nullptr);

    int nodeCount() const { return nodeCount_; }
    int maxMapId() const { return maxMapId_; }
    size_t mapCount() const { return maps_.size(); }
    size_t edgeCount() const { return edges_.size(); }

    bool hasMap(int mapId) const;
    int getCityForMap(int mapId) const;
    bool isMapRpuOnly(int mapId) const;

    const std::vector<MapMeta>& maps() const { return maps_; }
    const std::vector<PortalEdge>& edges() const { return edges_; }
    const std::vector<ExprNode>& exprPool() const { return exprPool_; }

    // Enumerates all (mapId, elev) nodes that participate in edges (or elev 0
    // of registered maps with no edges) for B2 topology benchmarks.
    std::vector<MapGraphNode> collectActiveNodes(QuestGuidanceProfile profile) const;

    // Zero-allocation hot-path router once [scratch] has been prepared.
    RouteResult findRoute(
        const RouteRequest& req,
        const QuestEvalContext& ctx,
        RouteScratch* scratch) const;

    // Returns recommended elevator button level (0..3) if [route] uses [elevatorId], else -1.
    static int getRecommendedElevatorLevel(const RouteResult& route, int elevatorId);

private:
    int makeNodeId(int mapId, int elev) const;
    bool hasDirectWorldmapExit(int mapId, int elev, QuestGuidanceProfile profile) const;
    void finalizeIndex();

    std::vector<MapMeta> maps_;
    std::vector<int> mapToCity_;      // dense lookup by mapId (-1 if unknown)
    std::vector<uint8_t> mapPresent_; // dense lookup by mapId from M records (0/1)
    std::vector<uint8_t> mapInGraph_; // dense lookup by mapId from M or E records (0/1)
    std::vector<uint8_t> mapRpuOnly_; // dense lookup by mapId (0/1)
    std::vector<PortalEdge> edges_;   // sorted by fromNodeId (CSR)
    std::vector<uint32_t> nodeEdgeStart_;
    std::vector<ExprNode> exprPool_;
    int maxMapId_ = -1;
    int nodeCount_ = 0;
};

// ============================================================================
// Declarative Quest Guidance Database (SPEC.md §4.3)
// ============================================================================

struct QuestStageDef {
    int stageNumber = 1;
    ExprRef cond;
    QuestStageMode mode = QuestStageMode::Exact;
    int city = -1;
    int map = -1;
    int elev = 0;
    int script = -1;
    int pid = -1;
    int tile = -1;
    int radius = 0;

    int turninMap = -1;
    int turninElev = 0;
    int turninScript = -1;
    int turninPid = -1;
    int turninTile = -1;
    bool readyToTurnIn = false;
    bool hasExplicitReadyToTurnIn = false;
    ExprRef turninCond;
};

struct QuestDef {
    std::string id;
    int locationMsgId = 0;
    int gvar = -1;
    int displayVal = 1;
    int completedVal = 2;
    bool rpuOnly = false;
    int townEnemyGvar = -1;
    int hostileLvar = -1;

    ExprRef completedCond;
    ExprRef failedCond;
    ExprRef activeCond;

    int giverMap = -1;
    int giverElev = 0;
    int giverScript = -1;
    int giverPid = -1;
    int giverTile = -1;
    ExprRef giverCond;

    // Sorted ascending by stageNumber; evaluated highest-to-lowest.
    std::vector<QuestStageDef> stages;
};

class QuestGuidanceDb {
public:
    void clear();

    bool parse(const std::string& content, std::string* errorOut = nullptr);

    size_t questCount() const { return quests_.size(); }
    const std::vector<QuestDef>& quests() const { return quests_; }
    const std::vector<ExprNode>& exprPool() const { return exprPool_; }

    int findQuestIndexById(const std::string& id) const;

    // Builds an isolated single-quest database (reusing the compiled expr pool)
    // for per-quest lifecycle replay benchmarks without cross-quest NPC masking.
    bool sliceSingleQuest(size_t index, QuestGuidanceDb* out) const;

private:
    std::vector<QuestDef> quests_;
    std::vector<ExprNode> exprPool_;
};

// ============================================================================
// Quest State Machine, Single-NPC Aggregator & Cached Evaluator (SPEC.md §5)
// ============================================================================

struct PrimaryQuestSelector {
    bool active = false;
    int locationMsgId = -1;
    int gvar = -1;
    int displayVal = -1;   // < 0 = wildcard
    int completedVal = -1; // < 0 = wildcard
};

struct QuestEvalOptions {
    QuestGuidanceProfile profile = QuestGuidanceProfile::Fo2Hf162dRpu;
    int overheadMarkersMode = 2; // 0=Off, 1=Available+TurnIn, 2=All (with Silver ?)
    bool compassTrackerEnabled = true;
};

struct MapNpcSnapshot {
    int objectId = -1;
    int scriptIndex = -1;
    int pid = -1;
    int tile = -1;
    int elevation = 0;
    bool alive = true;
    bool hostile = false;
};

struct NpcOverheadMarker {
    int objectId = -1;
    int scriptIndex = -1;
    int pid = -1;
    int tile = -1;
    int elevation = 0;
    OverheadMarkerKind kind = OverheadMarkerKind::None;
    int questIndex = -1;
};

struct QuestEvalResult {
    int questIndex = -1;
    QuestLifecycleState state = QuestLifecycleState::Hidden;
    int activeStageIndex = -1; // index into QuestDef::stages, or -1
    bool readyToTurnIn = false;
    bool townSuppressed = false;
    bool filteredByProfile = false;
};

struct PrimaryGuidanceState {
    bool valid = false;
    int questIndex = -1;
    int stageIndex = -1;
    QuestStageMode mode = QuestStageMode::Exact;
    bool readyToTurnIn = false;
    int remainingTargets = 0;
    int boundTargetObjectId = -1;
    RouteResult route;
};

struct EvaluatorBufferCapacities {
    size_t npcMarkersCap = 0;
    size_t questStatesCap = 0;
    size_t scratchNpcBestCap = 0;
    size_t scratchNpcQuestCap = 0;
    size_t routeDistCap = 0;
    size_t routeHopsCap = 0;
    size_t routeParentNodeCap = 0;
    size_t routeParentEdgeCap = 0;
    size_t routeStampCap = 0;
    size_t routeHeapCap = 0;

    bool operator==(const EvaluatorBufferCapacities& rhs) const;
    bool operator!=(const EvaluatorBufferCapacities& rhs) const { return !(*this == rhs); }
};

class QuestGuidanceEvaluator {
public:
    void prepare(const MapGraph& graph, const QuestGuidanceDb& db, size_t maxNpcCapacity = 128);

    // Steady-state cached evaluation: strictly zero heap allocations once
    // prepared (or after the first warmup call when sizes stay within capacity).
    void evaluateCached(
        const MapGraph& graph,
        const QuestGuidanceDb& db,
        const QuestEvalContext& ctx,
        const QuestEvalOptions& options,
        const PrimaryQuestSelector& primary,
        const MapNpcSnapshot* npcs,
        size_t npcCount);

    bool isEnabled() const { return enabled_; }
    const std::vector<NpcOverheadMarker>& npcMarkers() const { return npcMarkers_; }
    const std::vector<QuestEvalResult>& questStates() const { return questStates_; }
    const PrimaryGuidanceState& primaryState() const { return primaryState_; }

    OverheadMarkerKind markerForObjectId(int objectId) const;
    WorldmapGuidanceTarget worldmapTarget() const;
    int recommendedElevatorLevel(int elevatorId) const;

    // Diagnostics for INV-4 / Vanilla subset tests.
    int evaluatedRpuOnlyQuestCount() const { return evaluatedRpuOnlyCount_; }
    int vanillaOutOfBoundsCount() const { return vanillaOobCount_; }

    EvaluatorBufferCapacities getBufferCapacities() const;

private:
    bool isVanillaAnchorAllowed(int mapId, int scriptIndex) const;
    int findBestMatchingNpc(
        const MapNpcSnapshot* npcs,
        size_t npcCount,
        int curMap,
        int anchorMap,
        int anchorElev,
        int anchorScript,
        int anchorPid,
        int anchorTile) const;

    bool enabled_ = false;
    int evaluatedRpuOnlyCount_ = 0;
    int vanillaOobCount_ = 0;

    std::vector<NpcOverheadMarker> npcMarkers_;
    std::vector<QuestEvalResult> questStates_;
    std::vector<OverheadMarkerKind> scratchNpcBest_;
    std::vector<int> scratchNpcQuest_;
    RouteScratch routeScratch_;
    PrimaryGuidanceState primaryState_;
};

} // namespace fallout

#endif /* FALLOUT_QUEST_GUIDANCE_LOGIC_H_ */
