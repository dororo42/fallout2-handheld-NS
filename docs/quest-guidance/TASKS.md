# 四期「魔兽 + 老滚 5 式任务追踪与跨图导航」多 Agent 执行编排任务单（TASKS）

> **工作目录**：`../fallout2-handheld-quest`（分支 `feat/quest-guidance`，与主仓 `feat/retro-ui-redesign` 物理隔离）
> **上游必读**：[PARALLEL_TRACKS_CONTRACT.md](../PARALLEL_TRACKS_CONTRACT.md) · [SPEC.md](SPEC.md) · [BENCHMARK.md](BENCHMARK.md) · [RESEARCH.md](RESEARCH.md) · [START_PROMPT.md](START_PROMPT.md)
> **使用说明**：每张任务卡均为**独立可派发的原子 Agent Brief**。派发 Agent 时，要求其先读完本卡与上述文档的对应章节，**严格遵守允许改动白名单与禁区清单**，跑通卡内规定的全部 Benchmark 与验收命令后，**立即在下方「实时进度总板」将该项标记为 `[x]` 并附上提交哈希与 Benchmark 摘要**。

---

## 实时进度总板（完成一项标记一项）

> **更新规则**：仅当任务卡的全部验收命令与对应 `BENCHMARK.md` 指标（M1~M10）通过、且改动已提交至 `feat/quest-guidance` 后，才可将 `- [ ]` 改为 `- [x]`，并在行尾注明 `(<short-sha> · <关键指标>)`。

