# 四期「魔兽 + 老滚 5 式真实任务追踪与跨图导航系统」正式工程规格书（SPEC）

> **所属轨道**：Track B（`feat/quest-guidance`，独立 worktree `../fallout2-handheld-quest`）
> **前置必读契约**：[PARALLEL_TRACKS_CONTRACT.md](../PARALLEL_TRACKS_CONTRACT.md)
> **实证调研依据**：[RESEARCH.md](RESEARCH.md)（已覆盖 HF 1.6.2D 32 层 VFS、168/168 `.map` 全量解析、1,520 `.int` 字节码审计与 Vanilla 对比）
> **兼容范围（明确收敛）**：**仅支持 HF 1.6.2D（RPU 2.4.34 整合包）与原版《辐射 2》（Vanilla）**；其他总转换 Mod（如 Sonora / FO1in2 / Nevada 等）暂不做适配，统一由启动指纹门禁静默熔断。
> **存档兼容性**：**100% 零侵入原版 `SAVE.DAT`**，延续 `SLOTxx/handheld_meta.ini` 侧车模型，与 PC 端双向传档完全互通。

---

## 一、总体架构（三层解耦 + 分片编译）

严禁在 C++ 运行时反编译或试跑 `.int` 脚本。全系统分为三层：

```text
┌────────────────────────────────────────────────────────────────────────────┐
│ 1. 离线构建与分片编译层 (tools/build_quest_guidance_db.py)                 │
│  • 扫描目标 HF 1.6.2D 目录（--game-dir，严禁硬编码本机路径）               │
│  • 解析 168 张 .map + elevator.cc(0..23) + mods/elevators.ini(24..28)      │
│    + 脚本补边表 -> 生成紧凑静态拓扑图 map_portals.dat + 100% 可达性证明    │
│  • 过程级扫描 .int (talk_p_proc / Node* 过滤 destroy 宏) 辅助产出初稿      │
│  • 编译合并 tools/quest_db_src/*.ini 区域分片 -> quest_guidance.ini        │
└────────────────────────────────────┬───────────────────────────────────────┘
                                     ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ 2. 内置只读资产层 (engine/files/ce.dat/quests/)                            │
│  • map_portals.dat      : 静态有向门户图 + mapToCity 查表 + 电梯按钮路由   │
│  • quest_guidance.ini   : 纯 ASCII 声明式任务规则 (HF 1.6.2D + 原版单库)   │
└────────────────────────────────────┬───────────────────────────────────────┘
                                     ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ 3. C++ 运行时引导内核 + 极薄 UI 挂钩层                                     │
│  • engine/src/quest_guidance_logic.{h,cc} : 无 SDL/引擎依赖纯逻辑核        │
│    (条件表达式编译器/求值器、MapGraph BFS 路由器、单 NPC 多任务状态聚合器) │
│  • engine/src/quest_guidance.{h,cc}       : 引擎绑定、双 Profile 指纹门禁、│
│    只读 LVAR/MVAR 探针、objectId 安全缓存与世界/地图渲染函数               │
│  • 5 处薄挂钩 (// [QUEST_GUIDANCE_HOOK]): map_hints / exploration_ux /     │
│    mui_elevator / mui_worldmap / mui_pipboy / mui_preferences              │
└────────────────────────────────────────────────────────────────────────────┘
```

---

## 二、硬性工程红线（Invariants）

所有实现 Agent 必须严格遵守，独立 Review 逐条核验：

1. **渲染期绝对只读（Render-Pass Read-Only）**：
   - `questGuidanceDrawWorldOverlay`、`questGuidanceAppendMapMarkers`、`questGuidanceDrawMapOverlay`、`questGuidanceGetPrimaryWorldmapTarget`、`questGuidanceGetRecommendedElevatorLevel` 均运行在 MUI `build()` 渲染栈内，严禁修改任何世界对象、背包、脚本、`gMapLocalVars` 或触发弹窗。
2. **严禁调用 `scriptGetLocalVar()`**：
   - `engine/src/scripts.cc:3320-3358` 的 `scriptGetLocalVar()` 会在未初始化时调用 `_scr_find_str_run_info()` 与 `mapAllocLocalVars()` 改变地图存档内存。必须使用专用只读探针 `questPeekObjectLvar()`（仅边界校验只读 `gMapLocalVars[offset + idx]`，未初始化时返回 `false` 且零内存写入）。
