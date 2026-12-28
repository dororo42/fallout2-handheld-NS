# 《辐射 2》掌机版（HF 1.6.2D）真实任务指引与跨图导航系统工程实施方案

> **定位**：面向 `fallout2-handheld`（HF 1.6.2D 掌机定制版）的现代化任务引导子系统（**Quest Guidance & Multi-Hop Navigation System**）
> **交互对标**：《魔兽世界》NPC 头顶动态状态标（`!` 可接 / 灰 `?` 进行中 / 金 `?` 可交付） + 《上古卷轴 5》跨区域/跨楼层门户接力追踪（同图指目标、异图指门户、跨城指大地图信标）
> **存档兼容性**：**100% 零侵入原版 `SAVE.DAT`**，与 PC 端 HF 1.6.2D / RPU 双向扫码传档完全互通。

---

## 一、底层边界核查结论（代码实证）

在制定本方案前，已对 `engine/src/scripts.{h,cc}`、`map.{h,cc}`、`elevator.{h,cc}`、`pipboy.cc` 与 `exploration_ux.cc` 完成源码级核查，锁定三项关键工程事实（避免直接踩入底层内存破坏陷阱）：

1. **`scriptGetLocalVar()` 在渲染帧并非纯只读（关键防坑点）**：
   * `engine/src/scripts.cc:3294` 中的 `scriptGetLocalVar(sid, var, value)` 在遇到 `script->localVarsCount == 0` 或 `localVarsOffset == -1` 时，会**隐式触发 `_scr_find_str_run_info()` 和 `mapAllocLocalVars()` 动态扩容 `gMapLocalVars` 数组**，直接改变地图存档结构并违反渲染期只读红线！
   * **架构对策**：必须编写专用的**零副作用只读探针 `questPeekObjectLvar(const Object* obj, int varIdx, int* outVal)`**——仅当 `scriptGetScript(obj->sid, &scr) == 0 && scr->localVarsOffset >= 0 && varIdx >= 0 && varIdx < scr->localVarsCount && (scr->localVarsOffset + varIdx) < gMapLocalVarsLength` 时直接读取 `gMapLocalVars[scr->localVarsOffset + varIdx]`，否则安全返回 `false`，绝不分配任何内存或唤醒解释器。同理，`MVAR` 直接边界检查只读访问 `gMapGlobalVars[varIdx]`（`< gMapGlobalVarsLength`）。
2. **电梯跨层/跨图路由表可直接提取与复用**：
   * `engine/src/elevator.cc:132` 的 `gElevatorDescriptions[ELEVATORS_MAX][ELEVATOR_LEVEL_MAX]`（及 Sfall `elevators.ini` 覆盖项）完整存储了全游戏 24+ 部电梯每个楼层按钮对应的 `{Map, elevation, tile}`（如克拉马斯毒洞电梯 `ELEVATOR_KLAMATH_TOXIC_CAVES`、掩体市避难所 `ELEVATOR_VAULT_CITY`、军事基地、塞拉基地、纳瓦罗等），无需猜测即可拼入全游戏静态连通有向图。
3. **跨图实体隔离限制**：
   * 引擎内存中仅驻留当前加载 `.map` 的 `Object*` 链表。因此**当前同图目标**在运行时通过 `(script_index / pid / fallback_tile)` 动态绑定实时 `Object*`（NPC 走动时箭头实时跟随）；**未加载的异图目标**统一通过静态预编译的 `MapGraph`（地图+楼层有向连通图）路由至当前地图的出口格、楼梯、梯子、电梯门或脚本传送物件。

---

## 二、总体系统架构（三层解耦模型）

严禁在 C++ 运行时反编译或试跑 `.int` 对话脚本。系统划分为 **离线静态构建层 → 外置声明式数据库层 → C++ 运行时导航与渲染层**：