- [x] **`Wave 0`** — 双轨契约（`main` `4e604f1`）、独立 Worktree、正式规格 `SPEC.md` / `BENCHMARK.md` / `TASKS.md` / `START_PROMPT.md` 落盘
- [x] **`T1-A`** — Wave 1A：离线地图拓扑构建器 `tools/build_quest_guidance_db.py`、`00_script_portals.ini` 与 `map_portals.dat`（168/168 解析 0 错、204 剧情节点 100% 可达） (`9aa4ee1` · 168/168 maps 0 err, 528 edges, 183/183 HF162D & 143/143 Vanilla reachable 0 islands, 157-quest draft mined, --verify-bundled PASS)
- [x] **`T1-B`** — Wave 1B：无依赖 C++ 核心 `quest_guidance_logic.{h,cc}` + `quest_guidance_test.cc` + Tier 1 内存 Benchmark（`quest_guidance_benchmark.cc` + `quest_guidance_scenarios.ini`，B2/B3/B4 全绿） (`7609b81` · 28/28 ctest ASan+UBSan, B1 12/12, B2 57121 pairs 0 unreachable / 0.0206ms / 0-alloc, B3 14/14, B4 2000 fuzz 0 inv)
- [x] **`T2-A`** — Wave 2A：C++ 引擎绑定 `quest_guidance.{h,cc}`、只读 `LVAR` 探针、`objectId` 缓存、`elevator` 高亮、5 处薄挂钩与 `ce.msg` `1900..1949`（`ASan+UBSan` `ce_unit_tests` 全绿） (`a34df51` · fallout2-ce + 28/28 ctest ASan+UBSan PASS, 0 scriptGetLocalVar, 0 cross-frame Object*, 5 thin hooks marked, ce.msg 1900..1915 3-lang parity & 0 missing glyphs)
- [x] **`T2-B`** — Wave 2B：前五章 48 任务精校分片 `01_ch1_5_early.ini`（Tier 1 B1 `48/48` 100%、`IQ=2` 0 假叹号、Tier 3 `--verify-bundled` PASS） (`11688cc` · 48/48 Ch.1-5 quests [42 Vanilla+6 RPU], B1 48/48, IQ=2 0/40, B2 7887 queries 0 unreachable / 0.0098ms, B3 11/11 PASS, B4 2000 fuzz 0 inv, --verify-bundled PASS)
- [x] **`T3-A`** — Wave 3（硬卡点 Gate 1）：独立 Code Review + Tier 2 真实引擎无头内存注入 Benchmark `handheld_quest_guidance_bench`（真 `LVAR` 0 字节变、0 UAF、16:9 & `4:3` 碰撞==0、`SAVE.DAT` 0 污染） (`7aebc22` · fix `007035a` · audit 0 Track-A/0 scriptGetLocalVar/0 raw-Obj*, Tier 2 ASan+UBSan PASS: LVAR 0B, entity 100%, 0 UAF, 16:9 & 4:3 HUD overlap=0, SAVE.DAT 0 pollution, screenshots verified)
- [x] **`T4-A`** — Wave 4A：中西部区域 26 任务分片 `02_mid_west.ini`（蜥蜴城/破碎丘/瑞丁/15 & 13 号避难所，Tier 1 + Tier 3 PASS） (`1b564c2` · 26/26 Gecko/BH/Redding/V15+V13 [22 Vanilla+4 RPU], B1 26/26, IQ=2 0/20, B2 6214 queries 0 unreachable / 0.0117ms, B4 2000 fuzz 0 inv)
- [x] **`T4-B`** — Wave 4B：新里诺 & NCR 30 任务分片 `03_reno_ncr.ini`（四大家族互斥与游骑兵/奴隶主互斥，Tier 1 + Tier 3 PASS） (`3996862` · 30/30 New Reno+NCR [27 Vanilla+3 RPU], B1 30/30, IQ=2 0/23, B2 6931 queries 0 unreachable / 0.0085ms, B4 2000 fuzz 0 inv)
- [x] **`T4-C`** — Wave 4C：三番市 & 那瓦罗 27 任务分片 `04_sf_navarro.ini`（位掩码 32/64、油轮/潜艇与 4 电梯，Tier 1 + Tier 3 PASS） (`08be0fd` · 27/27 SF+Navarro [20 Vanilla+7 RPU], B1 27/27, IQ=2 0/18, B2 3346 queries 0 unreachable / 0.0114ms, B3 5/5 SF Elron 32/64 PASS, B4 2000 fuzz 0 inv)
- [x] **`T4-D`** — Wave 4D：RPU 扩展区 26 任务分片 `05_rpu_expansions.ini`（修道院/暗影部落/EPA，全标 `rpu_only=1`，Tier 1 + Tier 3 PASS） (`5524509` · 26/26 Abbey/Tribe/EPA [26/26 rpu_only=1], B1 26/26, IQ=2 0/18, B2 4780 queries 0 unreachable / 0.0095ms, B4 2000 fuzz 0 inv / Vanilla 0 OOB)
- [x] **`T5-A`** — Wave 5：全量 157 任务合并编译、`tools/verify_release.py` 门禁集成、全套 `M1..M10` Benchmark Scorecard 100% PASS (`28338f9` · 157/157 quests [111 Vanilla+46 RPU] 0 err/0 warn, 28/28 ctest ASan+UBSan, Tier1 M1 157/157 / M2 0 / M3 23422q 0 unreach maxHops 7 / M4 B3 14/14 0 skip & B4 2000 fuzz 0 inv / M5 0 OOB / M7 0.008246ms 0-alloc, Tier2 16:9 & 4:3 PASS [LVAR 0B, 0 UAF, HUD overlap=0.00, SAVE.DAT 0 pollution], script_serialization + Gradle testDebugUnitTest + verify_release --check-quest-guidance PASS, M10 0 Track-A)
- [ ] **`T6-MERGE`** — Wave 6（待 Track A 合入 `main` 后）：`rebase main`、5 处薄挂钩融入新版复古 UI 与统一发版准备

---

## 波次总览（Execution DAG）

