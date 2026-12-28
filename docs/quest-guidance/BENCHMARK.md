# 四期任务指引与跨图导航系统 — 自动化内存 Benchmark 与验收标准（BENCHMARK）

> **所属轨道**：Track B（`feat/quest-guidance`）
> **配套文档**：[SPEC.md](SPEC.md) · [TASKS.md](TASKS.md) · [PARALLEL_TRACKS_CONTRACT.md](../PARALLEL_TRACKS_CONTRACT.md)
> **设计理念**：**零手动逐个跑图验证**。将 157 条任务的状态机、204 个剧情节点的跨图路由、真实引擎内存对象、只读不变量与 UI 几何零重叠全部编码为**可重复执行的内存场景 Benchmark**，输出确定性量化评分卡（Scorecard）；所有 Wave 交付与合并必须 100% 达标才允许放行。

---

## 一、三层自动化 Benchmark 体系总览

| 层级 | 名称与载体 | 运行环境与耗时 | 核心覆盖范围 | 适用门禁阶段 |
| :-: | :--- | :--- | :--- | :--- |
| **Tier 1** | **纯内存全量 Benchmark**<br>`engine/tests/quest_guidance_benchmark.cc`<br>`engine/tests/quest_guidance_scenarios.ini` | WSL2 Linux `ASan+UBSan`<br>**`< 1 秒`** | 加载真实 `map_portals.dat` + `quest_guidance.ini`：全量任务生命周期回放（B1）、~50,000 路由矩阵与性能/零分配测试（B2）、黄金场景卡（B3）、2,000 轮随机 Fuzz（B4） | `T1-B` / `T2-B` / `T3-A` / `T4-*` / `T5-A` |
| **Tier 2** | **真实引擎无头内存注入 Benchmark**<br>`dev_autotest.cc` (`handheld_quest_guidance_bench`) | WSLg Offscreen `ASan+UBSan` + 真实 HF 1.6.2D 资产<br>**`~15 秒`** | 内存直接瞬移/注入 GVAR/属性/物品/进战：真 `LVAR` 字节级零副作用校验、真 `.map` 活体绑定率、真 `destroy_object` 防 UAF、真 `SAVE.DAT` 纯净度、16:9 & `4:3 640×480` UI 几何碰撞==0 + 自动截图 | `T3-A` / `T5-A` / `T6-MERGE` |
| **Tier 3** | **离线静态完整性与发版门禁**<br>`tools/build_quest_guidance_db.py --verify-bundled`<br>`tools/verify_release.py` | 任意 Python 3（无需运行游戏）<br>**`< 2 秒`** | 全量 ID 合法性（`map`/`city`/`script`/`pid`/`gvar`/`tile`）、原版子集兼容性、全阶段 BFS 0 孤岛证明、`ce.msg` `1900..1949` 三语对齐 / 0 缺字 / 0 CP950 `0x7D` | `T1-A` / `T2-B` / `T4-*` / `T5-A` |

---

## 二、Tier 1：纯内存全量 Benchmark 详细规格

构建为独立 CTest 目标 **`quest_guidance_benchmark`**（链接 `quest_guidance_logic.cc`，零 SDL / 零引擎全局依赖），支持命令行参数：
```bash
./out/build/linux-asan/quest_guidance_benchmark \
  --portals files/ce.dat/quests/map_portals.dat \
  --quests  files/ce.dat/quests/quest_guidance.ini \
  --scenarios tests/quest_guidance_scenarios.ini \
  --min-quests 48 \
  --json-out /tmp/qg_bench_report.json
```
（Wave 2B/3 传 `--min-quests 48`；Wave 5 全量收口传 `--min-quests 157`。）

### 2.1 Suite B1：全量任务生命周期自动回放（All-Quest Lifecycle Replay）

对 `quest_guidance.ini` 中每一条任务 `Q`，在内存 `MockQuestWorld` 中自动合成并依次执行 **6 个状态快照**：