```text
┌─────────────────────────────────────────────────────────────────────────┐
│ 第一层：Python 离线资产挖掘管线 (tools/build_quest_guidance_db.py)      │
│  • 解析 master.dat + HF 1.6.2D 33 层活跃 Mod 的 quest.txt / maps.txt    │
│  • 扫描全部 .map 的 ExitGrid / 楼梯 / 梯子 + elevator.cc 生成连通有向图 │
│  • 反汇编 .int 字节码中的 set_global_var / obj_is_carrying_obj_pid，    │
│    交叉匹配 .map 实例生成 70%+ 任务起止 NPC 初稿                        │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ 第二层：外置声明式任务引导包 (files/ce.dat/quests/quest_guidance.ini)   │
│  • [PortalEdges]：全游戏 (Map, Elev) 跨图/跨层有向边 + 脚本暗门补充边   │
│  • [Quest.<id>]：任务前置条件表达式、发包人 (!)、多阶段追踪目标、       │
│                  交包人 (?) 与交付物品条件、反剧透粒度 (精确 / 区域圈)  │
│  • 支持外部目录 releases/handheld_overlay/ 热覆盖，无需重编 APK 即可调表│
└───────────────────────────────────┬─────────────────────────────────────┘
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│ 第三层：C++ 引擎运行时引导引擎 (engine/src/quest_guidance.{h,cc})       │
│  • ConditionEvaluator：200ms 节流零副作用求值 (GVAR/MVAR/LVAR/属性/物品)│
│  • OverheadMarkerCache：当前地图活体 NPC 头顶 ! / 灰 ? / 金 ? 状态缓存  │
│  • MultiHopRouter：基于 BFS 计算当前 (Map,Elev) 到追踪目标的下一跳门户  │
│  • 四端渲染输出：NPC 头顶矢量标 | 地面/门户信标与边缘罗盘 | 小地图 | 大地图│
└─────────────────────────────────────────────────────────────────────────┘
```

---

## 三、核心数据结构与声明式配置规范

### 3.1 零副作用条件表达式微语言（消除“假叹号”）

为彻底解决《辐射 2》因智力、口才、声望、时间或局部变量不满足而产生“头顶有 `!` 跑过去却接不到任务”的痛点，每个发包 `!`、阶段切换和交付 `?` 均支持一行轻量布尔合取式（所有原子条件均为 $O(1)$ 内存读取）：

| 原子谓词语法 | 含义与引擎只读数据源 | 典型应用场景 |
| :--- | :--- | :--- |
| `gvar(N)==V` / `>=` / `<` / `!=` | 读取 `gGameGlobalVars[N]` | 前置任务已完成、目标帮派未覆灭、主线进度门禁 |
| `mvar(N)==V` | 只读边界访问当前地图 `gMapGlobalVars[N]` | 当前城镇警报未拉响、本地建筑机关状态 |
| `lvar(N)==V` | 调用零副作用 `questPeekObjectLvar(npc, N)` | NPC 敌对位 `LVAR_Hostile == 0`、尚未首次拒绝玩家 |
| `stat(ST)>=V` / `<V` | 读取 `critterGetStat(gDude, ST)` | **智力门禁**（常规任务配 `stat(4)>=4`，弱智专属任务配 `stat(4)<4`）、魅力门禁 |
| `skill(SK)>=V` | 读取 `skillGetValue(gDude, SK)` | 高科学/维修隐藏任务开启条件 |
| `item(PID)>=K` | 读取 `objectGetCarriedQuantityByProtoId(gDude, PID)` | **收集类任务可交付金 `?` 判定**（如背包持有零件/伊甸园创造器/解药） |
| `level>=V` / `karma>=V` | 读取等级与业报 | 赏金任务、游骑兵/奴隶贩子阵营声望门禁 |
| `alive` & `non_hostile` | 默认强制内置（无需手写） | `!critterIsDead(npc)` 且 `combat.team != hostile`；一旦开战或死亡瞬间隐藏 `!`/`?` |

> **防误报铁律（Conservative `!` Policy）**：对于触发逻辑极度扭曲（例如必须先按特定顺序和三个路人甲闲聊某句暗号才解锁）的隐藏支线，省略 `giver_cond`（即**不显示发包前 `!`**），仅在玩家实际接取任务（`GVAR >= displayThreshold`）后激活老滚 5 式阶段追踪与交任务 `?`。宁少勿错，绝不制造假阳性。

### 3.2 任务与门户配置 Schema（`quest_guidance.ini`）

采用纯 ASCII 键名 + 整数 ID 引用（不混入多语言长文本，任务名直接复用 `quests.msg` 与 `map.msg`，天然兼容简/繁/英三语）：