| 波次 | 任务卡 | 并行度 | 依赖 | 角色 | 核心产出 |
| :-: | :--- | :---: | :---: | :--- | :--- |
| **Wave 1** | `T1-A` · `T1-B` | **2 路并行** | Wave 0 | 管线 Agent / C++ 内核 Agent | `build_quest_guidance_db.py` + `map_portals.dat` / `quest_guidance_logic.{h,cc}` + 单测全绿 |
| **Wave 2** | `T2-A` · `T2-B` | **2 路并行** | `T1-A` / `T1-B` | UI 渲染 Agent / 前五章数据 Agent | `quest_guidance.{h,cc}` + 5 处薄挂钩 + `ce.msg` / 前五章 48 任务精校分片 |
| **Wave 3** | `T3-A` | **串行硬门禁** | Wave 2 | **独立 QA & Code Reviewer** | 源码审查 + WSL2 ASan/WSLg 实景剧本 + Android 模拟器 `16:9`/`4:3` 截图验收 |
| **Wave 4** | `T4-A` · `T4-B` · `T4-C` · `T4-D` | **4 路并行** | **Wave 3 通过** | 4 名区域任务精校 Agent | 中后期 109 任务按 4 个独立 `.ini` 分片零冲突并行精校 |
| **Wave 5** | `T5-A` | **串行收口** | Wave 4 | 构建与发布验收 Agent | 编译全量 157 任务包 + 接入 `verify_release.py` 门禁 + 全量回归 |
| **Wave 6** | `T6-MERGE` | **最终融合** | Track A 合入 `main` | 集成融合 Agent | `rebase main`，将 5 处薄挂钩视觉融入新版复古 UI，统一发版 `v1.4.0` |

---

## Wave 1（骨架建设 — 2 路并行，0 文件重叠）

### 任务卡 `T1-A`：离线地图拓扑挖掘与任务库编译器

- **Agent 角色**：`Python Asset Pipeline Engineer`
- **前置阅读**：`docs/quest-guidance/SPEC.md`（第一、四节）、`docs/quest-guidance/RESEARCH.md`（第二、三节）、`tools/audit_hf162d.py`（复用 `DatArchive` / `parse_msg_file`）
- **允许写入文件白名单**：
  - `tools/build_quest_guidance_db.py`（新建）
  - `tools/quest_db_src/00_script_portals.ini`（新建：7 个非空孤岛入口边 + 8 个无大地图出口回程边）
  - `engine/files/ce.dat/quests/map_portals.dat`（由脚本生成）
- **严禁触碰**：`engine/src/*`、`engine/tests/*`、`tools/audit_hf162d.py`、`docs/ui-redesign/*`、`VERSION`
- **核心交付要求**：
  1. 支持 `--game-dir <dir>`、`--dump-draft <out_dir>`、`--build`、`--verify-bundled` 四个子模式，**代码内严禁硬编码本机绝对路径**；
  2. 完整复用源码实证的 `.map` 大端解析器：按 `(sid >> 24)` 读取脚本块、`destinationMap <= 0` 视为同图换层、合并 `elevator.cc` (0..23) + `mods/elevators.ini` (24..28 含 `Image` 按钮数继承) + `zselev01.int`/`zselev02.int` 空间电梯；
  3. 输出紧凑 ASCII 格式 `engine/files/ce.dat/quests/map_portals.dat`（含全部 168 图 `M` 城市映射与 `E` 门户边，并正确标注 RPU 地图/边 `rpu_only=1`）；
  4. 过程级扫描 `.int`（仅 `talk_p_proc`/`Node*` 等对话过程，过滤 `destroy`/`combat`/`damage`），按 `display_val`/`completed_val` 自动分离发包与交包候选、提取位域/智力/物品检查线索，为 Wave 2B/Wave 4 生成高准确度初稿（写入 `--dump-draft` 目录，不提交到仓库）；
  5. `--build` 自动合并并校验 `tools/quest_db_src/*.ini` 生成 `engine/files/ce.dat/quests/quest_guidance.ini`（当前若只有 `00_script_portals.ini` 则先生成带头注释的空有效表）；
  6. 内置静态 BFS 可达性证明：结合 `00_script_portals.ini` 后，断言 **204 个剧情节点中 0 个非空孤岛**，且 `modshit` / 英克雷 / `sfsub` 均有明确脱困脚本边。