1. **S0（正常未接）**：`IQ=6`，城镇友善（`town_enemy_gvar=0`、`hostile_lvar=0`），`gvar=0`，所有未配置前置设为满足态 → 若 `Q` 声明了 `giver_cond`，断言发包 NPC 唯一获得 `AvailableAmberExclaim (!)`；若省略 `giver_cond`（保守隐藏任务），断言输出 `None`。
2. **S0-IQ2（弱智防假叹号）**：内存设置 `STAT_IQ = 2` → 若 `Q.giver_cond` 含 `stat(4)>=4`（或等效高智力门禁），断言发包 NPC 输出严格为 `None`（**0 假叹号**）。
3. **S0-Hostile/Dead（敌对与死亡瞬清）**：分别设置 `town_enemy_gvar=1`、`lvar(hostile_lvar)=1`、`npc.dead=true`、`inCombat=true` → 4 种情况全部断言输出 `None`。
4. **S0-Failed（失败/互斥锁死）**：若 `Q` 声明 `failed_cond`，激活对应失败条件（含位域置位）→ 断言输出 `None` 且不产出活跃导航目标。
5. **S1..SK（逐阶段跃迁 + 物品动态变金 `?` + 跨图路由）**：
   - 对每个 `stageN`：将 `gvar` 置为激活该阶段的值，验证：
     - 若存在 `item(PID)>=K` 交付条件：持有 `K-1` 时交包人显示 `InProgressSilverQuestion`（灰 `?`），内存改为 `K` 后瞬间翻转为 `TurnInGoldQuestion` / `TrackedTurnInGold`（亮金 `?`）；
     - 将玩家分别置于 **同图同层**、**同城异层/异子图**、**远城（如阿罗由 `map=4`）** 三种位置并把 `Q` 设为当前主追踪，验证路由器分别返回：`DirectTarget / MultiTarget / RadiusZone`、合法 `PortalEdge`（含电梯 `elevatorId/elevatorLevel`）、以及 `WorldmapExit + WorldmapTarget(stage_city)`；
     - 当 `area_known(stage_city) == false` 时，断言 `WorldmapGuidanceTarget::cityKnown == false`（防剧透生效）。
6. **S-Done（已完成）**：将 `gvar` 置为 `completed_val`（或满足 `completed_cond`）→ 断言 `!`/`?`/主追踪全部清零。

### 2.2 Suite B2：全对全拓扑矩阵与性能/零分配基准（All-Pairs Topology Bench）

- 在内存中用 `map_portals.dat` 枚举全部剧情节点 `(fromMap, fromElev)` 到全部已配置任务阶段 `(targetMap, targetElev)` 的组合（全量约 `204 × ~250 ≈ 51,000` 次路由查询）：
  - 断言：**0 不可达、0 环路死循环、最大跳数 ≤ 12**；
  - 断言：凡返回的 `firstEdge.kind == Elevator`，均满足 `0 <= elevatorId <= 28` 且 `0 <= elevatorLevel < 4`；
  - 条件门户边测试：当存在备选解锁路时，锁定边（`edge_cond == false`）必须被绕过；当锁定边为唯一通路时，必须返回 `portalBlocked == true`；
- **性能与零堆分配门槛**：
  - 全对全 BFS 平均单次耗时 **`< 0.05 ms`**（`ASan+UBSan` 构建下）；
  - 连续执行 1,000 次 `evaluateCached()` 稳态刷新，断言所有复用缓冲容量不发生增长（热路径 **0 堆分配**）。

### 2.3 Suite B3：声明式「黄金场景卡」测试集（`engine/tests/quest_guidance_scenarios.ini`）

面向经典高危与易回归案例的声明式内存快照测试集（新增回归场景只需追加 10 行 INI，无需改 C++ 驱动）：

```ini
[Scenario.KlamathSmiley_IQ2_NoFalseExclaim]
profile=hf162d
cur_map=9
cur_elev=0
stat.4=2
gvar.197=0
npc.1=script:76,pid:16777269,tile:18492,alive:1
expect_npc.1=None

[Scenario.KlamathSmiley_MultiHop_ToToxicCaves]
profile=hf162d
cur_map=12
cur_elev=0
gvar.197=1
primary_quest=1502:197
expect_route_kind=LadderDown
expect_route_next_map=12
expect_route_next_elev=1

[Scenario.VanillaProfile_SkipsRpuOnly]
profile=vanilla
cur_map=151
cur_elev=0
expect_active_quests_rpu=0
expect_oob_count=0

[Scenario.OtherMod_FailClosed]
profile=unsupported
cur_map=9
cur_elev=0
gvar.197=0
npc.1=script:76,pid:16777269,tile:18492,alive:1
expect_enabled=0
expect_npc.1=None
```