```ini
; ==================== 1. 脚本暗门/绳索/井盖补充传送边 ====================
; 自动提取器已生成常规 ExitGrid、楼梯与电梯边于 map_portals.dat；
; 此处仅补充脚本 move_to / load_map 触发的特殊通道。
[Portal.ArroyoTempleDoor]
from_map=127          ; MAP_ARROYO_TEMPLE
from_elev=0
via_tile=19908        ; 炸药炸开的石门格
via_pid=33555331
to_map=126            ; MAP_ARROYO_CAVES
to_elev=0

[Portal.KlamathRatManhole]
from_map=10           ; MAP_KLAMATH_MALL
from_elev=0
via_tile=15692        ; 钻入捕鼠地下区的井盖/梯子
to_map=13             ; MAP_KLAMATH_RATCAVES
to_elev=0

; ==================== 2. 任务全生命周期定义示例 ====================
; 示例：克拉马斯「营救斯迈利 (Rescue Smiley the Trapper)」
[Quest.KlamathSmiley]
quest_txt_idx=6               ; 对应 data/quest.txt 条目索引（自动继承名称与城市）
gvar=197                      ; GVAR_SMILEY_STATUS
display_val=1
complete_val=3

; --- 魔兽式头顶 [!] 发包人定义 ---
giver_map=9                   ; MAP_KLAMATH_1 (Downtown)
giver_elev=0
giver_script=184              ; Ardin Buckner (巴克纳太太脚本 ID)
giver_pid=16777269
giver_tile=18492              ; 未加载地图时的静态兜底坐标
giver_cond=gvar(197)==0 & stat(4)>=4

; --- 老滚5式分阶段追踪目标 ---
; Stage 1: 已接任务但尚未在毒洞找到斯迈利 -> 指引前往毒蜥蜴洞地下室找斯迈利
stage1_cond=gvar(197)==1
stage1_mode=exact             ; exact=精确锁定实体 | radius=反剧透线索圈
stage1_city=1                 ; CITY_KLAMATH / Toxic Caves 对应大地图区域 ID
stage1_map=14                 ; MAP_KLAMATH_TOXICCAVES
stage1_elev=1
stage1_script=191             ; Smiley 脚本 ID
stage1_tile=16890
stage1_turnin_preview=0       ; 此时巴克纳太太头顶显示灰色 [?]（进行中）

; Stage 2: 斯迈利已救出跟随/回城 (GVAR==2) -> 指引回克拉马斯找巴克纳太太交任务
stage2_cond=gvar(197)==2
stage2_mode=exact
stage2_city=1
stage2_map=9
stage2_elev=0
stage2_script=184
stage2_tile=18492
stage2_ready_to_turnin=1      ; 此时巴克纳太太头顶切换为亮金色脉冲 [?]（可交付！）
```

### 3.3 反剧透双粒度追踪模式（`TargetGranularity`）

针对 CRPG 推理、寻物与潜入任务，在引擎层原生支持两种目标渲染粒度：
1. **`exact`（精确锁定模式）**：适用于找明确联系人、清剿指定头目、操作已知机器。同图时直接锁定目标 `Object*` 绘制悬浮追踪菱形，小地图标精确靶点。
2. **`radius`（反剧透线索区域模式）**：适用于“调查理查德·赖特死因”“寻找失踪的商队线索”等开放调查任务。配置 `stage_tile` + `stage_radius=12`（六角格半径）：
   * **不把箭头钉在真凶或隐藏暗格头上**；
   * 小地图与自动地图在该街区/房间绘制**半透明琥珀金虚线搜索圆环**；
   * 屏幕边缘导航箭头在玩家踏入该半径圈后自动淡出，顶部轻提示 `已进入任务调查区域`。

---

## 四、跨图多跳路由算法（老滚 5 门户接力核心）