- **验收命令（必须全通过）**：
  ```powershell
  python -m py_compile tools/build_quest_guidance_db.py
  python tools/build_quest_guidance_db.py --game-dir "<HF 1.6.2D 游戏目录>" --build
  python tools/build_quest_guidance_db.py --verify-bundled
  ```

---

### 任务卡 `T1-B`：C++ 纯逻辑内核 + Tier 1 纯内存 Benchmark 套件（TDD）

- **Agent 角色**：`C++ Core Logic & Benchmark Engineer`
- **前置阅读**：`docs/PARALLEL_TRACKS_CONTRACT.md`、`docs/quest-guidance/SPEC.md`（第二、三、四、五节）、`docs/quest-guidance/BENCHMARK.md`（第二节 Tier 1）、`engine/src/quest_tracker.{h,cc}`
- **允许写入文件白名单**：
  - `engine/src/quest_guidance_logic.h`（新建）
  - `engine/src/quest_guidance_logic.cc`（新建）
  - `engine/tests/quest_guidance_test.cc`（新建）
  - `engine/tests/quest_guidance_benchmark.cc`（新建：Tier 1 内存 Benchmark 主程序，实现 B1/B2/B3/B4 与 JSON/Scorecard 输出）
  - `engine/tests/quest_guidance_scenarios.ini`（新建：10 张首批声明式黄金场景卡）
  - `engine/CMakeLists.txt`（仅追加 `quest_guidance_logic.cc`、`quest_guidance_test` 与 `quest_guidance_benchmark` 测试目标）
- **严禁触碰**：所有 `mui_*.cc`、`touch_hud.*`、`hud_layout.*`、`exploration_ux.*`、`settings.*`、`ce.msg`、`VERSION`
- **核心交付要求**：
  1. `quest_guidance_logic.{h,cc}` **零 SDL / 零引擎全局依赖**（纯 C++17 STL），支持独立编译进单元测试与 Benchmark；
  2. **条件表达式编译与求值器**：完整支持 `()`、`!`、`&`、`|`，比较运算 `==/!=/<=/>=/</>`，原语 `gvar`/`mvar`/`lvar`/`stat`/`skill`/`item`/`perk`/`level`/`karma`/`time_hour`/`area_known`/`map_is`/`elev_is` 以及位掩码 `gvar_bit`/`gvar_nbit`/`mvar_bit`/`mvar_nbit`/`lvar_bit`/`lvar_nbit`（支持十进制与 `0x` 十六进制）；预编译为扁平 `ExprNode` 池，求值热路径零堆分配；
  3. **`map_portals.dat` 与 `quest_guidance.ini` 解析器**：容错处理空行/注释/CRLF，完整解析 `rpu_only`、多阶段 `stage1..stageN`、`failed_cond`、`town_enemy_gvar`、`hostile_lvar`、`mode (exact|multi_target|radius)`；
  4. **`MapGraph` BFS 多跳路由器**：支持同图同层直达、跨子图/跨楼层最短路（锁定条件边附加高权值 `+100` 且返回 `portalBlocked` 标志）、跨城回退最近 `WorldmapExit` 或脚本脱困边、输出 `elevatorId`/`elevatorLevel`、按 `QuestGuidanceProfile` 自动过滤 `rpu_only` 边；
  5. **任务状态机与单 NPC 多任务聚合器**：实现 5 态求值（Completed / Failed / Active-Stage / Available / Hidden）及严格优先级聚合（`TrackedTurnInGold` > `TurnInGoldQuestion` > `AvailableAmberExclaim` > `TrackedTargetDiamond` > `InProgressSilverQuestion`）；
  6. **Tier 1 内存 Benchmark（`quest_guidance_benchmark.cc` + `quest_guidance_scenarios.ini`）**：完整实现 `BENCHMARK.md` 第二节定义的 B1（全量任务 6 状态回放）、B2（全对全拓扑矩阵 + 单次 BFS `< 0.05 ms` + 稳态 0 堆分配断言）、B3（声明式场景卡驱动 + 10 张黄金卡）、B4（2,000 轮固定种子 Fuzz 5 条全局不变量）及 `--min-quests` / `--json-out` 参数。