**首批强制覆盖的 10 张黄金场景卡**：
1. `KlamathSmiley_IQ2_NoFalseExclaim`（低智力零假叹号）
2. `KlamathSmiley_MultiHop_KlamathToToxicCaves`（城内出城 → 毒洞地表下梯 → 地下室目标 + 电梯层标亮）
3. `DenGangwar_SharedGvar454_4Stages`（共享 GVAR 4 阶段衔接无串台）
4. `ModocGhostFarm_RadiusAntiSpoiler`（反剧透 `radius` 搜索圈不钉真凶）
5. `CollectItem_SilverToGoldFlip`（持有数量 `K-1` → `K` 动态切换亮金 `?`）
6. `MultiQuestSameNpc_PriorityArbitration`（单 NPC 并发多任务优先级裁决）
7. `NewReno_FamilyBitmask_FailedHide`（位掩码互斥与失败态彻底隐标）
8. `SanFran_Elron_Bitmask32_64`（位掩码任务阈值 `32/64` 判定）
9. `VanillaProfile_SkipsRpuOnly`（原版 `151` 图 / `1303` 脚本过滤全部 `rpu_only=1` 条目且 0 越界）
10. `OtherMod_FailClosed`（非原版 / 非 HF 1.6.2D 指纹全面静默熔断）

### 2.4 Suite B4：2,000 轮属性模糊测试（Property Fuzzing）

使用固定随机种子（确保 100% 可复现）执行 2,000 轮随机状态扰动，每轮强断言 5 条全局不变量：
- **`INV-1`（战时零干扰）**：`inCombat == true` 时，任意 NPC 徽标恒为 `None`、世界罗盘不显示；
- **`INV-2`（死敌零误报）**：任意 `dead == true`、`hostile == true` 或 `town_enemy_gvar != 0` 的 NPC 徽标恒为 `None`；
- **`INV-3`（终态零残留）**：满足 `completed_cond` 或 `failed_cond` 的任务绝不贡献任何 `!`/`?`/`◆`；
- **`INV-4`（原版界限安全）**：`Fo2Vanilla` 下任意输出的 `mapId < 151` 且 `scriptIndex < 1303`；
- **`INV-5`（容错防崩）**：向表达式解析器投喂随机截断、超深括号、非法字符与溢出整数，0 崩溃、0 越界、0 死循环。

---

## 三、Tier 2：真实引擎无头内存注入 Benchmark（`handheld_quest_guidance_bench`）

在 `engine/src/dev_autotest.cc` 中实现无头实景剧本 `handheld_quest_guidance_bench`，运行于 WSLg Offscreen `ASan+UBSan` + 真实 HF 1.6.2D 数据目录（完全自动化，零人工点击）：

### 3.1 自动执行步骤与硬断言
1. **阶段 1 — 指纹识别与真 `LVAR` 零副作用字节级校验**：
   - 验证启动后 `questGuidanceGetActiveProfile() == Fo2Hf162dRpu`；
   - 通过 `mapLoadById(MAP_KLAMATH_1)` 进入克拉马斯市中心；
   - 快照 `gMapLocalVarsLength` 及整块 `gMapLocalVars[0..len-1]` 字节数组；
   - 连续调用 `questGuidanceUpdateFrame()` 与 10 帧 `renderPresent()`；
   - **强断言**：`gMapLocalVarsLength` 与整块内存 `memcmp == 0`（0 扩容、0 写入）。
2. **阶段 2 — 真地图实体绑定与低智力零假叹号**：
   - 内存检查克拉马斯（`9`）、阿罗由（`4`）、丹恩城（`6`/`7`）、摩多克（`18`）、掩体市（`15`/`16`）加载后的真实 `Object` 链表，验证对应章节任务配置的活体 `(script_index, pid)` 绑定命中率 **100%**；
   - 内存写入 `critterSetBaseStat(gDude, STAT_IQ, 2)`，刷新后断言 `kcardin.int`（`76`）头顶徽标为 `None`；恢复 `IQ=6` 后断言恢复为 `AvailableAmberExclaim (!)`。