### 4.1 静态连通图节点与边（`MapGraph`）
* **节点（Node）**：`(int16_t mapId, int8_t elevation)`，全游戏约 `160 张地图 × 3 层 ≈ 480` 个稀疏节点。
* **有向边（DirectedPortalEdge）**：
  ```cpp
  enum class PortalKind : uint8_t {
      ExitGrid = 0,      // 地面绿/红切图出口格（将相邻连通出口格聚类取几何中心 Tile）
      StairsLadder = 1,  // 楼梯 / 上下梯子 Scenery
      Elevator = 2,      // 电梯门 Scenery（附带目标按钮楼层号 targetButtonIdx）
      ScriptObject = 3,  // 脚本暗门 / 绳索 / 井盖 / 乘车 NPC
      WorldmapExit = 4,  // 通往世界大地图的出城边缘格 (destMap == MAP_TRANSITION / < 0)
  };

  struct PortalEdge {
      int16_t fromMap;
      int8_t fromElev;
      int16_t toMap;     // -1 表示离开当前城镇进入世界大地图
      int8_t toElev;
      int32_t portalTile;
      int32_t portalPid; // 可选：用于在当前地图精确吸附门/梯子/电梯 Object*
      PortalKind kind;
      uint8_t elevatorLevel;
  };
  ```

### 4.2 运行时三级接力寻路算法（`resolveActiveGuidanceTarget()`）

假设玩家当前位于 `(curMap, curElev)`，当前激活追踪的任务阶段目标位于 `(targetCity, targetMap, targetElev, targetSpec)`：

1. **Case 1：同子图同楼层（`curMap == targetMap && curElev == targetElev`）**
   * 在当前层 `objectFindFirstAtElevation(curElev)` 中按 `script_id -> pid -> 最近 tile` 查找目标活体/可用 `Object*`：
     * 若命中 `Object*`（且未隐藏 `!(flags & OBJECT_HIDDEN)`）：实时锚定该对象的动态世界包围盒；
     * 若对象尚未动态刷出或为 `radius` 区域模式：锚定静态 `stage_tile` 地面坐标。
2. **Case 2：同区域但不同子图 / 不同楼层（可在 `MapGraph` 内不经世界大地图连通）**
   * 在 `MapGraph` 上从 `(curMap, curElev)` 向 `(targetMap, targetElev)` 运行无权最短路 **BFS**（节点数 `< 500`，单次耗时 `< 0.05 ms`，仅在切图/换层/切任务时重算并缓存）：
   * 取出路径的**第一条边 `firstEdge`**：
     * 在当前地图锚定 `firstEdge.portalTile`（若是楼梯/电梯/暗门，吸附其 `Object*`）；
     * 生成动态门户路标文案：
       * 楼梯/出口格：`[◆] 前往：掩体市避难所 2层`
       * 电梯门：`[◆] 乘电梯 → 第 3 层`（并在打开 `mui_elevator.cc` 电梯选层面板时，在目标楼层按钮旁高亮闪烁任务菱形标！）
3. **Case 3：跨城市任务（`MapGraph` 内无本地直连路径，必须经过世界大地图）**
   * **在城镇子图内**：从 `(curMap, curElev)` 运行 BFS 寻找最近的 `PortalKind::WorldmapExit`（若当前在地下三层，会先指电梯上一楼，再指城门出口格），路标显示 `[◆] 离开区域 → 前往：新里诺`；
   * **进入世界大地图（`mui_worldmap.cc`）后**：
     * 若 `targetCity` 已在世界地图发现（Known）：在目标城市绿圈上叠加**老滚 5 式琥珀金脉冲信标 + 虚线航向引导线**，右侧城镇列表将该城置顶打 `◆` 标；
     * 若 `targetCity` 尚未解锁（如早期的 13 号避难所或军事基地，防剧透保护）：大地图不提前泄露未知坐标，提示 `目标位置未知，请先按任务线索调查`。

---

## 五、5.5 英寸掌机 UI 视觉与人体工学设计

为防止 5.5 英寸屏幕出现“满屏图标打架”，严格规范视觉层级、尺寸与避让优先级：

### 5.1 NPC 头顶魔兽式状态标（`!` / `?`）
* **三种状态语义与配色（契合 1998 废土 CRT + 琥珀金工业美学）**：
  * **亮琥珀金 `!`（可接任务）**：满足 `giver_cond` 的发包 NPC；带轻微上下呼吸浮动（振幅 `2.0 dp`，周期 `1.6s`，尊重 `muiReduceMotion()`）。
  * **亮金色脉冲 `?`（可交付任务）**：满足 `ready_to_turnin`（含收集齐指定物品）的交包 NPC；外围带柔和金色光晕环。
  * **暗银灰 `?`（任务进行中未达交付条件）**：已接任务关联的交包人，静态低对比度显示，不抢视线；支持在设置中选“仅显示可接 `!` 与可交金 `?`”。