- **验收命令（WSL2 Linux `ASan+UBSan` 必须全绿）**：
  ```bash
  cd engine
  cmake --build out/build/linux-asan --target quest_guidance_test quest_guidance_benchmark ce_unit_tests -j
  ctest --test-dir out/build/linux-asan -R "quest_guidance_test|quest_guidance_benchmark" --output-on-failure
  ctest --test-dir out/build/linux-asan --output-on-failure
  ```

---

## Wave 2（引擎接入 + 前五章 MVP 数据 — 2 路并行，0 文件重叠）

### 任务卡 `T2-A`：C++ 引擎绑定、四端渲染与 5 处薄挂钩

- **Agent 角色**：`C++ Engine & UI Integration Engineer`
- **依赖**：`T1-B` 验收通过
- **前置阅读**：`docs/PARALLEL_TRACKS_CONTRACT.md`（第三、四节）、`docs/quest-guidance/SPEC.md`（第二、三、五节）、`engine/src/{map_hints.cc,exploration_ux.h,mui_elevator.cc,mui_worldmap.cc,mui_pipboy.cc,mui_preferences.cc,text_object.h}`
- **允许写入文件白名单**：
  - `engine/src/quest_guidance.h`、`engine/src/quest_guidance.cc`（新建）
  - `engine/src/quest_tracker.{h,cc}`（仅新增 `questTrackerPromotePrimaryPin(int questKey)`）
  - `engine/src/elevator.{h,cc}`、`engine/src/mui_elevator.cc`、`engine/src/mui_screens.h`（仅扩展 `MuiElevatorView::recommendedLevel` 并绘制按钮旁 `◆`）
  - **5 处薄挂钩文件**（所有改动必须用 `// [QUEST_GUIDANCE_HOOK:BEGIN]` / `// [QUEST_GUIDANCE_HOOK:END]` 包裹，绝不改周边布局与配色）：
    - `engine/src/map_hints.cc`
    - `engine/src/exploration_ux.{h,cc}`
    - `engine/src/mui_pipboy.cc`
    - `engine/src/mui_worldmap.cc`
    - `engine/src/mui_preferences.cc`
  - **共享追加文件**：
    - `engine/src/game.cc` / `loadsave.cc` / `map.cc`（仅生命周期钩子 `Init`/`Reset`/`OnGameLoaded`/`UpdateFrame`）
    - `engine/src/settings.{h,cc}`、`engine/src/game_config.cc`（仅在 Track B 注释块追加 `quest_overhead_markers` / `quest_compass_tracker` / `quest_auto_track_new`）
    - `engine/files/ce.dat/text/{english,chinese,cht}/game/ce.msg`（**严格仅用 ID `1900..1949`**）
    - `engine/CMakeLists.txt`（追加 `quest_guidance.cc`）
