# 双轨并行开发与合并契约（Parallel Tracks Development Contract）

> **适用基线**：`v1.3.4` 之后的双线并行开发周期  
> **受控分支**：
> - **Track A（三端复古 UI 重构）**：`feat/retro-ui-redesign`（设计文档：`docs/ui-redesign/UI_REDESIGN_SPEC.md`）
> - **Track B（魔兽 + 老滚 5 式真实任务追踪与跨图导航）**：`feat/quest-guidance`（规格与任务单：`docs/quest-guidance/SPEC.md`、`docs/quest-guidance/TASKS.md`）
>
> **强制阅读约束**：凡参与 Track A 或 Track B 的开发者与 AI Agent，在修改任何源码、资源或配置文件前，**必须遵守本契约的目录隔离、文件所有权、号段分配与接口边界规范**。

---

## 一、物理工作树与分支隔离规则

严禁两组并行开发任务或并行 Agent 共用同一个本地工作目录来回 `git checkout`。必须通过 `git worktree` 保持物理工作区完全独立：

| 轨道 | Git 分支 | 推荐独立 Worktree 目录（相对主仓父目录） | 核心目标 |
| :--- | :--- | :--- | :--- |
| **Track A** | `feat/retro-ui-redesign` | 主工作目录（`<repo>`） | 1998 复古 9-Slice 图集材质、渐进式披露控件与掌机/手机/平板三端 UI 重构 |
| **Track B** | `feat/quest-guidance` | 独立工作树（`../fallout2-handheld-quest`） | HF 1.6.2D + 原版双兼容任务指引、NPC 头顶 `!`/`?` 与跨图/跨楼层/跨城门户导航 |

- 两棵工作树的本地构建目录（`engine/out/`）、临时审计产物与未提交改动彼此隔离。
- 分支合并进 `main` 之前，**严禁任一轨道单独修改**以下发版元文件，避免无谓冲突：
  - `VERSION`、`engine/VERSION`
  - `CHANGELOG.md`、`docs/BUILD_AND_TEST_REPORT.md`、`README.md` 版本号行

---

## 二、共享资源号段与配置命名空间锁定

### 2.1 `ce.msg` 多语言词条号段（严格互斥）

当前 `v1.3.4` 最高词条 ID 为 `1894`（位于 `engine/files/ce.dat/text/{english,chinese,cht}/game/ce.msg`）。本周期预留区间如下：

| 区间 | 归属轨道 | 编码与字库强门禁 |
| :--- | :--- | :--- |
| `1895..1899` | 保留缓冲（不使用） | — |
| **`1900..1949`** | **Track B（`feat/quest-guidance`）独占** | `english`=`cp1252`、`chinese`=`gb18030`、`cht`=`cp950`（零 Big5 `0x7D` 尾字节冲突），三语 ID 严格一一对齐，`MiSans-Medium.ttf` 零缺字 |
| **`1950..2049`** | **Track A（`feat/retro-ui-redesign`）独占** | 同上 |

### 2.2 `fallout2.cfg` `[handheld]` 配置键隔离

在 `engine/src/settings.h`、`engine/src/settings.cc` 与 `engine/src/game_config.cc` 的 `HandheldSettings` 结构体末尾，各轨道仅可在**自己的注释分隔块内**追加字段，不得重排或删除对方的键：

- **Track B 专属配置块**（注释头 `// Phase-4 Quest Guidance & Cross-Map Navigation:`）：
  - `int quest_overhead_markers = 2;`（`0` 关闭 / `1` 仅可接与可交 / `2` 全部含进行中灰 `?`）
  - `bool quest_compass_tracker = true;`（世界追踪菱形、跨图门户接力、电梯高亮、屏幕外边缘罗盘与小地图图层总开关）
  - `bool quest_auto_track_new = false;`（当前无主追踪任务时接取新任务是否自动设为当前主追踪）
- **Track A 专属配置块**（注释头 `// Retro UI Redesign & Form-Factor Progressive Disclosure:`）：
  - 形态模式、复古主题选项、抽屉/提示偏好等均置于此块内。

### 2.3 `ce.dat` 资源子目录隔离

- **Track A 独占资源目录**：`engine/files/ce.dat/art/ui_retro/`
- **Track B 独占资源目录**：`engine/files/ce.dat/quests/`（`map_portals.dat`、`quest_guidance.ini`）

---

## 三、文件所有权矩阵（File Ownership Matrix）

### 3.1 完全独占文件（允许自由增删重构，零冲突）

