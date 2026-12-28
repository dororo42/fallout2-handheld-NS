# 四期任务指引升级规格书 — 方案 D：渐进式 CRPG 探索体验（Progressive Quest UX Spec）

> **定位**：在不推翻既有 157 任务状态机、528 条门户拓扑与 M1–M10 门禁的基础上，对呈现层与交互节奏做**克制化、渐进式重构**；保持 **100% 零修改原版 `.int` 脚本、100% 零污染 `SAVE.DAT`、100% 遵守 [PARALLEL_TRACKS_CONTRACT.md](../PARALLEL_TRACKS_CONTRACT.md)**。
> **状态**：已拍板定稿（Phase 4B 实施基准）。

---

## 一、核心体验设计：四档模式预设 + 四阶渐进掀牌

### 1.1 控制中心统一模式预设（替代零散开关）

在 `HandheldSettings` 的 Track B 专属配置块新增 `int quest_guidance_mode = 0;`（默认值即为最克制的「渐进探索」），原有 `quest_overhead_markers` / `quest_compass_tracker` / `quest_auto_track_new` 保持配置键兼容并作为进阶微调项：

| 档位 | 名称 | 默认世界视口（漫步态） | 屋顶闭合时 | 侦察眼（3 秒脉冲） | 地图 / 自动地图 | 电梯推荐层 | 回访 NPC 深化 + 三阶掀牌 |
| :-: | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`0`** | **渐进探索（默认）** | **0 常驻 `!`/`?`、0 常驻罗盘** | **严格遮挡，永不穿屋顶** | 仅显示**已解锁 L2/L3** 或**室内可见可交付 `?`** 的柔和指引，3 秒后淡出 | L0/L1 无标；L2 显示**模糊区域圈**；L3 显示精确点 | 仅 L3 开启时高亮 | **开启**（核心体验） |
| **`1`** | **现代 CRPG** | 无常驻 `!`；室内掀开屋顶后仅对**已接可交付**显示柔和微标 `?` | **严格遮挡，永不穿屋顶** | 3 秒脉冲显示主追踪门户、边缘微缩罗盘与可见相关 NPC | 已接任务自动显示**模糊区域圈**（《博德 3》风格） | 已接主追踪时微光提示 | **开启**（可直接掀到 L3） |
| **`2`** | **经典全指引** | 显示全部室内可见 `!`/`?`、主追踪 `◆` 与常驻边缘罗盘（即既有方案） | **严格遮挡，永不穿屋顶**（进屋掀顶后可见） | 照常触发地面物品雷达波 | 全量显示任务点与搜索圈 | 开启 | 可随时在 Pip-Boy 查阅文字笔记 |
| **`3`** | **纯粹原版（关闭）** | 全关闭，零渲染开销 | — | 仅原版物品高亮 | 无任务图层 | 关闭 | 关闭 |

> [!TIP]
> **所有档位共享一条铁律**：只要 `tileRoofIsVisible() == true`，**任何档位都禁止将 `!`/`?` 穿透闭合屋顶糊在屋顶瓦片上**。同时全面弃用高饱和亮橙大实心圆饼，改用更贴近 1998 CRT 废土质感的**细线暗琥珀/暖磷光微标**（主追踪聚焦态略提亮，非聚焦态低饱和缩小）。

---

### 1.2 单任务四阶渐进掀牌状态机（Per-Quest Progressive Hint Tier `0..3`）

每个活跃任务独立维护当前提示阶数 `hintTier ∈ {0, 1, 2, 3}`（持久化于 `SLOTxx/handheld_meta.ini`），且与**当前任务阶段 `stageIndex`** 绑定：