- **严禁触碰**：`mui_skin.*`、`mui_mainmenu.cc`、`mui_inventory.cc`、`mui_character.cc`、`mui_game_dialog.cc`、`mui_barter.cc`、`mui_radial.cc`、`hud_layout.*`、`touch_hud.*`、`tools/quest_db_src/*`、`VERSION`
- **核心交付要求**：
  1. 实现零副作用 `questPeekObjectLvar()`（绝不调用 `scriptGetLocalVar()`）；实现 `detectGameProfile()`（仅放行 `Fo2Hf162dRpu` 与 `Fo2Vanilla`，其余返回 `Unsupported` 静默）；
  2. 实现 `200 ms` 节流刷新与按 `objectId` 存储的渲染缓存（绝不跨帧保留裸 `Object*`）；支持 `multi_target` 最近存活目标与剩余计数、`radius` 反剧透区域圈与入圈轻提示；
  3. 完整实现四端渲染：NPC 头顶固定 `18 dp` `!`/`?`（调用 `textObjectGetView` 避让浮动台词、进战瞬间隐藏）、目标/门户 `◆` 与动态避让 `touchHudGetElementRect()` 的屏幕外边缘罗盘、小地图/自动地图任务图层与搜索圈、电梯推荐楼层标亮、大地图阶段城信标与未解锁城防剧透保护；颜色全部取自 `muiTheme()` / `muiSkinPalette()` 并尊重 `muiReduceMotion()`；
  4. 在 `quest_guidance_test.cc` 补齐 `questPeekObjectLvar` 内存字节零变化不变量验证。
- **验收命令（必须全通过）**：
  ```bash
  cd engine
  cmake --build out/build/linux-asan --target fallout2-ce ce_unit_tests -j
  ctest --test-dir out/build/linux-asan --output-on-failure
  ```
  同时确认 `cjk_font_coverage_test`、`chinese_ui_localization_test`、`message_dbcs_test` 全部通过（0 缺字、0 Big5 `0x7D` 冲突）。

---

### 任务卡 `T2-B`：前五章标杆任务库精校（48 任务 MVP）

- **Agent 角色**：`Fallout 2 Quest Data Engineer (Early Game Ch.1-5)`
- **依赖**：`T1-A` 验收通过
- **前置阅读**：`docs/quest-guidance/SPEC.md`（第四节 Schema）、`docs/辐射2_HF162D_全地图全分支真实攻略集.md`（第 1–5 章）及 `T1-A` 导出的过程级初稿
- **允许写入文件白名单**：
  - `tools/quest_db_src/01_ch1_5_early.ini`（新建）
  - `tools/quest_db_src/00_script_portals.ini`（仅补充前五章实测发现的新脚本门户边）
  - `engine/files/ce.dat/quests/quest_guidance.ini`（仅通过 `build_quest_guidance_db.py --build` 生成）
- **严禁触碰**：`engine/src/*`、`engine/tests/*`、`VERSION`
- **核心交付要求**：
  1. 完整覆盖前五章 `quests.txt` 全部 **48 个任务**：阿罗由 (`1500`, 5)、丹恩城 (`1501`, 13，含 RPU 孤儿院 `rpu_only=1`)、克拉马斯 (`1502`, 7)、摩多克+鬼农场 (`1503`, 10)、地下掩体市 (`1504`, 13)；
  2. 每条任务均对照 `.int` 字节码与攻略集逐项核实：
     - `giver_cond` 精确补齐智力门禁（`stat(4)>=4`）、位域前置（`gvar_bit`/`gvar_nbit`）与城镇/个人敌对屏蔽（`town_enemy_gvar`、`hostile_lvar`）；复杂隐藏任务严格省略 `giver_cond`；
     - 显式填写 `failed_cond` 屏蔽失败/互斥分支；
     - 收集交付类任务补齐 `item(PID)>=K` 触发动态亮金 `?`；
     - 调查类任务（如鬼农场尸体线索、丹恩城教堂侦查）配置反剧透 `radius` 模式；
     - 多阶段共享 GVAR 任务链（如 `GVAR 101/371/454/529/631/693`）阶段边界衔接严密无重叠；
  3. 跑通 `build_quest_guidance_db.py --build`、`--verify-bundled` 零警告通过，并通过 **Tier 1 内存 Benchmark（`--min-quests 48`）** B1 `48/48` (100%)、M2 `0` 假叹号与 B3 黄金场景卡全绿。

---

## Wave 3（硬卡点 Gate 1 — 独立审查与 MVP 实景验收）