3. **严禁跨帧缓存裸 `Object*`**：
   - 脚本可随时调用 `destroy_object` 释放实体。所有 200ms 缓存仅记录 **`int objectId`**（及 `tile` / `elevation` 快照），渲染帧通过轻量查表或当帧对象匹配校验有效性，杜绝 UAF 崩溃。
4. **单库双兼容 + 非 FO2 静默熔断（Fail-Closed）**：
   - 仅支持 `GameProfile::Fo2Hf162dRpu` 与 `GameProfile::Fo2Vanilla`；任何不符合锚点的总转换 Mod 自动返回 `GameProfile::Unsupported` 并完全静默（零 `!`/`?`、零罗盘、零报错）。
5. **契约白名单与号段隔离**：
   - `ce.msg` 严格仅使用 **`1900..1949`**（简 `gb18030` / 繁 `cp950` 零 `0x7D` 冲突 / 英 `cp1252` 三语严格对齐，`MiSans-Medium.ttf` 0 缺字）；
   - 不触碰 Track A 独占 UI 文件；5 个共享文件内改动全部包裹在 `// [QUEST_GUIDANCE_HOOK:BEGIN]` / `// [QUEST_GUIDANCE_HOOK:END]` 注释内。
6. **保守 `!` 铁律（宁少勿错）**：
   - 凡触发前置过于曲折或易误导的隐藏支线，省略 `giver_cond`（接取前不画 `!`），仅在接取后激活阶段追踪与交付 `?`。

---

## 三、双 Profile 游戏指纹识别规格

在 `questGuidanceOnGameLoaded()` / 首次 `questGuidanceUpdateFrame()` 执行一次只读指纹检测（每次读档或新游戏重置重检）：

```cpp
enum class QuestGuidanceProfile : uint8_t {
    Unsupported = 0,   // 其他 Mod / 总转换 -> 静默熔断，不启用内置引导库
    Fo2Vanilla = 1,    // 原版《辐射 2》（151 地图 / 1303 脚本 / 110 quests.txt）
    Fo2Hf162dRpu = 2,  // HF 1.6.2D / RPU 2.4.34（173 地图 / 1566 脚本 / 157 quests.txt）
};
```

**判定锚点（全部满足才放行，任一不符即 `Unsupported`）**：
1. `gGameGlobalVarsLength >= 790 && gGameGlobalVarsLength <= 820`（原版与 HF 1.6.2D 均为 `796`）；
2. `maps.txt` 核心地图名核对（忽略大小写）：
   - `wmMapIdxToName(MAP_ARROYO_VILLAGE)` == `"arvillag"`
   - `wmMapIdxToName(MAP_KLAMATH_1)` == `"kladwtwn"`
   - `wmMapIdxToName(MAP_DEN_ENTRANCE)` == `"denbus1"`
3. `scripts.lst` 0-based 核心脚本名核对（`scriptsGetFileName`）：
   - index `10` == `"ahelder.int"`
   - index `76` == `"kcardin.int"`
4. **区分 `Fo2Hf162dRpu` vs `Fo2Vanilla`**：
   - 若 `wmMapMaxCount() >= 170` 且 `scriptsGetListLength() >= 1500` → `Fo2Hf162dRpu`；
   - 否则若 `wmMapMaxCount() >= 150` 且 `scriptsGetListLength() >= 1300` → `Fo2Vanilla`（运行时自动跳过所有 `rpu_only=1` 的任务与门户边，并对 `map_id >= wmMapMaxCount()` 或 `script_index >= scriptsGetListLength()` 做二次越界防护）。

---

## 四、离线构建工具与数据文件格式规范

### 4.1 离线构建器（`tools/build_quest_guidance_db.py`）

命令行接口（所有外部路径通过 CLI 传入，源码内零绝对路径）：
```powershell
# 1. 导出静态地图拓扑 + 过程级 157 任务初稿 + 可达性审计报告（输出到指定工作目录）
python tools/build_quest_guidance_db.py --game-dir "<HF 1.6.2D 目录>" --dump-draft "<输出目录>"

# 2. 编译静态拓扑 + 校验并合并 tools/quest_db_src/*.ini -> engine/files/ce.dat/quests/
python tools/build_quest_guidance_db.py --game-dir "<HF 1.6.2D 目录>" --build

# 3. 仅校验仓库内已生成的 engine/files/ce.dat/quests/ 格式与自洽性（无需游戏资产，供 CI/verify_release 调用）
python tools/build_quest_guidance_db.py --verify-bundled
```