3. **阶段 3 — 收集品动态变金 `?` 与毒洞多跳电梯接力**：
   - 内存设置 `gGameGlobalVars[197] = 1` 并调用 `questTrackerPromotePrimaryPin(...)` 设为主追踪；
   - 依次瞬移至克拉马斯（验证指西出口）、毒洞 0 层（验证指下梯）、毒洞 1 层（验证推荐电梯层高亮 `questGuidanceGetRecommendedElevatorLevel(13)`）；
   - 内存通过 `itemAddForce` 给予收集类任务物品，断言目标 NPC 徽标由银 `?` 翻转为亮金 `?`。
4. **阶段 4 — 进战隐藏与 `destroy_object` 防 UAF 压测**：
   - 触发战斗状态，断言头顶渲染计数与罗盘绘制计数均为 `0`；
   - 脱战刷新缓存后，直接销毁一名带 `!` 的 NPC 对象，立刻连续渲染 5 帧，在 `ASan+UBSan` 下验证 **0 UAF、0 崩溃**。
5. **阶段 5 — UI 几何零重叠 & `SAVE.DAT` 纯净度 & 自动截图**：
   - 分别在 `1920×1080`（16:9 掌机）与 `640×480`（4:3 小屏）下收集当帧边缘罗盘矩形与全部 `touchHudGetElementRect(...)` 矩形，代码强断言 **交集面积 == 0**；
   - 验证存在浮动台词时对应 NPC 徽标自动应用避让透明度/偏移；
   - 执行存盘并断言扩展状态仅落盘于 `handheld_meta.ini`、`SAVE.DAT` 零额外污染；
   - 自动导出 4~6 张关键场景截图至指定临时输出目录供人工快速目视复核。

---

## 四、统一量化验收评分卡（Benchmark Scorecard）

所有 Wave 交付报告与最终验收必须附上以下量化指标，**任意一项未达标即判定 `FAIL` 并打回修复**：

| # | 验收指标 | 层级 | 强制门槛（Pass Gate） |
| :-: | :--- | :---: | :--- |
| **M1** | 全量任务生命周期回放通过率 | Tier 1 (B1) | Phase C: **`48/48` (100%)**；Phase D: **`157/157` (100%)** |
| **M2** | 低智力（`IQ=2`）假叹号数 | Tier 1 + Tier 2 | **`0`** |
| **M3** | 全图/全阶段路由可达率 | Tier 1 (B2) + Tier 3 | 204 剧情节点 **`100%`**（0 孤岛）；~50,000 路由查询 **`0 失败`** |
| **M4** | 黄金场景卡 & 2,000 轮 Fuzz | Tier 1 (B3/B4) | 场景卡 **`100% PASS`**；Fuzz **`0 违背不变量`** |
| **M5** | 原版兼容与非 FO2 熔断 | Tier 1 + Tier 2 | `Fo2Vanilla` **`0 越界`**；`Unsupported` **`0 标点 / 0 报错`** |
| **M6** | 真 `LVAR` 零副作用 & 防 UAF | Tier 2 (`ASan+UBSan`) | `gMapLocalVars` 变化 **`0 字节`**；销毁目标后 **`0 ASan/UBSan 报错`** |
| **M7** | 性能与零分配红线 | Tier 1 (B2) | 单次 BFS **`< 0.05 ms`**；稳态刷新 **`0 堆分配`** |
| **M8** | UI 几何零重叠 & `SAVE.DAT` 纯净 | Tier 2 | 16:9 与 `4:3 640×480` 罗盘与 HUD 交集 **`== 0`**；`SAVE.DAT` **`0 污染`** |
| **M9** | 三语本地化与静态门禁 | Tier 3 | `ce.msg` `1900..1949` **`0 缺字 / 0 CP950 0x7D`**；`verify_release.py` **`PASS`** |
| **M10** | 双轨并行契约合规 | Git Diff | **`0`** Track A 独占文件改动；5 个共享文件全带 `// [QUEST_GUIDANCE_HOOK]` 标记 |