### 任务卡 `T3-A`：独立 Code Review + Tier 2 真实引擎无头内存注入 Benchmark

- **Agent 角色**：`Independent QA & Code Reviewer`（**必须由未参与 Wave 1–2 编码的全新 Agent 担任**）
- **依赖**：`T2-A` 与 `T2-B` 均已完成
- **允许写入文件白名单**：
  - `engine/src/dev_autotest.cc`（新增 Tier 2 无头内存注入剧本 `handheld_quest_guidance_bench`）
  - 审查发现的缺陷清单直接回传修复（如轻微 bug 可在复核轮修复）
- **核心审查与验收清单（对照 `BENCHMARK.md` 第三、四节，全部通过才能放行 Wave 4）**：
  1. **契约合规审计（M10）**：执行 `git diff --stat main..HEAD`，核实**未触碰任何 Track A 独占文件**、5 个共享文件内全部带有 `// [QUEST_GUIDANCE_HOOK]` 边界标记、`ce.msg` ID 全部位于 `1900..1949`、`VERSION`/`CHANGELOG.md` 未被改动；
  2. **内存与只读红线审计（M6/M7）**：确认零 `scriptGetLocalVar()` 调用、零跨帧裸 `Object*` 缓存、渲染期零堆分配；
  3. **Tier 2 真实引擎无头内存注入 Benchmark（`handheld_quest_guidance_bench`，WSLg `ASan+UBSan`）**：
     - 完整落实 `BENCHMARK.md` 第三节 5 大自动阶段：真 `gMapLocalVars` 字节级 `memcmp == 0`、真地图活体实体 100% 绑定、`IQ=2` 零假叹号、收集物品动态变金 `?`、毒洞多跳电梯接力与推荐层标亮、进战隐藏、`destroy_object` 0 UAF、`SAVE.DAT` 0 污染；
     - `1920×1080` 与 `640×480` 双分辨率下代码强断言边缘罗盘与 `touchHudGetElementRect()` 交集面积 `== 0`，并自动落盘关键验收截图至临时目录供快速目视复核。

---

## Wave 4（中后期 109 任务四路并行精校 — 0 冲突分片）

> **准入条件**：`T3-A` 全部通过，Schema 与渲染行为冻结不再大改。
> 4 个数据 Agent 并行编写各自独占分片，全部基于 `T1-A` 过程级初稿 + `docs/辐射2_HF162D_全地图全分支真实攻略集.md` + `.int` 校验：

| 任务卡 | 独占写入分片文件 | 负责区域与任务数 | 特殊注意事项 |
| :--- | :--- | :--- | :--- |
| **`T4-A`** | `tools/quest_db_src/02_mid_west.ini` | 蜥蜴城 (7) + 破碎丘 (7) + 瑞丁 (6) + 15/13 号避难所 (6) = **26 条** | 蜥蜴城 `GVAR 82` 与掩体市联动；破碎丘阴谋调查用 `radius`；瑞丁/避难所多层电梯校验 |
| **`T4-B`** | `tools/quest_db_src/03_reno_ncr.ini` | 新里诺 (16) + NCR (14) = **30 条** | **重点**：新里诺四大家族互斥 `failed_cond` 与位域 `GVAR_NEW_RENO_FLAG_1..3`；理查德之死推理用 `radius`；NCR 游骑兵 vs 奴隶贩子互斥 |
| **`T4-C`** | `tools/quest_db_src/04_sf_navarro.ini` | 三番市 (24) + 那瓦罗 (3) = **27 条** | 三番市 `GVAR 366` (位掩码 `32/64`)、始族 vs 哈伯教互斥、油轮/潜艇脚本边；那瓦罗 4 部电梯精确匹配 |
| **`T4-D`** | `tools/quest_db_src/05_rpu_expansions.ini` | 修道院 (9) + 暗影部落 (9) + EPA (8) = **26 条** | **全部条目必须标 `rpu_only=1`**；EPA 自定义电梯 `24/25/28` 与多层子图核对 |