| 轨道 | 允许创建与重构的独占文件白名单 |
| :--- | :--- |
| **Track A（`feat/retro-ui-redesign`）** | `engine/src/mui_retro_atlas.{h,cc}`、`engine/src/mui_retro_atlas_data.h`、`engine/src/mui_disclosure.{h,cc}`、`engine/src/mui_skin.{h,cc}`、`engine/src/mui_mainmenu.cc`、`engine/src/mui_inventory.cc`、`engine/src/mui_character.cc`、`engine/src/mui_game_dialog.cc`、`engine/src/mui_barter.cc`、`engine/src/mui_radial.cc`、`engine/src/hud_layout.{h,cc}`、`engine/src/touch_hud.{h,cc}`、`engine/src/mui_screen_plan.{h,cc}`、`tools/build_retro_ui_atlas.py`、`engine/files/ce.dat/art/ui_retro/*`、`docs/ui-redesign/*` |
| **Track B（`feat/quest-guidance`）** | `engine/src/quest_guidance.{h,cc}`、`engine/src/quest_guidance_logic.{h,cc}`（纯逻辑/测试层）、`engine/src/elevator.{h,cc}`、`engine/src/mui_elevator.cc`、`engine/tests/quest_guidance_test.cc`、`tools/build_quest_guidance_db.py`、`tools/quest_db_src/*`、`engine/files/ce.dat/quests/*`、`docs/quest-guidance/*` |

> **禁区红线**：Track B **严禁**修改 `mui_skin.{h,cc}`、`mui_mainmenu.cc`、`mui_inventory.cc`、`mui_character.cc`、`mui_game_dialog.cc`、`mui_barter.cc`、`mui_radial.cc`、`hud_layout.{h,cc}`、`touch_hud.{h,cc}`。Track A **严禁**修改 `quest_guidance*`、`elevator.{h,cc}`、`mui_elevator.cc`、`quest_tracker.{h,cc}`。

### 3.2 低冲突共享清单文件（仅允许追加独立行）

- `engine/CMakeLists.txt`（追加各自 `.cc` 与测试目标，不重排他人行）
- `engine/src/settings.{h,cc}`、`engine/src/game_config.cc`（仅在各自注释块追加）
- `engine/files/ce.dat/text/{english,chinese,cht}/game/ce.msg`（严格按 2.1 号段追加）
- `tools/verify_release.py`（各自封装独立 `check_*()` 函数并在 `main()` 末尾调用）
- `engine/src/dev_autotest.cc`（各自新增独立命名剧本函数，不改对方剧本）

### 3.3 高注意力的 5 个共享融合文件（Thin-Hook 契约）

以下 5 个文件两边都会触及，**必须严格遵守“数据服务 + 薄挂钩”规则**。Track B 在这些文件中的所有改动必须用成对注释 `// [QUEST_GUIDANCE_HOOK:BEGIN]` / `// [QUEST_GUIDANCE_HOOK:END]` 明确包裹，单处原则上不超过 15 行，且**不得修改周边布局结构与既有配色方案**：

| 共享文件 | Track A 职责 | Track B 薄挂钩职责（≤15 行/处） |
| :--- | :--- | :--- |
| `engine/src/map_hints.cc` | 原则上不改动（保持世界叠加层入口） | 在 `MapHintsScreen::build` 中调用 `questGuidanceDrawWorldOverlay(ui)`（1 行） |
| `engine/src/exploration_ux.{h,cc}` | 将右上小地图折叠为雷达扣、调整探索浮层样式 | ① 在 `RichMarkerCategory` 尾部追加任务枚举；② 在 `explorationUxCollectRichMapMarkers` 末尾调用 `questGuidanceAppendMapMarkers(...)`；③ 在小地图与自动地图绘制尾部调用 `questGuidanceDrawMapOverlay(...)` |
| `engine/src/mui_pipboy.cc` | 重构哔哔小子复古机箱、手风琴与筛选胶囊 | 在 `PipboyScreen::drawQuestCardsList` 借助 `questTrackerPromotePrimaryPin(questKey)`（或既有置顶顺序 `[0]`）提供“设为主追踪”交互薄钩子 |
| `engine/src/mui_worldmap.cc` | 可选微调大地图视觉与边栏皮肤 | 查询 `questGuidanceGetPrimaryWorldmapTarget()` 优先高亮当前任务阶段目标城市与航向线（未启用时自动回退既有 `questTracker` 逻辑） |
| `engine/src/mui_preferences.cc` | 重构控制中心手风琴与三级披露结构 | 在掌机设置页挂载 3 个 `settings.handheld.quest_*` 独立开关（不改页面总结构；合并阶段由集成 Agent 归位至新版手风琴分组） |