* **固定 `dp` 物理尺寸与垂直堆叠避让协议**：
  * 徽标高度固定为 **`18 dp`**（不随地图 `1.0x~2.5x` 缩放变糊或撑爆屏幕）；
  * **垂直叠放顺序（由下至上）**：`NPC 头顶像素边缘` → `战斗血条与致残徽标（进战时自动隐藏所有任务 !/?，零干扰战斗！）` → `任务 !/? 徽标` → `NPC 浮动说话文字（Floating Text 出现时，任务徽标临时上移或半透明淡出避让）`。

### 5.2 老滚 5 式追踪信标与边缘罗盘
* **屏幕内目标**：在追踪目标（或下一跳楼梯/出口格）上方绘制经典**镂空倒立追踪菱形 `◆`（`14 dp`）**；若该目标同时有金色 `?`，合并为带菱形底座的金色 `?`，绝不画两个重叠图标。
* **屏幕外目标（边缘贴边指示器，而非遮挡画面的大箭头）**：
  * 当追踪目标在当前镜头视野外时，沿 `ui.safeRect()` 内缩 `46 dp` 的椭圆轨迹（自动避开四角触控按钮、左上状态胶囊、右上小地图与右下武器台），绘制一枚紧凑的 **`16 dp` 旋转方向尖角 + 距离米数（如 `◆ 18m`）**；镜头移近看到目标本体时平滑过渡至目标头顶。
* **HUD 雷达小地图与全屏自动地图联动**：
  * `exploration_ux.cc` 的 `RichMapMarker` 扩充 `QuestGiver (!)`、`QuestTurnIn (?)` 与 `QuestTrackedTarget (◆)` 三类高优图层，始终置于普通拾取物绿点之上渲染。

### 5.3 控制中心可配置开关（尊重核心老玩家与新玩家不同偏好）
在 `settings.handheld` 与控制中心新增独立细粒度开关：
1. **`quest_overhead_markers`**（选项：`关闭` / `仅可接与可交` / `全部显示`，默认 `全部显示`）；
2. **`quest_compass_tracker`**（开关：世界追踪信标、门户接力指路与小地图靶标，默认 `开启`）；
3. **单选/多选追踪**：在 Pip-Boy 任务日志按 `X` 键可将某条进行中任务设为**“主追踪任务（Active Waypoint）”**（主追踪享有跨图门户箭头与屏幕边缘方向标；其余最多 2 条次级关注任务仅在情报卡和大地图标记）。

---

## 六、分阶段实施计划与工具链（控规模、防烂尾）

切忌一口气手工编写全游戏 160+ 任务后再测试。工程按 **“工具先行 → 引擎闭环 → 分章填表扩充”** 分 4 个里程碑推进：

| 里程碑 | 阶段名称 | 核心交付内容 | 预计工期 | 验收里程碑产物 |
| :---: | :--- | :--- | :---: | :--- |
| **Phase A** | **离线地图拓扑与脚本挖掘工具** | 编写 `tools/build_quest_guidance_db.py`：<br>1. 全自动扫描 HF 1.6.2D 所有 `.map` + `elevator.cc` 导出 `map_portals.dat` 并输出不可达孤岛报告；<br>2. 反汇编 `.int` 中 `quest.txt` 关联 `GVAR` 的读写点，自动生成全游戏任务起止 NPC 初稿草案 `quest_guidance_draft.ini`。 | 1 ~ 1.5 天 | 覆盖率统计报告 + 完整地图连通图 + 自动初稿表 |
| **Phase B** | **C++ 运行时导航与四端渲染引擎** | 新增 `engine/src/quest_guidance.{h,cc}`：<br>1. 实装零副作用只读条件求值器（含安全 `LVAR/MVAR` 探针）；<br>2. 实装 `MapGraph` BFS 多跳门户路由器（含 `mui_elevator.cc` 目标楼层高亮）；<br>3. 接入 NPC 头顶 `!`/`?`、门户/目标追踪菱形、屏幕外边缘方位标、小地图与大地图信标、战斗自动隐藏避让。 | 2 ~ 3 天 | C++ 引擎代码 + `quest_guidance_test` 单元测试全绿 |
| **Phase C** | **前五章标杆任务库精校（MVP 实机闭环）** | 结合仓库内置《19 章真实攻略集》，率先精校并实机跑通前 5 章（**阿罗由、克拉马斯、丹恩城、莫多克、掩体市+鬼农场**，约 45 个主支线任务 + 全部暗门/井盖边），打磨防剧透区域圈与前置条件。 | 1.5 ~ 2 天 | 前 15 小时游戏流程 100% 魔兽+老滚级任务体验 |
| **Phase D** | **中后期城市全量覆盖与 RPU 拓展收口** | 按章节顺序补齐 **蜥蜴城、瑞丁、新里诺、破碎丘、NCR、15/13 号避难所、旧金山、纳瓦罗、EPA 环保署/修道院（HF 1.6.2D 扩展）** 剩余约 115 个任务的阶段规则与自动化校验。 | 3 ~ 4 天 | 全流程 `quest_guidance.ini` + 离线完整性门禁接入 `verify_release.py` |