**关键二进制解析规则（已源码实证，严禁违背）**：
- `.map` 文件全部字段为 **Big-Endian 32 位整型**；
- `scriptLoadAll` 的 16 槽扩展块（extent）读取 `sp.built_tile`/`sp.radius` 或 `tm.time` 时，**必须按 `(sid >> 24) & 0xFF` 判定类型**（不可按外层循环 `stype`，否则尾部填充槽会错位）；
- **楼梯与上下梯子同图规则**（`proto_instance.cc:1679, 1713, 1747`）：**`destinationMap <= 0`（含 `0` 与 `-1`）表示同地图换楼层**，严禁当成 `MAP_RND_DESERT_1 (0)`；
- **电梯双来源**：合并 `elevator.cc` 默认 24 部（`0..23`）与 `mods/elevators.ini` 自定义 5 部（`24..28`，必须执行 `Image` 字段向源电梯复制按钮数量 `ButtonCount` 的继承逻辑，如 `[24]/[25]` 继承 `Image=0` 的 4 层）；同时识别 `SCENERY_TYPE_ELEVATOR` 实体与 `zselev01.int` / `zselev02.int` 空间脚本电梯（锚定所在 tile）；
- **脚本补边源文件**：`tools/quest_db_src/00_script_portals.ini` 显式维护 7 个非空孤岛入口边与 8 个无大地图出口回程边（如摩多克水井/旱厕、鬼农场密道地毯、油轮、RPU 潜艇小船、新里诺垂直鸟、EPA/修道院/部落脚本传送边），与自动扫描边合并后强制断言 **204 个剧情节点 100% 可达（0 非空孤岛）**。

### 4.2 静态地图拓扑格式（`engine/files/ce.dat/quests/map_portals.dat`）

采用纯 ASCII 紧凑行文本（体积约 `25 KB`，易 diff、易审阅、零字节序问题、`< 2 ms` 解析）：

```ini
# MapPortals v1
# M <map_id> <city_id> <rpu_only:0|1>
M 4 0 0
M 9 2 0
M 12 23 0
M 170 19 1

# E <from_map> <from_elev> <to_map(-1=WM)> <to_elev> <kind:0..6> <tile> <pid> <elev_id> <elev_lvl> <rpu_only> [cond_expr]
# kind: 0=ExitGrid, 1=Stairs, 2=LadderUp, 3=LadderDown, 4=Elevator, 5=ScriptPortal, 6=WorldmapExit
E 9 0 -1 0 6 24510 0 -1 -1 0
E 12 0 12 1 3 20879 33554791 -1 -1 0
E 12 1 12 2 4 15654 33555300 13 1 0 gvar(240)>=1
```

- `M` 记录提供全量 `mapToCity[map_id]`（补齐 `wmMatchAreaContainingMapIdx` 无法映射地下室/洞穴的缺口）；
- `E` 记录支持可选的尾部条件表达式 `cond_expr`（未满足时 BFS 仍可探索但附加高惩罚权值 `+100`，优先走已解锁路线；若唯一路径受阻则向 UI 报告 `portalBlocked=true`）。

### 4.3 声明式任务规则分片与 Schema（`tools/quest_db_src/*.ini` → `quest_guidance.ini`）

为支持 Wave 4 多 Agent 零冲突并行精校，源文件按地区分片存放在 `tools/quest_db_src/`：
- `00_script_portals.ini`（脚本补边）
- `01_ch1_5_early.ini`（前五章 48 任务：阿罗由 5、丹恩城 13、克拉马斯 7、摩多克+鬼农场 10、掩体市 13）
- `02_mid_west.ini`（蜥蜴城 7、破碎丘 7、瑞丁 6、15/13 号避难所 6 = 26 任务）
- `03_reno_ncr.ini`（新里诺 16、NCR 14 = 30 任务）
- `04_sf_navarro.ini`（三番市 24、那瓦罗 3 = 27 任务）
- `05_rpu_expansions.ini`（RPU 扩展区：修道院 9、暗影部落 9、EPA 8 = 26 任务，统一 `rpu_only=1`）

**单条任务 Schema（纯 ASCII，不混入中文长文案，显示名自动复用 `quests.msg` / `map.msg`）**：