**每张分片卡验收命令**：
```powershell
python tools/build_quest_guidance_db.py --game-dir "<HF 1.6.2D 游戏目录>" --build --only-fragment "<对应分片>"
```
同时在 WSL2 中对合并后的分片运行 `quest_guidance_benchmark` 确认新增任务 B1 通过率 `100%`、M2 `0` 假叹号。

---

## Wave 5（全量静态门禁收口）

### 任务卡 `T5-A`：合并全量 157 任务库与接入 `verify_release.py`

- **Agent 角色**：`Build & Release Verification Engineer`
- **依赖**：`T4-A` ~ `T4-D` 全部完成
- **允许写入文件白名单**：
  - `engine/files/ce.dat/quests/quest_guidance.ini`（全量编译产物）
  - `engine/files/ce.dat/quests/map_portals.dat`（如需补充最终脚本边）
  - `tools/verify_release.py`（仅新增独立函数 `check_quest_guidance_assets()` 并在 `main()` 调用）
- **核心交付要求**：
  1. 执行全量 `build_quest_guidance_db.py --build`，断言 `157/157` 条 `quests.txt` 任务全覆盖、所有 `map_id`/`city_id`/`script_index`/`gvar`/`tile` 有效、全任务所有阶段从城市入口 BFS 达标（**0 孤岛**）；
  2. 在 `tools/verify_release.py` 增加离线门禁：校验 APK 内 `assets/ce.dat/quests/{map_portals.dat,quest_guidance.ini}` 完整非空、格式合法、`ce.msg` 零缺字与 `1900..1949` 三语对齐；
  3. 跑通全套 WSL2 `ASan+UBSan` `ce_unit_tests` + **Tier 1 Benchmark（`--min-quests 157`，B1 `157/157` 100%、B2/B3/B4 全绿）** + **Tier 2 WSLg 内存注入 Benchmark（`handheld_quest_guidance_bench`）** + `script_serialization_test.py` + Gradle `:app:testDebugUnitTest` + `verify_release.py`，并输出完整 `M1..M10` Benchmark Scorecard 汇总表。

---

## Wave 6（双轨最终融合 — Track A 合入 `main` 后执行）

### 任务卡 `T6-MERGE`：双轨无痛合并与统一发版准备

- **Agent 角色**：`Integration Engineer`
- **依赖**：Track A（`feat/retro-ui-redesign`）已合并至 `main` 且 Track B Wave 5 全绿
- **执行步骤**：
  1. 在 `../fallout2-handheld-quest` 执行 `git rebase main`（按契约隔离，冲突仅限于 `CMakeLists.txt`/`settings.*`/`game_config.cc` 末尾行与 5 处 `// [QUEST_GUIDANCE_HOOK]`）；
  2. 将 5 处薄挂钩优雅融入新版复古 UI：
     - `mui_preferences.cc`：3 个任务开关放入新版手风琴对应分组；
     - `exploration_ux.cc`：小地图任务标点/搜索圈接入新版右上雷达扣展开层；
     - `mui_pipboy.cc`：主追踪按钮适配新版复古黄铜胶囊；
     - `quest_guidance.cc`：验证边缘罗盘在掌机 / 手机（左抽屉拉手）/ 平板（底部中控台）三端新 HUD 下的避让表现；
     - `mui_worldmap.cc`：验证大地图主信标在新复古色板下的视觉对比度；
  3. 合并回 `main` 后，由发版提交统一升级 `VERSION` & `engine/VERSION`（如 `1.4.0`）、补齐三端截图归档至 `docs/screenshots/v1.4.0/`、更新 `CHANGELOG.md` 与 `docs/BUILD_AND_TEST_REPORT.md`，运行 `tools/build_apk.ps1` + `python -B tools/verify_release.py --require-sha256` 完成发版。