---

## 四、跨轨稳定接口契约（Interface Contracts）

为保证两条线合并后视觉与交互天然融合，双方各自遵守以下接口不变量：

### 4.1 Track A 对 Track B 提供的稳定保证
1. **统一主题色读取**：继续保留 `muiTheme()` 与 `muiSkinPalette()`（`MuiThemePalette` 的 `warningAccent` / `phosphorPrimary` / `dangerRed` / `panelBg` 等语义字段），Track B 绘制 `!` / `?` / `◆` 与边缘罗盘时**全部读取主题语义色**，禁止写死荧光绿，从而在切换 Track A 的新 1998 复古主题（`RetroAuthentic`）时自动匹配暖磷光绿与古铜琥珀金。
2. **HUD 占位避让查询**：Track A 新增的任何常驻 HUD 控件（手机左侧滚花抽屉拉手、平板底部复古中控台、右上折叠雷达扣、左上 `HP/AC` 胶囊）必须同步登记到 `touchHudGetElementRect(id, &rect)`（或提供统一的 `touchHudCollectVisibleRects(std::vector<MuiRect>*)`），确保 Track B 的屏幕外边缘罗盘在掌机 / 手机 / 平板三端均零遮挡、零重叠。
3. **减弱动效尊重**：沿用 `muiReduceMotion()`，双方所有呼吸脉冲与滑轨动画均统一受其控制。

### 4.2 Track B 对 Track A 提供的稳定保证
1. **渲染期绝对只读**：`questGuidanceDrawWorldOverlay`、`questGuidanceAppendMapMarkers`、`questGuidanceGetPrimaryWorldmapTarget` 等所有被 MUI `build()` 调用的函数严格只读，零世界对象修改、零 `gMapLocalVars` 扩容、零堆分配热路径。
2. **主循环安全刷新**：状态轮询与对象绑定统一在主循环非渲染期（`questGuidanceUpdateFrame()`）执行，缓存仅保存 `int objectId`，绝不跨帧持有裸 `Object*`。
3. **无副作用降级**：当任务指引关闭或运行于非 HF 1.6.2D / 原版环境（总转换 Mod 触发 Fail-Closed 熔断）时，所有查询接口立即返回空结果，对 UI 与帧率零开销。

---

## 五、合并顺序与最终集成流程

### 5.1 推荐合并顺序（Track A 先合，Track B 后融）

1. **阶段 1**：Track A（`feat/retro-ui-redesign`）通过全套三端仿真/真机验收后，先合并至 `main`（不发版，版本号仍为 `v1.3.4`）。
2. **阶段 2**：Track B（`feat/quest-guidance`）在独立 worktree 中执行 `git rebase main`（或 `git merge main`），由 1 名 **Integration Agent** 完成 5 处 `// [QUEST_GUIDANCE_HOOK]` 与新版复古 UI 的视觉归位（预计半天内完成）：
   - `mui_preferences.cc`：3 项任务开关放入新版手风琴对应分组；
   - `exploration_ux.cc`：小地图任务标点接入新版右上雷达扣展开层；
   - `mui_pipboy.cc`：主追踪切换按钮复用新版黄铜胶囊样式；
   - `quest_guidance.cc`：边缘罗盘避让实测覆盖掌机/手机/平板三端新 HUD 占位。
3. **阶段 3**：合并 Track B 至 `main`，在单一收口提交中执行 `v1.4.0` 发布流程（同步 `VERSION` / `engine/VERSION`、全量 `ASan+UBSan` 单测 + `dev_autotest`、三端实机截图归档至 `docs/screenshots/v1.4.0/`、更新 `CHANGELOG.md` 与 `docs/BUILD_AND_TEST_REPORT.md`、执行 `python -B tools/verify_release.py --require-sha256` 并发布 GitHub Release）。

### 5.2 备选合并顺序（若 Track B 提前完成独立发版）

若 Track B 率先达到发布标准并希望先发一版：
- Track B 可先行合入 `main` 发版；
- Track A 在后续 `rebase main` 时，只需完整保留上述 5 个共享文件中用 `// [QUEST_GUIDANCE_HOOK:BEGIN/END]` 包裹的薄调用，即可无损继承全部任务指引能力。