```ini
[Quest.KlamathSmiley]
; 用 (location_msg, gvar, display_val, completed_val) 关联 gQuestDescriptions，避免 Vanilla/RPU 行号漂移
location_msg=1502             ; map.msg 城市名 ID (1502=克拉马斯)
gvar=197                      ; GVAR_SMILEY_STATUS
display_val=1
completed_val=3
rpu_only=0                    ; 0=原版+HF162D通用 | 1=仅HF162D/RPU
town_enemy_gvar=68            ; 可选：城镇敌对 GVAR (GVAR_ENEMY_KLAMATH)，非0时全城隐藏!/?
hostile_lvar=5                ; 可选：发包/交包 NPC 的个体敌对 LVAR 索引，非0时隐藏

; --- 生命周期条件（支持位掩码、|、!、括号）---
; completed_cond 默认 gvar(gvar)>=completed_val，可覆盖
failed_cond=gvar(205)!=0      ; 可选：失败/互斥锁死态（如 GVAR_ENEMY_SMILEY!=0），命中即彻底隐藏

; --- 发包人 [!]（保守策略：复杂隐藏任务省略 giver_cond 即不显示发包!）---
giver_map=9                   ; MAP_KLAMATH_1 (0-based 校验自 maps.txt)
giver_elev=0
giver_script=76               ; kcardin.int (0-based 校验自 scripts.lst)
giver_pid=16777269            ; 可选精确原型校验，避免同脚本多实例误挂
giver_tile=18492              ; 兜底锚点
giver_cond=gvar(197)==0 & stat(4)>=4 & lvar(5)==0

; --- 老滚 5 式分阶段追踪（运行时从高 stage 向低 stage 匹配首个为真的阶段）---
stage1_cond=gvar(197)==1
stage1_mode=exact             ; exact | multi_target | radius
stage1_city=23                ; CITY_KLAMATH_TOXIC_CAVES (校验自 city.txt)
stage1_map=12                 ; MAP_KLAMATH_TOXICCAVES
stage1_elev=1
stage1_script=83              ; kcsmiley.int (以 scripts.lst 实测值为准)
stage1_tile=16890
stage1_radius=0               ; 仅 stageN_mode=radius 时使用（六角格半径，如 12）
stage1_turnin_map=9           ; 可选：进行中状态显示暗银 [?] 的交包人
stage1_turnin_elev=0
stage1_turnin_script=76
stage1_turnin_tile=18492
stage1_ready_to_turnin=0      ; 0=暗银[?] 进行中 | 1=亮金脉冲[?] 可交付

stage2_cond=gvar(197)==2
stage2_mode=exact
stage2_city=2                 ; CITY_KLAMATH
stage2_map=9
stage2_elev=0
stage2_script=76
stage2_tile=18492
stage2_ready_to_turnin=1
```

### 4.4 升级版条件表达式微语言规范（`quest_guidance_logic.{h,cc}`）

加载时一次性编译为扁平 `std::vector<ExprNode>`，运行时零字符串解析、零堆分配：

- **布尔运算与优先级**：`()` > `!`（非） > `&`（与） > `|`（或）
- **支持原子谓词**：
  - 比较类（`op ∈ ==, !=, >=, <=, >, <`）：
    - `gvar(N) op V`、`mvar(N) op V`、`lvar(N) op V`（`lvar` 未初始化时按 `0` 处理且零副作用）
    - `stat(ST) op V`、`skill(SK) op V`、`item(PID) op K`（递归主角背包内容器）、`perk(PK) op R`
    - `level op V`、`karma op V`、`time_hour op V`、`area_known(A) op V`
  - **位掩码类**（覆盖 125 个位域 GVAR，掩码支持十进制与 `0x` 十六进制）：
    - `gvar_bit(N, MASK)` / `gvar_nbit(N, MASK)`
    - `mvar_bit(N, MASK)` / `mvar_nbit(N, MASK)`
    - `lvar_bit(N, MASK)` / `lvar_nbit(N, MASK)`
  - 位置类：`map_is(M)`、`elev_is(E)`

---

## 五、C++ 运行时接口与薄挂钩规格

### 5.1 核心 API（`engine/src/quest_guidance.h`）