```mermaid
stateDiagram-v2
    [*] --> L0_FreeExplore : "接取任务 (默认 0 阶)"
    L0_FreeExplore --> L1_ClueNote : "回访发包/交包 NPC\n或 Pip-Boy 手动步进 [+1]"
    L1_ClueNote --> L2_AreaCircle : "Pip-Boy 手动步进 [+1]"
    L2_AreaCircle --> L3_ExactGuide : "Pip-Boy 手动步进 [+1]"
    L1_ClueNote --> L0_FreeExplore : "手动收起 / 推进至下一阶段"
    L2_AreaCircle --> L0_FreeExplore : "手动收起 / 推进至下一阶段"
    L3_ExactGuide --> L0_FreeExplore : "手动收起 / 推进至下一阶段"
    L0_FreeExplore --> [*] : "任务完成 / 失败锁死"
    L1_ClueNote --> [*] : "任务完成 / 失败锁死"
    L2_AreaCircle --> [*] : "任务完成 / 失败锁死"
    L3_ExactGuide --> [*] : "任务完成 / 失败锁死"
```

各阶具体表现（严格**单阶步进**，绝不一键跳级剧透）：
- **L0 — 自由探索**：Pip-Boy 仅显示原版 `quests.txt` 任务名；世界、小地图、边缘罗盘零强指引。
- **L1 — 废土侦探笔记（文字线索，无标点）**：解锁一条**角色口吻的当前阶段简短线索**（方向、前置道具、相关地标或可再打听对象，**绝不剧透凶手/暗号/坐标**）。世界与地图仍保持干净。
- **L2 — 区域圈与入口提示（《博德 3》风格）**：保留文字线索，并在**大地图 / 自动地图 / 小地图**绘制半径 `10–14 hex` 的柔和虚线搜索区域圈；在世界里**不钉死具体室内 NPC**，按下「侦察眼」时仅用 3 秒脉冲提示跨图/楼梯入口或大致方位弧。
- **L3 — 攻略级精准指引（防彻底卡关保底）**：开启当前阶段完整精确目标、跨图多跳门户接力、电梯推荐楼层高亮与按需脉冲/边缘罗盘；同时在 Pip-Boy 卡片显示一句极简操作要点（例如需要携带的物品或触发条件）。
- **阶段跃迁自动回落**：当任务从 `Stage k` 推进到 `Stage k+1`（或交付态变化），视觉指引自动回落至 **`L0`（自由探索）**，归还下一阶段的探索感（玩家如卡住可再回访或步进掀开新阶段的线索）。

---

## 二、三大关键机制的工程规格

### 2.1 物理屋顶遮挡算法（零穿屋顶）