---

## 七、测试方案与防翻车验收清单

### 7.1 自动化离线与单元测试门禁
1. **静态数据库合法性门禁（接入 `tools/verify_release.py`）**：
   * 校验 `quest_guidance.ini` 中引用的每一个 `map_id`、`script_id`、`pid`、`gvar`、`tile`（`0..39999`）在 HF 1.6.2D 数据包中真实存在；
   * **全图可达性静态证明**：离线脚本对所有任务阶段的 `(stage_map, stage_elev)` 从对应城市入口跑一遍 BFS，强制断言 **0 个断路孤岛**（若有漏配的脚本暗门，构建期直接报错指出具体地图号）。
2. **C++ 纯逻辑单元测试（`engine/tests/quest_guidance_test.cc`，ASan/UBSan）**：
   * **条件求值器测试**：覆盖属性门禁（`stat(4)>=4` 低智力过滤）、多物品收集交付判定、敌对/死亡瞬时屏蔽；
   * **多跳 BFS 路由测试**：模拟“地面 → 楼梯下 1 层 → 电梯下 3 层 → 目标房间”三跳路径，验证每一步返回的 `portalTile` 与 `elevatorLevel` 精确无误，以及无本地路径时正确回退至 `WorldmapExit`；
   * **零副作用内存不变量测试**：验证未初始化局部变量的脚本在调用 `questPeekObjectLvar` 前后，`gMapLocalVarsLength` 与脚本结构体字节完全不变。

### 7.2 实机防翻车验收清单（Acceptance Checklist）
- [ ] **1. 零假叹号检验**：创建 `智力 = 2` 的弱智角色进入克拉马斯与丹恩城，验证常规高智力对话任务的 NPC 头顶**不出现**骗跑腿的黄色 `!`。
- [ ] **2. 物品收集动态变金 `?`**：接取收集类任务后，未拿到物品前委托人头顶为暗银 `?`；将目标物品捡入背包瞬间（即便脚本尚未改 `GVAR`），走回委托人视野内头顶已变为亮金色脉冲 `?`。
- [ ] **3. 多跳跨层接力不断链**：在克拉马斯追踪“营救斯迈利”时，城内菱形标指向西出口格 → 大地图高亮毒蜥蜴洞 → 毒洞地表指向地下梯子 → 地下室指向斯迈利（或修好发电机后指向电梯门，打开电梯面板时对应楼层按钮带 `◆` 标记）。
- [ ] **4. 进战零干扰与死亡瞬清**：地图开战瞬间所有头顶 `!`/`?` 与巡航箭头自动隐藏，不遮挡血条与命中率胶囊；一旦玩家开枪打死发包人或令其敌对，该 NPC 的任务标在当帧立即永久移除。
- [ ] **5. 反剧透保护生效**：调查类任务在 `radius` 模式下仅在小地图标出琥珀金搜索圈，不提前把箭头钉在隐藏真凶或未解锁的大地图秘密基地上。
- [ ] **6. 5.5 英寸帧率与存档兼容**：在新里诺等 40+ NPC 同屏地图开启全部指引，帧率无抖动；保存游戏后通过局域网二维码传至 PC 原版 HF 1.6.2D 可正常读取，无任何存档污染。