```cpp
namespace fallout {

enum class OverheadMarkerKind : uint8_t {
    None = 0,
    InProgressSilverQuestion = 1, // 暗银 [?]（仅 quest_overhead_markers == 2）
    TrackedTargetDiamond = 2,     // 主追踪目标 [◆]
    AvailableAmberExclaim = 3,    // 可接任务亮琥珀 [!]
    TurnInGoldQuestion = 4,       // 可交付亮金脉冲 [?]
    TrackedTurnInGold = 5,        // 主追踪 + 可交付（合并菱形底座 + 亮金 [?]）
};

struct WorldmapGuidanceTarget {
    bool valid = false;
    int targetCity = -1;     // city.txt Area ID
    bool cityKnown = false;  // wmAreaIsKnown(targetCity) -> false 时启用防剧透提示
    int locationMsgId = 0;
};

// 生命周期（仅主循环 / 非渲染期调用）
void questGuidanceInit();
void questGuidanceReset();
void questGuidanceOnGameLoaded();
void questGuidanceUpdateFrame(); // 200ms 节流求值 + 切图/换层/切追踪重算 BFS + objectId 刷新

// 只读状态查询（可在 MUI build() 渲染期安全调用）
QuestGuidanceProfile questGuidanceGetActiveProfile();
bool questGuidanceIsEnabled();
int questGuidanceGetRecommendedElevatorLevel(int elevatorId);
WorldmapGuidanceTarget questGuidanceGetPrimaryWorldmapTarget();

// 四端渲染函数（严格只读、零堆分配热路径）
void questGuidanceDrawWorldOverlay(MuiContext& ui); // 挂入 map_hints.cc
void questGuidanceAppendMapMarkers(int elevation, std::vector<RichMapMarker>* outMarkers); // 挂入 exploration_ux.cc
void questGuidanceDrawMapOverlay(MuiContext& ui, float centerX, float centerY, float cxTile, float cyTile, float pxPerTile, float clipRadiusOrW, float clipH, bool isMinimap); // 小地图/自动地图绘制 radius 搜索圈与高优图标

} // namespace fallout
```

### 5.2 主追踪任务与 `quest_tracker` 联动

- 延续 `quest_tracker` 的 `pinnedKeys_`（上限 3 条，持久化于 `SLOTxx/handheld_meta.ini`），零改动 `SAVE.DAT`：
  - 新增 `bool questTrackerPromotePrimaryPin(int questKey)`（位于 `quest_tracker.{h,cc}`）：将指定任务置顶到 `pinnedKeys_[0]`（若尚未置顶且未满 3 条则插入 `[0]`；若已满 3 条则替换 `[0]` 或移至队首）。
  - **`pinnedKeys_[0]` 即为唯一「主追踪任务（Active Waypoint）」**，驱动世界 `◆`、门户接力、电梯目标楼层高亮、边缘罗盘与大地图主航向；`pinnedKeys_[1..2]` 保持次级关注星标。
- `quest_guidance` 通过 `(locationMsgId, gvar, displayThreshold, completedThreshold)` 匹配 `pinnedKeys_[0]` 对应的活跃任务条目（无主追踪时仍正常显示全部 NPC 头顶 `!`/`?`，不显示世界罗盘）。

### 5.3 单 NPC 多任务聚合与 5.5" / 4:3 / 平板避让协议

1. **单 NPC 唯一头顶徽标裁决优先级**：
   `TrackedTurnInGold` > `TurnInGoldQuestion` > `AvailableAmberExclaim` > `TrackedTargetDiamond` > `InProgressSilverQuestion`。
2. **头顶绘制尺寸与浮动台词避让**：
   - 徽标物理高度恒定 **`18 dp`**，坐标源自 `muiObjectRect(obj, &objRect)`（与 `combat_tactics.cc:2097` 一致）；
   - 进战（`isInCombat()`）或模态界面开启时瞬间全部隐藏；
   - 通过 `textObjectsGetCount()` + `textObjectGetView()` 检测同格或 1 格内 `aboveTile == true` 的浮动台词，存在时自动将 `!`/`?` 透明度平滑降至 `35%` 并微抬避让；
   - 颜色全部从 `muiTheme()` / `muiSkinPalette()` 语义色读取，呼吸脉冲尊重 `muiReduceMotion()`。
3. **屏幕外边缘方位标**：
   - 仅为主追踪目标（或其下一跳门户）绘制，沿 `ui.safeRect()` 内缩并动态避让 `touchHudGetElementRect(...)` 全部活跃 HUD 控件（自动兼容 `4:3 640×480`、5.5" 掌机与 Track A 新版三端 HUD），显示 `16 dp` 旋转尖角 + 距离 + 精简下一跳提示（如 `◆ 18m` / `◆ 电梯 3层`）。
4. **电梯面板高亮（`elevator.cc` + `mui_elevator.cc`）**：
   - `MuiElevatorView` 增加 `int recommendedLevel = -1;`；`elevator.cc` 呼出 `muiElevatorRun` 前调用 `questGuidanceGetRecommendedElevatorLevel(elevator)` 赋值；`ElevatorScreen::build` 在对应按钮旁绘制琥珀金 `◆` 标记。

