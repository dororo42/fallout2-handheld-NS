# 四期任务指引与跨图导航 — `/goal` + `/swarm` 启动提示词模板

> **用法**：在独立 worktree 目录 `../fallout2-handheld-quest`（分支 `feat/quest-guidance`）的新会话中，配合 `/goal` 与 `/swarm` 粘贴下方提示词（将 `<HF162D_GAME_DIR>` 替换为本地已合并的 HF 1.6.2D 游戏目录路径），即可全自动按波次组织多 Agent 并行实施、每完成一项自动在 `docs/quest-guidance/TASKS.md` 打勾记录，并通过三层自动化内存 Benchmark 验收。

---

```text
/goal /swarm

我们在独立工作树 `../fallout2-handheld-quest` 的 `feat/quest-guidance` 分支上实施四期「魔兽 + 老滚 5 式真实任务追踪与跨图导航系统」。

【绝对约束与边界（必须严格遵守）】
1. 物理与分支隔离：所有编辑、编译与提交只在当前 `feat/quest-guidance` 工作树进行，严禁触碰主目录的 `feat/retro-ui-redesign` 分支及其独占文件（见 `docs/PARALLEL_TRACKS_CONTRACT.md`）。开发期严禁修改 `VERSION`、`engine/VERSION`、`CHANGELOG.md`。
2. 必读权威文档：开工前先通读以下 4 份文档，严格按其中的规格、Schema、文件白名单与门禁执行：
   - `docs/PARALLEL_TRACKS_CONTRACT.md`（文件所有权、ce.msg 号段 1900..1949、5 处薄挂钩标记 `// [QUEST_GUIDANCE_HOOK:BEGIN/END]`）
   - `docs/quest-guidance/SPEC.md`（正式架构规格与 6 条工程红线）
   - `docs/quest-guidance/BENCHMARK.md`（三层自动化内存 Benchmark 与 M1~M10 量化评分卡）
   - `docs/quest-guidance/TASKS.md`（Wave 1~5 原子任务卡与勾选进度板）
3. Mod 兼容范围锁定：仅支持 HF 1.6.2D（RPU 2.4.34）与原版《辐射 2》（单库双兼容，RPU 扩展标 `rpu_only=1`），其他 Mod 统一由启动 3 锚点指纹门禁 Fail-Closed 静默熔断，不做额外适配。本地 HF 1.6.2D 数据目录仅通过 CLI 参数 `--game-dir "<HF162D_GAME_DIR>"` 只读传入，严禁把本机绝对路径、用户名或受版权资产提交进 Git。
4. 完成一项标记一项（强制）：每完成一张任务卡（T1-A、T1-B、T2-A、T2-B、T3-A、T4-A、T4-B、T4-C、T4-D、T5-A），必须先跑通该卡对应的 Benchmark/验收命令并做一次干净的显式文件提交（严禁 `git add .`），然后立即更新 `docs/quest-guidance/TASKS.md` 顶部的「实时进度总板」将该项从 `- [ ]` 改为 `- [x]`，并附上提交哈希与关键 Benchmark 指标摘要。

【Swarm 波次编排指令】
按 `docs/quest-guidance/TASKS.md` 的 DAG 严格逐波推进，上一波硬门禁全绿才允许开下一波：
- Wave 1（2 名 Worker 并行，0 文件重叠）：
  - Worker `pipeline-eng`：执行 `T1-A`（`tools/build_quest_guidance_db.py`、`tools/quest_db_src/00_script_portals.ini`、`map_portals.dat`，验证 168/168 地图解析 0 错 & 204 剧情节点 100% 可达，并导出 157 任务过程级初稿到临时 scratch 目录）。
  - Worker `core-cpp`：执行 `T1-B`（无依赖 `quest_guidance_logic.{h,cc}` + `quest_guidance_test.cc` + Tier 1 内存 Benchmark `quest_guidance_benchmark.cc` 与 `quest_guidance_scenarios.ini`，WSL2 `ASan+UBSan` 全绿）。
- Wave 2（2 名 Worker 并行，0 文件重叠）：
  - Worker `ui-hook`：执行 `T2-A`（`quest_guidance.{h,cc}`、只读 `LVAR` 探针、`objectId` 安全缓存、`elevator` 高亮、5 处带标记薄挂钩、`ce.msg` `1900..1949`，WSL2 `ASan+UBSan` `fallout2-ce` + `ce_unit_tests` 全绿）。
  - Worker `quests-early`：执行 `T2-B`（精校 `tools/quest_db_src/01_ch1_5_early.ini` 前五章 48 任务，通过 Tier 1 Benchmark `--min-quests 48` 100% PASS 与 Tier 3 `--verify-bundled` PASS）。
- Wave 3（硬卡点 Gate 1 — 必须新派 1 名未参与 Wave 1-2 编码的独立 Worker `qa-reviewer`）：
  - 执行 `T3-A`：契约合规审查（0 Track A 越界改动、0 `scriptGetLocalVar`、0 跨帧裸 `Object*`）+ 实现并跑通 Tier 2 真实引擎无头内存注入 Benchmark `handheld_quest_guidance_bench`（WSL2 WSLg `ASan+UBSan`：真 `LVAR` 0 字节变化、实体 100% 绑定、`destroy_object` 0 UAF、16:9 与 `4:3 640×480` HUD 几何碰撞==0、`SAVE.DAT` 0 污染）+ 修复发现的全部阻塞问题。
- Wave 4（Wave 3 全绿后放行 — 4 名区域数据 Worker 并行写各自独立分片，0 冲突）：
  - Worker `quests-west` → `T4-A`（`02_mid_west.ini`，26 任务）
  - Worker `quests-reno` → `T4-B`（`03_reno_ncr.ini`，30 任务）
  - Worker `quests-sf` → `T4-C`（`04_sf_navarro.ini`，27 任务）
  - Worker `quests-rpu` → `T4-D`（`05_rpu_expansions.ini`，26 任务，全部标 `rpu_only=1`）
- Wave 5（收口 Worker `release-gate`）：
  - 执行 `T5-A`：全量编译 157 任务包、接入 `tools/verify_release.py` 静态校验、跑通全量 Tier 1（`--min-quests 157` 157/157 100%）、Tier 2（WSLg `ASan+UBSan` 全绿 + 自动导出 4~6 张 16:9/4:3 验收截图至本地临时目录供目视复核）与 Tier 3 全套门禁。

【最终目标完成条件（未全部满足不得结束）】
1. `docs/quest-guidance/TASKS.md` 中 `T1-A` 至 `T5-A` 全部标记为 `[x]`；
2. `docs/quest-guidance/BENCHMARK.md` 中的 M1~M10 全部 10 项量化指标 100% PASS，并输出完整 Benchmark Scorecard 汇总报告；
3. `git status` 干净、无未追踪临时文件、无本机路径/敏感信息泄漏、`git diff main..HEAD` 严格遵守 `docs/PARALLEL_TRACKS_CONTRACT.md`。
```