依赖引擎原生数据结构（[tile.cc](../../engine/src/tile.cc#L989)、[tile.cc](../../engine/src/tile.cc#L1419-L1426)、[tile.cc](../../engine/src/tile.cc#L1742)），在 [quest_guidance.cc](../../engine/src/quest_guidance.cc) 中新增严格只读辅助函数 `bool questIsObjectOccludedByRoof(const Object* obj)`：

1. 若 `!tileRoofIsVisible()` 或 `obj == nullptr` 或 `obj->tile < 0` → 返回 `false`（屋顶已全局关闭时不遮挡）。
2. **主判定（格点屋顶闭合检测 — 覆盖 95% 室内 NPC）**：
   - 计算 `int sqTile = squareTileFromTile(obj->tile);`
   - 读取 `RoofTileFrmId roof(gTileSquares[obj->elevation]->tileFid[sqTile]);`
   - 若 `roof.frameId<TileFrameId>() != TileFrameId::Grid` 且 `(roof.flags() & TileFlags::TemporarilyHidden) == TileFlags::None` → 该 NPC 位于未掀开的室内闭合屋顶下，直接返回 **`true`（隐藏世界头顶图标）**！
3. **补充判定（建筑北侧外墙屋檐压头检测 — 覆盖室外紧贴高墙背面的 NPC）**：
   - 仅当主判定为 `false`、且 NPC 处于屏幕可见矩形内时，计算其立绘中心像素 `(centerX, centerY)`（取躯干中上部 `top + (bottom - top) * 0.35f`，而非头顶边缘避免露天门廊屋檐误杀），调用只读像素命中检测（在渲染缓存刷新或仅对屏幕内 ≤8 个候选 NPC 执行，零热点开销）；若中心被不透明闭合屋顶完全覆盖，返回 `true`。
4. **缓存刷新同步**：在 `tile_fill_roof` 改变屋顶显隐时，玩家推门进屋的瞬间，`questGuidanceDrawWorldOverlay()` 直接对当帧匹配到的少量活跃 `objectId` 执行格点屋顶查询（一次 O(1) 数组查表，**无需等 200ms 节流**），确保**推门掀开屋顶的同一帧图标平滑淡入（180ms alpha 过渡）**，体感零延迟！

### 2.2 「回访 NPC 深化线索」钩子（零 `.int` 脚本修改）

**挂钩位置**：核心引擎 [game_dialog.cc](../../engine/src/game_dialog.cc)（非 Track A 独占文件），使用 `// [QUEST_GUIDANCE_HOOK:BEGIN/END]` 包裹 2 处极薄调用（各 ≤4 行）：
- **会话开始（真正进入对话，排除 Barter 往返）**：在 `gameDialogEnter()` 仅当当前未处于已跟踪会话时调用 `questGuidanceOnDialogSessionBegin(speaker)`，记录：
  - `sessionSpeakerScriptIndex`、`sessionSpeakerPid`、`sessionSpeakerObjectId`
  - 当下所有活跃任务的 `(questId, stageIndex)` 快照
- **会话彻底结束（排除进入交易界面的临时退出）**：在真正离开对话返回大地图循环处调用 `questGuidanceOnDialogSessionEnd()`，逐条检查以下 **6 条全部满足**才触发「回访深化 `L0 → L1`」：
  1. `quest_guidance_mode` 为 `0`（渐进探索）或 `1`（现代 CRPG），且引擎 Profile 有效；
  2. 退出时 `!isInCombat()`，且说话 NPC 存活且未变敌对；
  3. 说话 NPC 匹配某活跃任务的 `giver` 或当前阶段 `turnin`（按 `(script_index, pid)` 匹配）；
  4. 该任务在**对话开始前就已经处于同一个 `(questId, stageIndex)`**，且**对话结束后仍停留在该阶段**（未接新、未推进、未完成、未失败）；
  5. 该任务当前 `hintTier == 0`，且存在对应的 `L1` 线索文本；
  6. **探索成熟门槛**（防止刚接任务手滑再点一次 NPC 或原地小憩就误触发）：满足以下任一条件即可：
     - 接取该阶段后玩家**实际前往过其他地图**并折返（`visitedOtherMapSinceStage == true`），**或**
     - 接取该阶段后现实游玩时间已累积达到 **`10 分钟`（`600` 秒）**，**或**
     - 接取该阶段后游戏内时间流逝已达到 **`6 小时`**（`216,000` game ticks，对应大地图长途搜索或长时间探索）。
- **触发反馈（克制、拟真、不打断操作）**：
  - 将该任务 `hintTier` 置为 `1`（持久化至 `handheld_meta.ini`）；
  - 顶部弹出一条 4 秒轻提示胶囊（复用现有 `questToast` 视觉槽位，自动合并多任务，绝不连弹）：
    > `【线索更新】与 <NPC名> 再次交谈后记下了新线索`

### 2.3 「侦察眼 3 秒感官脉冲」（与既有探索按钮合一）

- 在 [exploration_ux.cc](../../engine/src/exploration_ux.cc#L3062) 的 `explorationUxTriggerSearchPulse()` 尾部加 1 行薄挂钩 `questGuidanceTriggerSensePulse(3000u)`（包裹 `// [QUEST_GUIDANCE_HOOK:BEGIN/END]`）。
- 脉冲曲线（3,000 ms 总时长，尊重 `muiReduceMotion()`）：
  - `0..200 ms`：平滑淡入（`alpha: 0 -> 1`）
  - `200..2200 ms`：稳定可读（`alpha: 1`）
  - `2200..3000 ms`：磷光余辉淡出（`alpha: 1 -> 0`）
- 脉冲期间的显示规则（按当前档位与主追踪任务 `hintTier`）：
  - 渐进探索下：`L0/L1` 仅柔和亮出**屋顶已掀开且可交付**的 NPC 微标（不剧透未知位置）；`L2` 亮出跨图门户/楼梯方向与微缩边缘罗盘；`L3` 亮出全部目标与精确路标。
  - 切图、进战、打开任何模态窗口时立即清零脉冲计时器。

---

## 三、数据架构、多语言与存档隔离规范

### 3.1 分离式三语线索资产（严格留在 Track B 独占目录）

绝不把 157 条任务的长线索塞进 `ce.msg`（严格保护 `1900..1949` 仅 50 条的共享号段）。线索库独立存放在 Track B 独占目录 `engine/files/ce.dat/quests/`：

- 源文件：`tools/quest_db_src/hints/`（按区域分片 `01..05`，纯 UTF-8 INI）
- 编译产物（打包进 `ce.dat`，UTF-8 无 BOM、LF 换行）：
  - `engine/files/ce.dat/quests/quest_hints_en.ini`（UTF-8，其他语言自动回退此文件）
  - `engine/files/ce.dat/quests/quest_hints_chs.ini`（UTF-8 简体中文）
  - `engine/files/ce.dat/quests/quest_hints_cht.ini`（UTF-8 繁体中文）

**单任务分阶段线索 Schema（按 `QuestName` + `stageN` 精准索引）**：

```ini
; QuestHints v1 (lang=chs)
[Quest.KlamathRescueSmiley]
; L1: 废土侦探笔记（方向/环境/前置，<= 120 字符，严禁直接剧透精确坐标或推理真凶）
stage1_l1=巴克纳夫人说史麦力去北边毒沼洞猎金蜥蜴了，洞里满地毒液，出发前最好备双橡胶靴。
; L3: 保底操作要点（极简明确，<= 140 字符，仅在玩家主动翻到 3 阶时展示）
stage1_l3=从克拉马斯出城前往毒沼洞，在一层柜子拿橡胶靴后下梯子到地下一层即可找到史麦力。
```

- 当原版《辐射 2》流程与 HF 1.6.2D / RPU 存在差异时，可额外提供可选覆盖键 `stageN_l1_vanilla` 与 `stageN_l3_vanilla`。
- **字库与覆盖率门禁**：扩展 `tools/build_quest_guidance_db.py --verify-bundled`、`cjk_font_coverage_test` 与 `tools/verify_release.py` 扫描 `quest_hints_{en,chs,cht}.ini`，强制断言 `MiSans-Medium.ttf` **0 缺字**、157/157 任务及全部活跃阶段的 `stageN_l1` 与 `stageN_l3` 在三语下 100% 对齐、所有 `rpu_only=0` 任务的共享线索不泄漏 RPU 独有内容。

### 3.2 `ce.msg` 新增 UI 词条（严格占用 `1916..1931`，仍在 `1900..1949` 白名单内）

| ID | 英文参考 | 简体中文参考 | 用途 |
| :-: | :--- | :--- | :--- |
| `1916` | `Guidance Style` | `任务指引模式` | 控制中心主模式标题 |
| `1917` | `Progressive Explorer` | `渐进探索（推荐）` | 模式 0 |
| `1918` | `Modern CRPG` | `现代 CRPG` | 模式 1 |
| `1919` | `Classic Guided` | `经典全指引` | 模式 2 |
| `1920` | `Off (Purist)` | `关闭（纯粹原版）` | 模式 3 |
| `1921` | `Clue Level: %d/3` | `线索深度：%d/3` | Pip-Boy 任务卡徽章 |
| `1922` | `Reveal Clue` | `翻开线索` | L0→L1 按钮 |
| `1923` | `Mark Search Area` | `标出搜索区域` | L1→L2 按钮 |
| `1924` | `Exact Waypoint` | `开启精确指引` | L2→L3 按钮 |
| `1925` | `Hide Hints` | `收起指引` | 降回 L0 按钮 |
| `1926` | `Field Note` | `废土笔记` | L1 线索标题 |
| `1927` | `Detailed Lead` | `精确要点` | L3 线索标题 |
| `1928` | `New clue noted after talking with %s` | `与 %s 再次交谈后记下了新线索` | 回访深化轻提示 |
| `1929` | `New clues noted in Pip-Boy (%d quests)` | `回访交谈后更新了 %d 条任务线索` | 多任务合并轻提示 |
| `1930` | `Area marked on Pip-Boy map` | `已在地图上标出大致搜索区域` | L2 激活反馈 |
| `1931` | `Press Scan to pulse direction` | `点左侧侦察眼可短暂脉冲指引方向` | 首次使用轻说明 |

（剩余 `1932..1949` 继续保留，绝不越界到 `>=1950`。）

### 3.3 存档侧车持久化（`SLOTxx/handheld_meta.ini` — 零改动 `SAVE.DAT`）

在 [quest_tracker.cc](../../engine/src/quest_tracker.cc) 现有的 `handheld_meta.ini` 序列化末尾追加新节 `[quest_guidance]`（向后兼容旧档，解析器遇到未知节安全忽略）：

```ini
[quest_guidance]
version=1
; 格式: <questKey>=<stageIndex>,<hintTier:0..3>,<explored:0|1>,<stageStartGameTicks>,<accumRealSec>
1502_197=1,1,1,184200,645
1501_551=1,2,1,210500,820
```

- **单文件、原子读写**：随 `quest_tracker` 同一套存读档生命周期一起落盘，确保与 PC 原版 `SAVE.DAT` 100% 互通。

---

## 四、实游边界情况与复杂工况避坑清单（16 条防 Bug 红线）

以下是实际游玩《辐射 2》HF 1.6.2D / 原版时最容易踩坑的 16 个复杂工况及对应的强制工程防护：

| # | 复杂工况 / 边界场景 | 潜在 Bug 表现 | 强制工程防护设计 |
| :-: | :--- | :--- | :--- |
| **1** | **巴特（Barter）交易往返对话** | 在对话里点「交易」再返回对话，引擎会重入 `gameDialogEnter()`，误判成“再次回访 NPC”而瞬间解锁 L1 | 用对话会话深度/状态机跟踪完整会话（从首进对话到真正回到主地图循环才算一次 `DialogSessionEnd`），交易往返绝不触发 |
| **2** | **刚接任务手滑再点一次 NPC** | 还没迈出屋子就手滑重开对话，立刻弹“回访笔记”剧透 | 强制检查“对话前该阶段已存在” **+** 探索成熟门槛（前往过其他地图 并折返，或 现实游玩 ≥10 分钟 / `600s`，或 游戏内 ≥6 小时 / `216,000` ticks） |
| **3** | **聊崩开打 / NPC 敌对 / 死亡中断对话** | 对话里选错话进入战斗，退对话时还弹出温馨的“与 XX 再次交谈记下了新线索” | `OnDialogSessionEnd` 强制校验 `!isInCombat()`、NPC 存活未敌对、任务未进入 `Failed` 态 |
| **4** | **同 NPC 挂多条任务（如巴克纳夫人/萝拉/家族老大）** | 一次回访连弹 3 个提示条刷屏，或把另一个还没接的任务提前解锁 | 一次对话退出只升级已满足成熟门槛的活跃任务；≥2 条时合并为单条通知 `{1929}` |
| **5** | **共享 GVAR 多阶段链（丹恩帮派 `454`、新里诺家族等）** | 阶段 1 解锁了 L3 精准标点，推进到阶段 2 后仍显示阶段 1 的过时提示或一直被牵着走 | 线索按 `(questId, stageIndex)` 索引；**阶段变化时 `hintTier` 自动回落至 `0`**，并重置 `explored=0`、`stageStartGameTicks` 与 `accumRealSec=0` |
| **6** | **无发包人的隐藏/自动/终端任务**（如 `TribeFindSulik`、电脑终端触发） | 没有发包 NPC 可以回访，玩家卡关时无路可升级线索 | 回访 NPC 只是“自然加速通道”，**Pip-Boy 任务卡永远允许玩家手动步进 `0→1→2→3`**，双通道互不卡死 |
| **7** | **同一任务发包人已死但任务仍可向第三方交付** | 发包人死了回访不了；或发包人还活着但交包人是另一人 | 回访匹配集合同时包含 `giver` **与** 当前阶段 `turnin`（当 `turnin` 存活且非敌对时回访交包人也能深化线索） |
| **8** | **露天屋檐 / 门廊 / 洞穴特殊屋顶**（如酒馆门口柱廊、毒沼洞顶盖） | 仅检查脚下或头顶像素，把站在户外门廊下的正常可见 NPC 误判为“被屋顶遮挡” | 主判定看脚下格点 `TileFlags::TemporarilyHidden`；补充像素判定仅采样立绘躯干中心（非头顶边缘）且 `tileRoofIsVisible()` 为真时才生效 |
| **9** | **同栋大建筑隔墙分室（推门掀屋顶但目标在另一锁门房间）** | 简单猜“最近门”吸附可能吸错隔壁门或锁死的后门 | L0/L1 不强行吸门；L2 在自动地图/小地图画柔和区域圈（涵盖整栋建筑），绝不乱标假门 |
| **10** | **读档 S/L 回到接任务之前 / 跨存档切换槽位** | 槽位 A 的 L3 提示状态泄漏到槽位 B，或读回未接任务的旧档残留旧 `hintTier` | `questGuidanceOnGameLoaded()` 先清空内存态再加载目标槽位 `handheld_meta.ini`；对当前已不存在或阶段不匹配的条目自动丢弃 |
| **11** | **读取 v1.3.4 旧档或从 PC 拷来的裸 `SAVE.DAT`** | 槽位目录下无 `handheld_meta.ini` 或无 `[quest_guidance]` 节 | 严格容错默认全任务 `hintTier=0`、无报错、不强制改写旧档直至玩家下次主动存盘 |
| **12** | **未发现城市防剧透（如尚未解锁毒沼洞/那瓦罗/EPA 坐标）** | L2/L3 还没在大地图发现目标城市时，提前在空白荒原上把未探索地标暴露出来 | 延续 `cityKnown == false` 防剧透门禁：L2/L3 不在大地图点亮未知城市坐标，仅在 L1/L3 笔记里提示“如何打听出该地点坐标” |
| **13** | **原版《辐射 2》运行（非 HF 1.6.2D / RPU）** | 提示文本提到 RPU 独有 NPC/地点，或 `rpu_only=1` 任务误触发 | `Fo2Vanilla` 下严格过滤 `rpu_only=1` 条目；对于原版与 RPU 流程不同的任务，L1/L3 文本采用双版本兼容措辞或提供 `stageN_l1_vanilla` / `stageN_l3_vanilla` 覆盖字段 |
| **14** | **掌机纯手柄操作 Pip-Boy 防误按剧透** | 玩家想按 `[A]` 折叠/看任务却误触一键跳到 L3 全剧透 | 掀牌按键独立，每次只升 **1 阶**（0→1→2→3），独立按钮可随时一键退回 `0 阶` |
| **15** | **连点「侦察眼」/ 脉冲中途进战或切图** | 连续点侦察眼叠画多层闪烁，或进战后脉冲罗盘卡在屏幕上 3 秒不消失 | 重复触发仅平滑刷新 `pulseEndMs` 不叠加图层；`isInCombat()`、切图、开模态窗瞬间强制归零脉冲；渲染全程遵守零堆分配与 `muiReduceMotion()` |
| **16** | **双轨并行契约 & 既有 M1–M10 回归** | 改坏 Track A 独占 UI（如 `mui_game_dialog.cc`），或默认切到“渐进探索”后让既有 Tier 2 断言挂掉 | 对话钩子严禁触碰 `mui_game_dialog.cc`，只挂核心引擎 `game_dialog.cc`；`ce.msg` 严控 `1916..1931`；Tier 2 扩展为双模式验证（**默认渐进模式验证 0 穿墙/回访升级/3 秒脉冲** + **经典模式继续验证既有全套 16:9 & 4:3 零重叠**） |

---

## 五、分阶段实施规划

1. **Phase 4B-1（内核与屋顶遮挡）**：
   - 在 `quest_guidance_logic.{h,cc}` 新增 `QuestGuidanceMode`（0..3）、每任务 `(stageIndex, hintTier, explored, stageStartTicks, accumRealSec)` 状态机、`quest_hints_*.ini` 解析器与回访资格纯逻辑判定（完整单测覆盖边界 #1–#7、#10–#13）。
   - 在 `quest_guidance.{h,cc}` 实现物理屋顶遮挡 `questIsObjectOccludedByRoof()`、视觉微标去圆饼复古精简、3 秒侦察脉冲、以及 `game_dialog.cc` / `exploration_ux.cc` / `quest_tracker.cc` / `mui_pipboy.cc` / `mui_preferences.cc` 薄挂钩与 `ce.msg` `1916..1931`。
2. **Phase 4B-2（157 任务三阶线索库编写与三语校验）**：
   - 依托 `docs/辐射2_HF162D_全地图全分支真实攻略集.md` 与已精校的 5 个任务分片，编写全量 157 条任务的分阶段 `L1`（防剧透废土笔记）与 `L3`（保底精确要点）中/繁/英三语线索库，接入 `build_quest_guidance_db.py --build` / `--verify-bundled` 与 `tools/verify_release.py` 门禁。
3. **Phase 4B-3（实景验收与新截图对比）**：
   - 升级 Tier 1 + Tier 2 `handheld_quest_guidance_bench`（新增**屋顶闭合 0 穿墙断言、进屋掀顶淡入断言、回访 NPC L0→L1 断言、3 秒脉冲淡入淡出断言**），跑通 `ASan+UBSan` 并导出对比截图目视复核。

---

## 六、已拍板确认的设计细节

1. **回访 NPC 的“探索成熟门槛”**：已确定采用更克制的 **10 分钟规则**——满足「实际前往过其他地图并折返（`visitedOtherMapSinceStage`），**或**现实游玩时间 ≥ **10 分钟（`600` 秒）**，**或**游戏内时间流逝 ≥ **6 小时（`216,000` ticks）**」任一条件即可在回访发包/交包 NPC 时自动解锁 L1（同时 Pip-Boy 卡片随时支持手动单阶翻牌）。
2. **「渐进探索（默认）」下的 L2 区域圈显示方式**：解锁 L2 后，区域圈显示在 Pip-Boy 自动地图与小地图中（世界视口保持 0 常驻标），按下左侧「侦察眼」时在世界视口短暂脉冲 3 秒指向跨图门户/楼梯入口与大致方向。
3. **未接任务 `!` 的默认态度**：在「渐进探索（默认，模式 0）」与「现代 CRPG（模式 1）」下彻底隐藏未接任务 `!`（由玩家自由探索交谈发现任务）；仅在「经典全指引（模式 2）」下保留室内掀顶后可见的 `!`。