### 5.4 `ce.msg` 词条分配（独占号段 `1900..1949`）

三语（`english` / `chinese` / `cht`）严格一一对齐：

| ID | 英文参考 | 简体中文参考 | 用途 |
| :-: | :--- | :--- | :--- |
| `1900` | `Quest Overhead Markers` | `任务头顶标记 (!/?)` | 控制中心开关标题 |
| `1901` | `Off` | `关闭` | 档位 0 |
| `1902` | `Available & Turn-In` | `仅可接与可交` | 档位 1 |
| `1903` | `All (with In-Progress)` | `全部显示（含进行中）` | 档位 2 |
| `1904` | `Quest Waypoint & Compass` | `任务跨图导航与罗盘` | 控制中心开关标题 |
| `1905` | `Auto-Track New Quest` | `自动设新任务为主追踪` | 控制中心开关标题 |
| `1906` | `Set Active` | `设为主追踪` | Pip-Boy 任务卡主追踪按钮 |
| `1907` | `Active Waypoint` | `主追踪` | Pip-Boy 主追踪徽章 |
| `1908` | `Exit Area -> %s` | `离开区域 → %s` | 跨城出城路标 |
| `1909` | `Go to: %s` | `前往：%s` | 同城跨图/楼梯路标 |
| `1910` | `Elevator -> Level %d` | `乘电梯 → 第 %d 层` | 电梯门户路标 |
| `1911` | `Entered Quest Search Area` | `已进入任务调查区域` | `radius` 模式轻提示 |
| `1912` | `Location Unknown - Investigate Clues` | `目标位置未知，请先调查线索` | 未发现城市防剧透提示 |
| `1913` | `%d targets remaining` | `剩余 %d 个目标` | `multi_target` 清剿计数 |
| `1914` | `Path Locked - Check Prerequisites` | `通道受阻，请先解锁前置条件` | 条件门户未解锁提示 |
| `1915` | `Quest Guidance` | `任务指引` | 设置分组标题 |
| `1916..1949` | 预留扩展 | 预留扩展 | 后续微调预留，绝不越界至 `>=1950` |

---

## 六、自动化内存 Benchmark 与量化验收门禁

本系统的完整测试与量化验收规范见权威文档 **[BENCHMARK.md](BENCHMARK.md)**（涵盖 **Tier 1 纯内存全量 Benchmark**、**Tier 2 真实引擎 WSLg 无头内存注入 Benchmark**、**Tier 3 离线静态门禁** 以及 **`M1..M10` 十项量化评分卡**），实现**零手动逐个跑图测试**：

1. **Tier 1 纯内存全量 Benchmark（`engine/tests/quest_guidance_benchmark.cc` + `engine/tests/quest_guidance_scenarios.ini`，`< 1 秒`）**：
   - 加载真实 `map_portals.dat` 与 `quest_guidance.ini`，自动执行 B1（157 任务全生命周期 + `IQ=2` 防假叹号 + 敌对/死亡/失败态 + 物品动态变金 `?`）、B2（~50,000 全对全跨图路由矩阵 + `< 0.05 ms` BFS + 稳态 0 堆分配）、B3（10+ 声明式黄金场景卡含原版跳过 RPU 与非 FO2 熔断）及 B4（2,000 轮随机 Fuzz 不变量测试）。
2. **Tier 2 真实引擎无头内存注入 Benchmark（`dev_autotest.cc` `handheld_quest_guidance_bench`，WSLg `ASan+UBSan`，`~15 秒`）**：
   - 直接内存瞬移与状态注入，自动校验真实 `gMapLocalVars` 0 字节副作用、真实 `.map` 活体实体 100% 绑定、销毁目标 0 UAF、`SAVE.DAT` 0 污染，以及 `1920×1080` 与 `640×480` 下边缘罗盘与 HUD 矩形交集面积 `== 0`，并自动落盘关键截图。
3. **Tier 3 离线构建与发布门禁（`tools/build_quest_guidance_db.py --verify-bundled` + `tools/verify_release.py`）**：
   - 全量校验 `map_id`/`city_id`/`script_index`/`pid`/`gvar`/`tile` 合法性、原版子集兼容性、全任务阶段 BFS 0 孤岛，以及 `ce.msg` `1900..1949` 三语对齐、0 Big5 `0x7D` 冲突与 `MiSans-Medium.ttf` 0 缺字。
