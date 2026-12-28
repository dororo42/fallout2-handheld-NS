# 四期「魔兽 + 老滚 5 式真实任务追踪与跨图导航系统」深度技术调研报告

> **所在分支**：`feat/quest-guidance`（基于 `v1.3.4` + `docs/PARALLEL_TRACKS_CONTRACT.md`）
> **调研对象**：`engine/src/` 底层 C++ 引擎源码 + HF 1.6.2D（RPU 2.4.34 + 拓展队友 + 掌机修复包）全量 32 层虚拟文件系统资产（168 张有效 `.map`、1,520 份 `.int` 字节码、`quests.txt` / `maps.txt` / `city.txt` / `VAULT13.GAM` / `elevators.ini`）
> **调研目标**：在动手编码前，对前期初始草案（已归档于 [ARCHIVE_INITIAL_DRAFT.md](ARCHIVE_INITIAL_DRAFT.md)）中的所有关键前提、二进制协议、脚本语义、跨图拓扑、多 Mod 兼容性、渲染管线与性能边界完成**源码级 + 全量实测数据级**双重验证，产出正式规格书 [SPEC.md](SPEC.md) 与多 Agent 执行任务单 [TASKS.md](TASKS.md)。

---

## 一、核心调研结论摘要（Executive Summary）

本次全量源码审计与 HF 1.6.2D 资产实证扫描共获得 **6 项决定性结论**，并直接纠偏了前期草案中的 **7 处关键盲区/偏差**：

1. **全图静态拓扑自动化可行性极高（90.7% 自动连通）**：
   - 在修正引擎真实楼梯/梯子同图规则（`destinationMap <= 0`）与 `elevators.ini` `Image` 继承规则后，仅通过自动化解析全部 **168 张 `.map`** + **`elevator.cc`（0..23）** + **`mods/elevators.ini`（24..28）**，即可自动提取 **256 个活跃 `(map, elev)` 节点**与 **566 条静态有向门户边**。
   - **204 个剧情节点中 185 个（90.7%）天然连通**；剔除 12 个无生物无脚本的空楼层后，全游戏仅剩 **7 个非空孤岛节点**与 **8 个无静态世界大地图出口的剧情节点**（主要是英克雷钻井平台 6 图、摩多克旱厕与 RPU 潜艇），补边工作量极低且完全可控。
2. **过程级 `.int` 字节码挖掘可行性超出预期（82.8% 发包 / 78.3% 交包自动收敛至 ≤2 候选）**：
   - 粗粒度扫描 `.int` 会被新里诺等共享头文件清理宏（`destroy_p_proc`）严重污染（单名保安脚本写 13 个任务 GVAR）。
   - 改为**过程作用域过滤（仅追踪 `talk_p_proc` / `Node*` 等对话过程，剔除 `destroy`/`combat`/`damage`）+ 写入值区间拆分**后，`quests.txt` 全量 **157 条任务**中，**152/157（96.8%）** 命中有对话发包候选（**130/157 = 82.8%** 精确收敛至 ≤2 个脚本），**137/157（87.3%）** 命中有对话交包候选（**123/157 = 78.3%** 收敛至 ≤2 个脚本）。
3. **条件表达式微语言必须支持位掩码与 OR/NOT（推翻“纯合取整数比较”假设）**：
   - 全量字节码扫描实证：`VAULT13.GAM` 中共有 **125 个 GVAR 在脚本中被 `bwand`/`bwor` 按位操作**，其中 **18 个直接位于 `quests.txt`**（如 `GVAR 366` 阈值为 `32/64`），且高频任务前置门禁几乎全为位域变量（`GVAR_DEN_FLAG_1..3`、`GVAR_NEW_RENO_FLAG_1..3`、`GVAR_MODOC_GENERIC_FLAG_1..2`、`GVAR_SAN_FRAN_FLAGS`）。
   - 此外 **64/145（44.1%）** 任务 GVAR 存在 `< 0` 或 `> completedThreshold` 的失败/坏结局/分支值。微语言必须扩展位测试算子、逻辑或/非与失败态屏蔽规则。
4. **Vanilla FO2 与 HF 1.6.2D/RPU 可共用单套数据库，但必须对 Sonora / FO1in2 / Nevada 自动熔断**：
   - 实证 Vanilla（`master.dat`）与 HF 1.6.2D/RPU 在 `scripts.lst`（`0..1302` **0 索引冲突**）、`maps.txt`（`0..150` **0 玩法地图冲突**）、`quests.txt`（**100/101** 原版 GVAR 一致）上严格超集兼容。
   - 社区同时存在大量 Sonora、FO1in2（et tu）、Nevada 玩家，引擎运行时**必须执行游戏数据指纹校验**，对全转换 Mod 自动停用内置 FO2 引导包，杜绝“乱飘 `!`/`?`”事故。
5. **脱战敌对判断、对象生命周期与渲染期只读红线存在隐藏陷阱**：
   - `scriptGetLocalVar()`（`engine/src/scripts.cc:3320`）确实在渲染期有隐式修改 `gMapLocalVars` 风险，必须实现纯只读探针；
   - Fallout 2 没有统一 `hostile` 队伍号，脱战敌对需结合 `critterIsDead` + `combatTacticsIsEnemy` + 22 个城镇 `GVAR_ENEMY_*` + 个体 `LVAR_Hostile`；
   - 200ms 缓存**严禁跨帧持有裸 `Object*`**，必须以 `obj->id`（唯一对象 ID）或当帧重建的方式防悬空指针。
6. **前期草案 7 处具体偏差已全部实证定位**（详见第三节对比表），避免 Phase A/B 踩坑返工。

---

## 二、HF 1.6.2D 全量资产实证盘点

对 HF 1.6.2D 完整 32 层 VFS（`master.dat` + `critter.dat` + `sfall.dat` + `mods_order_handheld.txt` 全部 27 个活跃 Mod + `zz_hf162d_handheld_fix.dat` + `data/`，共计 `63,894` 个虚拟文件）进行全量只读解析，结果如下：

### 2.1 任务体系与分布（`data/quests.txt`）

- **总规模**：`157` 条任务记录（来源 `zz_hf162d_handheld_fix.dat` 置顶锚定的 RPU 2.4.34 权威表），涉及 **`145` 个独立 GVAR**。
- **共享 GVAR 多阶段任务链**：共 **`8` 组（`20` 条）** 任务共用同一 GVAR 按阈值推进：
  - `GVAR 82`（2 条，跨城共享：掩体市 `1504` 与蜥蜴城 `1505` 的发电厂问题）；
  - `GVAR 101`（2 条，丹恩城贝琪酒吧蒸馏器）；
  - `GVAR 195`（2 条，NCR 奴隶贩子沃尔斯任务链）；
  - `GVAR 371`（2 条，丹恩城贝琪讨债/取书）；
  - `GVAR 454`（4 条，丹恩城萝拉 vs 泰勒帮派战完整 4 阶段）；
  - `GVAR 529`（2 条，掩体市史塔克侦查蜥蜴城/NCR）；
  - `GVAR 631`（4 条，摩多克鬼农场调查与卡尔任务链）；
  - `GVAR 693`（2 条，摩多克失踪的乔尼）。
- **按城市分布（共 17 个任务归属地，含 3 个 RPU 扩展区域）**：

| 阶段归属 | 城市 / 区域（`map.msg` ID） | 任务数 | 备注 |
| :--- | :--- | :---: | :--- |
| **前五章 MVP（48 条）** | 阿罗由 (`1500`) | 5 | 含试炼神殿、哈库林、磨矛、狗等 |
| | 丹恩城 (`1501`) | 13 | 含 RPU 孤儿院任务 (`212`) 与 4 阶段帮派战 |
| | 克拉马斯 (`1502`) | 7 | 含跨区域至毒蜥蜴洞 (`CITY=23`) 的斯迈利 |
| | 摩多克 (`1503`) | 10 | 含鬼农场 (`GVAR 631`) 与乔尼 (`GVAR 693`) |
| | 地下掩体市 (`1504`) | 13 | 含跨城蜥蜴城/NCR/瑞丁多条支线 |
| **中后期原版主体（83 条）** | 蜥蜴城 (`1505`) | 7 | 与掩体市高度交叉 |
| | 破碎丘 (`1506`) | 7 | 含矿井净化器与变种人阴谋调查（适合 `radius`） |
| | 新里诺 (`1507`) | 16 | 四大家族互斥、多线索推理（理查德之死） |
| | 瑞丁城 (`1513`) | 6 | 含瓦那明戈矿井多层电梯 |
| | 15 号避难所 (`1509`) | 4 | 含多层电梯与地表棚户区 |
| | 新加州共和国 (`1510`) | 14 | 含游骑兵/奴隶贩子互斥与多子图 |
| | 13 号避难所 (`1511`) | 2 | 含多层电梯与死亡爪阵营 |
| | 三番市 (`1514`) | 24 | 数量最多，含始族/哈伯教/油轮/RPU 潜艇 |
| | 那瓦罗 (`1515`) | 3 | 含 4 部地下电梯与高隐蔽渗透 |
| **RPU 扩展区（26 条）** | 修道院 (`1517`) | 9 | RPU 新增城镇 |
| | 暗影部落 (`1518`) | 9 | RPU 原始部落新增城镇 |
| | EPA 环保署 (`1519`) | 8 | 含 3 部自定义 `elevators.ini` 电梯与多层结构 |

- **未录入 `quests.txt` 的隐藏支线现状**：`VAULT13.GAM` 共 `796` 个 GVAR，其中含 `QUEST` 字样但不在 `quests.txt` 的有 `11` 个，另有若干经典小支线（如阿罗由/克拉马斯/丹恩城部分小事件）。架构上 `quest_txt_idx` 应允许设为 `-1` 以便远期按需补充，但 Phase C/D 应以 `quests.txt` 全量 `157` 条为核心基线。

### 2.2 地图拓扑与门户结构（168/168 `.map` 全量解析）

按引擎精确二进制规范（`engine/src/map.cc`、`object.cc`、`proto.cc`、`scripts.cc`、`elevator.cc`）解析全部 168 张有效 `.map`（`maps.txt` 共 173 项，其余 5 项为无对应文件的历史占位符），**解析成功率 100%（0 错）**：

| 指标 | 实测统计值 | 工程含义 |
| :--- | :---: | :--- |
| 有效地图 / 活跃 `(map, elev)` 节点 | 168 图 / 256 节点（剧情节点 204） | 节点总数 `< 300`，BFS 内存占用 `< 16 KB`，单次计算 `< 0.05 ms` |
| 静态提取门户有向边总计 | **566 条** | 出口格 215 · 大地图出口 112 · 电梯 112 · 楼梯 54 · 上梯 37 · 下梯 36 |
| 内置电梯 + `elevators.ini` 自定义电梯 | 24 + 5 = **29 部**（ID `0..28`） | `mods/elevators.ini` 新增 `24/25/28`（EPA）与 `26/27`（丹恩/NCR 扩展） |
| 剧情节点静态可达率 | **185 / 204（90.7%）** | 无需手写常规楼梯/梯子/出口/电梯边，全部由构建器自动生成 |
| 剩余非空孤岛节点 | **仅 7 个** | `denres1(8,e1)`、`modinn(19,e1)`、`v15ent(37,e1)`、`dnslvrun(52,e1)`、`vill(154,e1/e2)`、`tribe01(155,e2)` |
| 无静态大地图出口的剧情节点 | **仅 8 个** | `modshit(22,e0)`、英克雷钻井平台 6 图 (`128,130..134`)、`sfsub(169,e1)` |
| 含 `load_map`/`elevator`/`world_map` 脚本 | **69 个** | 精准定位全部脚本暗门、井盖、地毯陷阱、船只、油轮、垂直鸟传送点 |
| 含 `set_exit_grids` (`0x80E6`) 脚本 | **8 个** | 运行期动态改写出口格目标（`encfite`、`qcfrank`、`scrangr`、`ncrngsh1/2` 等） |

**已实证定位的关键脚本传送门户（补充静态图所需的全部核心脚本边）**：
- **前五章**：`miwell.int`（摩多克主街 `18` → 水井 `23`）、`mitoilet.int`（摩多克旅店 `19` → 旱厕 `22`）、`mtrug.int`（鬼农场 `24` 空间触发 → 史拉格洞 `25`）、`mcprotec.int` / `mcvegeir.int`（鬼农场 `24` ↔ 洞穴 `25` ↔ 摩多克 `18`）、`dclara.int` / `dcg2grd.int`（丹恩城教堂帮派战传送 `6/7 -> 8`）、`vsraispt.int`（掩体市 → 掠夺者营地 `92`）。
- **中后期与 RPU**：`fstnkcmp.int`（PMV 油轮 `135` → 英克雷码头 `129`）、`sfmboat.int` / `fcdokgrd.int`（三番市码头 `136` ↔ RPU 潜艇 `169`）、`ncverti.int`（新里诺秘密交易点 `147` → 那瓦罗 `109`）、`nccody/nclloyd/ncjules/nckitty/ncbigjes/ntcar2.int`（新里诺前往修车厂 `58`/各各他 `59`/马厩 `60`）、`epas1/epas5.int`（EPA 子图互通）、`vilann/tribec*.int`（RPU 原始部落与修道院子图）。

### 2.3 脚本挖掘与 GVAR 语义统计（1,520 份 `.int` 扫描）

| 调研维度 | 实测统计值 | 架构设计影响 |
| :--- | :---: | :--- |
| 过程级对话发包脚本命中率 | **152 / 157（96.8%）**；≤2 候选 **82.8%** | Phase A 工具必须按 `talk_p_proc`/`Node*` 过程切片，过滤 `destroy_p_proc` 等全局宏 |
| 过程级对话交包脚本命中率 | **137 / 157（87.3%）**；≤2 候选 **78.3%** | 可自动将发包写入与交包写入区分开，自动填出初稿 75%+ |
| 使用 `bwand`/`bwor` 位操作的 GVAR | **125 个**（其中 `quests.txt` 直接占 **18 个**） | 条件微语言必须原生支持位掩码测试 |
| 写入 `<0` 或 `>completedThreshold` 的任务 GVAR | **64 / 145（44.1%）** | 必须显式区分“失败/分支结束态”与“进行中”，防误显灰 `?` 或假 `!` |
| 发包/交包脚本含 `obj_is_carrying_obj_pid` | **120 个任务** | 大量任务依赖物品判定动态切换金色 `?` |
| 发包/交包脚本含智力检查 (`STAT_IQ = 4`) | **117 个任务** | 防低智商角色“假叹号”是刚需而非锦上添花 |
| 同图多实例生物脚本 / 跨图多实例脚本 | **203 个** / **91 个** | 运行时 NPC 绑定不能仅凭 `script_index`，需组合 `pid` 与锚点/策略 |
| 涉及 ≥2 个任务 GVAR 的 NPC 脚本 | **108 个** | 必须设计单 NPC 多任务状态聚合优先级与 UI 合并规则 |

---

## 三、源码实证纠偏清单（对比前期四期草案）

源码审计与资产实测直接暴露了初始草案 [ARCHIVE_INITIAL_DRAFT.md](ARCHIVE_INITIAL_DRAFT.md) 中 **7 处关键技术偏差**，已全部在正式规格 [SPEC.md](SPEC.md) 中完成修正：

| # | 前期草案假设 | 源码 / 资产实证事实 | 必须采用的修正方案 |
| :-: | :--- | :--- | :--- |
| **1** | 示例 ID 手填：`MAP_ARROYO_TEMPLE=127`、`MAP_KLAMATH_TOXICCAVES=14`、`CITY_KLAMATH=1`、`Ardin script=184` | `worldmap.h` 与 `scripts.lst` 实证：`MAP_ARROYO_TEMPLE=126`、`MAP_KLAMATH_TOXICCAVES=12`、`CITY_KLAMATH=2`（毒洞=`23`）、`kcardin.int` 为 0-based 索引 **`76`**（`scripts.cc:1849` `scriptsGetFileName` 用 0-based `script->index`） | **严禁人工估算任何 ID**；所有 `map_id`、`city_id`、`script_index`、`pid` 必须由 Phase A 脚本直接从 `maps.txt`/`city.txt`/`scripts.lst`/`.map` 生成，并由 `verify_release.py` 强校验 |
| **2** | 楼梯/梯子仅将 `dest_map == -1` 视为同图 | `engine/src/proto_instance.cc:1679, 1713, 1747` 实证：v20 地图中梯子与楼梯同图切楼层时 **`destinationMap == 0`**（`useLadder*` 判 `!= 0`，`useStairs` 判 `> 0`） | 离线提取器统一按 **`dest_map <= 0` → 同图** 处理，解决鼠洞/毒洞/EPA 等 10+ 张多层地图断链问题 |
| **3** | 电梯仅从 `SCENERY_TYPE_ELEVATOR` 与默认表读取，并在 `mui_elevator.cc` 高亮按钮 | ① 全游戏 20 张地图通过空间脚本 **`zselev01.int`/`zselev02.int`** 调用 `metarule(15, type)` 触发电梯；② `mods/elevators.ini` 新增 `24..28` 且 `24/25` 通过 `Image=0` 继承 `4` 层按钮（`elevator.cc:799`）；③ `MuiElevatorView`（`mui_elevator.cc`）当前**未传入电梯 ID 或推荐楼层** | 离线与运行时同时支持 `SCENERY_TYPE_ELEVATOR` + 空间脚本电梯（坐标锚定 `zselev` 邻近电梯门）+ `elevators.ini` `Image` 继承；扩展 `MuiElevatorView` 增加 `int recommendedLevel = -1` |
| **4** | 微语言仅含 `==/>=/</!=` 与逻辑合取 `&` | 实证 `125` 个 GVAR 使用 `bwand`/`bwor` 位掩码（含 `18` 个 `quests.txt` GVAR 与几乎所有城镇前置 `FLAG`），且存在多前置分支（OR）与失败态屏蔽 | 升级条件微语言，支持 **`gvar_bit(N,M)` / `gvar_nbit(N,M)`**、**`mvar_bit`/`lvar_bit`**、**`|`（逻辑或）**、**`!`（逻辑非）** 与括号，显式支持 `fail_cond` / `hide_cond` |
| **5** | 内置 `non_hostile` 用 `combat.team != hostile` 判定 | `combat_tactics.cc:1148-1170` 实证 Fallout 2 无统一 `hostile` 队伍，不同城镇居民/守卫分属不同 `team`，仅战斗中 `whoHitMe` 与 `gHostileTeams` 标识敌对 | 脱战敌对采用组合判定：`!critterIsDead(npc)` && `!combatTacticsIsEnemy(npc)` && 城镇 `GVAR_ENEMY_* == 0`（可选关联 `town_enemy_gvar`）&& 个体 `lvar(hostile_lvar)==0` |
| **6** | `scriptGetLocalVar()` 位于 `scripts.cc:3294`，200ms 缓存可直接保存实体状态 | 实际位于 `engine/src/scripts.cc:3320-3358`（确有副作用）；且脚本可随时 `destroy_object` 释放 `Object*`，跨帧缓存裸指针存在 UAF 崩溃风险 | 只读探针直接查 `scriptGetScript` + 边界校验访问 `gMapLocalVars`；缓存仅保存 `int objectId`（每帧 O(1) 校验或随地图对象遍历更新），渲染期绝不解引用未验证的缓存裸指针 |
| **7** | `wmMatchAreaContainingMapIdx` 映射城市 & 默认加载内置 `quest_guidance.ini` | ① `worldmap.cc:7849` 仅匹配 `city.txt` 入口表，地下室/矿井/内殿均返回 `-1`；② 社区玩家同时游玩 Sonora / FO1in2 / Nevada，无指纹门禁会在非 FO2 Mod 中显示完全错误的 `!`/`?` | ① 离线预计算全量 `mapToCity[mapId]`；② 引入 **Game Profile 指纹识别机制**，兼容 Vanilla FO2 与 RPU/HF 1.6.2D，并在全转换 Mod 下自动静默停用内置引导包 |

---

## 四、核心技术专题深度设计

### 4.1 引擎只读安全探针与状态获取规范

为严格遵守项目 `Render-Pass Read-Only` 工程红线并杜绝存档污染，所有运行时状态读取必须收敛于独立的只读访问层：

1. **零副作用 `LVAR` / `MVAR` / `GVAR` 探针**：
   - `GVAR`：直接检查 `idx >= 0 && idx < gGameGlobalVarsLength`，读取 `gGameGlobalVars[idx]`。
   - `MVAR`：直接检查 `gMapGlobalVars != nullptr && idx >= 0 && idx < gMapGlobalVarsLength`，读取 `gMapGlobalVars[idx]`。
   - `LVAR`（`questPeekObjectLvar(const Object* obj, int varIdx, int* outVal)`）：
     ```cpp
     if (obj == nullptr || obj->sid == -1 || varIdx < 0 || gMapLocalVars == nullptr) return false;
     Script* scr = nullptr;
     if (scriptGetScript(obj->sid, &scr) != 0 || scr == nullptr) return false;
     if (scr->localVarsOffset < 0 || varIdx >= scr->localVarsCount) return false;
     int absIdx = scr->localVarsOffset + varIdx;
     if (absIdx < 0 || absIdx >= gMapLocalVarsLength) return false;
     *outVal = gMapLocalVars[absIdx];
     return true;
     ```
     当对象脚本尚未初始化局部变量（`localVarsCount == 0` 或 `localVarsOffset == -1`）时，说明脚本从未写入过非零局部状态，安全返回 `false`（在条件求值中对 `lvar(N)==0` 可按语义视未初始化默认为 `0`，对 `lvar(N)!=0` 返回 `false`，且**绝不调用 `_scr_find_str_run_info` 或 `mapAllocLocalVars`**）。
2. **物品持有统计（主角 vs 队友）**：
   - 经 `engine/src/inventory.cc:3900-3915` 实证，`objectGetCarriedQuantityByProtoId(gDude, ProtoId(pid))` **已递归遍历主角背包内的嵌套容器**（如工具包/背包），无需二次手写递归。
   - 但原版游戏绝大多数交付脚本只检查 `gDude` 本人身上是否携带任务物品；建议条件原语同时提供：
     - `item(PID)>=K`：严格检查 `gDude`（用于判定发包/交包 NPC 头顶是否立刻变亮金 `?`）；
     - `party_item(PID)>=K`（可选辅助）：检测全队含队友持有量，用于当物品放在队友背包时在任务追踪条给出轻量提示（“任务物品在队友背包中”），但不虚报可交付金 `?`。
3. **角色属性 / 技能 / 业报 / 等级 / 性别 / 特征只读接口**：
   - `stat(ST)` → `critterGetStat(gDude, static_cast<Stat>(st))`（`STAT_STRENGTH=0..STAT_LUCK=6`，`STAT_GENDER=34`）；
   - `skill(SK)` → `skillGetValue(gDude, static_cast<Skill>(sk))`；
   - `level` → `pcGetStat(PC_STAT_LEVEL)`；
   - `karma` → `gGameGlobalVars[GVAR_PLAYER_REPUTATION]`（`GVAR 0`）；
   - `perk(PK)` → `perkGetRank(gDude, static_cast<Perk>(pk))`；
   - `time_hour` → `gameTimeGetHour()`（用于极少数昼夜限定出现的 NPC 或任务）。
4. **当前地图与世界大地图探索态（防剧透基础）**：
   - 当前地图：`mapGetCurrentMap()` + `gElevation`；
   - 城市已知判定：`wmAreaIsKnown(static_cast<City>(areaId))`（`worldmap.cc:6685`，严格校验 `visitedState` 与 `CITY_STATE_KNOWN`），未解锁秘密基地（如 13 号避难所、军事基地、纳瓦罗、掠夺者营地、EPA）绝不在大地图提前泄露坐标。

### 4.2 升级版条件表达式微语言（支持位域、析取与失败态）

采用递归下降或编译期扁平字节码（加载 `quest_guidance.ini` 时一次性解析为小型 `ExprNode` 数组，运行时求值 **0 字符串解析、0 堆分配**）：

- **运算符优先级**：`()` > `!`（逻辑非） > `&`（逻辑与） > `|`（逻辑或）。
- **支持的原子谓词**：
  - 整数比较：`gvar(N) op V`、`mvar(N) op V`、`lvar(N) op V`、`stat(ST) op V`、`skill(SK) op V`、`item(PID) op K`、`perk(PK) op R`、`level op V`、`karma op V`、`area_known(A) op V`（其中 `op ∈ {==, !=, >=, <=, >, <}`）。
  - **新增位掩码测试**（解决 125 个位域 GVAR）：
    - `gvar_bit(N, MASK)`：`(gvar(N) & MASK) != 0`（支持十进制或 `0x` 十六进制掩码）
    - `gvar_nbit(N, MASK)`：`(gvar(N) & MASK) == 0`
    - `mvar_bit(N, MASK)` / `mvar_nbit(N, MASK)`、`lvar_bit(N, MASK)` / `lvar_nbit(N, MASK)`
  - **新增对象/地图状态谓词**：
    - `map_is(M)` / `elev_is(E)`（处理同一脚本跨图出现时的条件区分）
    - `npc_alive`（内置默认强制，可显式组合）
- **任务完整生命周期状态机**：
  每条任务配置由原先的 2 态升级为显式 **5 态判定**（按顺序短路求值）：
  1. `completed_cond`（默认 `gvar(G) >= completed_val`）→ **已完成**（隐藏全部 `!`/`?`/追踪标）；
  2. `failed_cond`（显式配置，针对 64 个存在失败/锁死/互斥分支值的任务，如加入其他家族或杀错关键 NPC）→ **已失败/不可接**（隐藏 `!`/`?`，绝不留死叹号）；
  3. `active_cond`（默认 `gvar(G) >= display_val`）→ **进行中**：依次匹配 `stageN_cond`（自高阶段向低阶段匹配），确定当前阶段目标 `(city, map, elev, target_spec, granularity)` 及交包 NPC 头顶是 **亮金 `?`（`stageN_ready_to_turnin=1` 且满足 `stageN_turnin_cond`）** 还是 **暗银 `?`**；
  4. `giver_cond`（可选；复杂隐藏支线刻意留空以遵循“宁少勿错”防误报铁律）→ **可接取**（发包 NPC 头顶亮琥珀金 `!`）；
  5. 其余情况 → **未解锁/静默隐藏**。

### 4.3 多 Mod / 全转换兼容性与游戏指纹识别（安全门禁）

由于同一份 APK 同时服务于 **HF 1.6.2D**、**纯净原版 Fallout 2（简/繁/英）**、以及 **Sonora / FO1in2 / Nevada / Olympus 2207** 玩家，必须建立三层隔离保护：

1. **第一层：自动游戏家族识别（`detectGameProfile()`）**：
   - 在地图/游戏加载初始化时校验只读特征：
     - `VAULT13.GAM` GVAR 总数（`gGameGlobalVarsLength`：FO2/RPU 为 `796`；Sonora / FO1in2 / Nevada 不同）；
     - `maps.txt` 锚点抽检（如 `wmMapIdxToName(MAP_ARROYO_VILLAGE)` 是否为 `arvillag`，`MAP_KLAMATH_1` 是否为 `kladwtwn`，`MAP_DEN_ENTRANCE` 是否为 `denbus1`）；
     - `scripts.lst` 锚点抽检（如 `scriptsGetFileName(10)` 为 `ahelder.int`，`scriptsGetFileName(76)` 为 `kcardin.int`）；
     - 区分 `FO2_RPU_HF162D`（`wmMapMaxCount() >= 170` 且 `quests.txt` 含 RPU 任务如丹恩 `212`/EPA/修道院）与 `FO2_VANILLA`（`wmMapMaxCount() == 151`）。
   - **判定结果**：
     - 命中 `FO2_RPU_HF162D`：启用全量引导库；
     - 命中 `FO2_VANILLA`：启用内置引导库并自动跳过带 `requires_rpu=1` 或超出 `wmMapMaxCount()`/`scriptsGetListLength()` 的条目（利用前面实证的 0 冲突超集特性，零维护成本直接惠及原版玩家！）；
     - 命中 `UNKNOWN / TOTAL_CONVERSION`（如 Sonora、FO1in2、Nevada）：**默认静默停用内置 FO2 引导库**（`quest_tracker` 原有的通用 Pip-Boy 日志与提示横幅不受影响），仅当游戏目录存在外部自定义 `quest_guidance.ini` 且其 `[Header] fingerprint` 匹配或声明 `force_enable=1` 时启用。
2. **第二层：外部热覆盖加载链（复用 `handheld_guide.txt` 成熟模式）**：
   - 优先检查游戏可写目录 / `fallout2.cfg` 同级目录下的外部 `quest_guidance.ini` 与 `map_portals.dat`（方便社区调表与 Mod 作者适配，无需重编 APK）；
   - 未提供外部文件时，回退读取 `ce.dat` 内置 `quests/quest_guidance.ini` 与 `quests/map_portals.dat`。
3. **第三层：与 `quest_tracker` 统一标识键（消除任务 ID 脱节）**：
   - 注意 `quest_tracker.cc:32` 使用 FNV-1a 哈希 `(locationMsgId, descriptionMsgId, gvar)` 生成 `questKey`，且 `v1.3.2` 对原版丹恩城 `+1` 偏移做了自愈。
   - **关键改进**：`quest_guidance.ini` 中每条任务建议以 **`(gvar, display_val, completed_val)` 或 `(location_msg_id, gvar)`** 关联 `gQuestDescriptions`（而非脆弱的 `quests.txt` 行号 `quest_txt_idx`，避免 Vanilla `110` 行与 RPU `157` 行行号漂移导致错位！）。

### 4.4 静态+动态混合 `MapGraph` 与条件门户路由

1. **图数据结构（`MapGraph`）**：
   - 节点：`(int16_t mapId, int8_t elev)`，打包为 `uint32_t nodeKey = (mapId << 3) | elev`。
   - 有向边（`PortalEdge`）：
     - `fromMap, fromElev, toMap (-1=WorldMap), toElev`
     - `portalTile`（入口格聚类取离玩家或几何中心最近格；楼梯/梯子/电梯取对象格；空间脚本电梯取 `zselev` 对应门/格）
     - `portalPid`（可选，用于在当前地图精确绑定 `Object*`）
     - `kind`：`ExitGrid` / `Stairs` / `LadderUp` / `LadderDown` / `Elevator` / `ScriptObject` / `WorldmapExit`
     - `elevatorId, elevatorLevel`（仅 `Elevator` 边有效，供 `mui_elevator.cc` 直接高亮目标按钮）
     - `condIndex`（可选，用于标注“有前置解锁条件的门户”，如毒洞电梯需修发电机、油轮需三件套）
2. **运行时动态增强（处理 8 个 `set_exit_grids` 与实景坐标）**：
   - 当玩家处于当前地图 `(curMap, curElev)` 时，除查静态 `MapGraph` 外，对当前层的所有实际 `ExitGrid` 对象可做一次轻量核对：若某脚本调用了 `set_exit_grids` 改写了出口目标，当前地图的出边以内存中实时 `Object::data.misc.{map, elevation}` 为准（保证 8 张动态出口地图 100% 准确）。
3. **三跳路由与单步退化策略**：
   - **同图同层**：按 `match_mode` 解析目标：
     - `single_npc`（默认）：优先 `script_index` + `pid`（且活体、非隐藏），多实例时选离 `fallback_tile` 最近者；
     - `scenery_or_item`：按 `pid` + `fallback_tile` 绑定门/箱/电脑/物品；
     - `multi_target`（清剿类任务如杀植物/鼠害/劫匪）：动态扫描同层所有匹配 `pid`/`script_index` 的活体目标，导航指向**离主角最近的存活目标**并在标题显示剩余数量（如 `剩余 3 个目标`）；
     - `radius`（反剧透调查模式）：不锁定具体 NPC，仅锚定区域中心 `stage_tile` + `stage_radius`（六角格半径），小地图/自动地图画琥珀金虚线搜索圈，玩家踏入圈内后边缘罗盘淡出并轻提示“已进入任务调查区域”。
   - **同区域跨子图 / 跨楼层**：BFS 找最短路径（条件未满足的锁定边赋予高惩罚权重，优先选已开通路径；若唯一路径被锁定，则在路标文案附带提示如 `[◆] 需先修复发电机后乘电梯`），返回第一跳 `firstEdge`。
   - **跨城市**：
     - 城内：BFS 找最近 `WorldmapExit`（地下层会自动先指电梯/楼梯回地面再指出城出口格），若处于无大地图出口的特殊区域（如英克雷钻井平台、潜艇、摩多克旱厕），则沿脚本补充边（如 `sfmboat` 船只 / 油轮）路由；
     - 世界大地图（`mui_worldmap.cc`）：用当前追踪阶段的 **`stage_city`**（而非 `quests.txt` 原来的发包地 `locationMsgId`！）驱动大地图琥珀金脉冲靶标与虚线航向线；若 `!wmAreaIsKnown(stage_city)` 则启用防剧透提示，不泄露未知秘密坐标。

### 4.5 单 NPC 多任务聚合与四端 UI/HUD 渲染集成

1. **多任务聚合规则（针对 108 个多任务 NPC 脚本）**：
   - 对当前层每个可见非敌对活体 NPC，汇总所有关联任务给它的状态，按严格优先级裁决唯一头顶徽标：
     1. **主追踪任务的可交付金 `?`**（合并渲染为“带追踪菱形底座的亮金脉冲 `?`”）
     2. **任意任务的可交付亮金 `?`**
     3. **任意任务的可接取亮琥珀金 `!`**
     4. **主追踪任务的实体目标菱形 `◆`**
     5. **任意进行中任务的暗银灰 `?`**（仅在 `quest_overhead_markers == 2` 时显示）
2. **图层渲染顺序与精确避让（适配 5.5" 16:9、`4:3 640×480` 与 3K 平板）**：
   - **世界层挂载点**：挂载于 `engine/src/map_hints.cc:505`（`MapHintsScreen::build` 内，位于 `combatTacticsDrawOverlay` 与 `explorationUxDrawOverlay` 同级）：
     - 进战（`isInCombat()`）或模态界面开启时**自动隐藏全部 `!`/`?` 与任务罗盘**，实现战斗零干扰；
     - 头顶坐标复用 `muiObjectRect(obj, &objRect)`（与 `combat_tactics.cc:2097` 一致），徽标固定物理高度 **`18 dp`**（不随地图缩放糊掉）；
     - **浮动台词避让**：调用 `textObjectsGetCount()` + `textObjectGetView()`（`text_object.h:47`），若某 NPC 所在 `tile`（或相邻 1 格内）当前有活跃浮动台词（`view.aboveTile == true`），将该 NPC 头顶徽标透明度平滑降至 `35%` 或临时上移避让，彻底消除重叠遮字。
   - **屏幕外边缘方位标**：沿 `ui.safeRect()` 内缩并动态避让 `touchHudGetElementRect(...)` 实际矩形（兼容 `4:3 640×480` 紧凑 HUD、小地图与 3K 平板全辅助模式），仅对**唯一主追踪任务（Active Waypoint）**绘制 `16 dp` 旋转尖角 + 距离（米/格数）+ 精简目标/下一跳标签。
   - **雷达小地图 & 全屏自动地图**：扩展 `exploration_ux.h` 的 `RichMarkerCategory`（新增 `QuestGiver`、`QuestTurnIn`、`QuestTrackedTarget` 与 `QuestRadiusZone`），始终置于普通战利品与普通 NPC 图层之上绘制。
   - **电梯选层面板（`mui_elevator.cc`）**：当当前主追踪任务的下一跳 `firstEdge.kind == PortalKind::Elevator` 且打开的电梯 ID 匹配时，在 `ElevatorScreen` 对应楼层按钮右侧绘制闪烁琥珀金 `◆` 标记。
   - **三套皮肤 & 无障碍一致**：全部颜色取自 `MuiThemePalette`（1998 工业风琥珀金 / 现代简绿 / Pip-Boy 2000 磷光绿 CRT），呼吸动画统一尊重 `muiReduceMotion()`。
3. **主追踪 vs 次级关注（与 `v1.2.0` `quest_tracker` 平滑衔接）**：
   - `quest_tracker` 现有最多 3 条置顶追踪（`pinnedKeys_` 存于 `SLOTxx/handheld_meta.ini`）保持 100% 向后兼容；
   - 约定 **`pinnedKeys_[0]` 为当前「主追踪任务（Active Waypoint）」**（享有世界追踪菱形、跨图门户接力箭头、电梯高亮、屏幕外边缘罗盘与大地图主航线），其余 `pinnedKeys_[1..2]` 为次级关注任务（保留情报卡与大地图次级星标）；
   - 在 Pip-Boy 任务列表支持一键“设为主追踪”，`handheld_meta.ini` 零结构破坏即可持久化。

### 4.6 性能与内存预算评估

| 环节 | 触发频率 | 复杂度 / 预算 | 关键防卡顿措施 |
| :--- | :--- | :--- | :--- |
| `map_portals.dat` & `quest_guidance.ini` 加载 | 游戏启动/切语言一次 | `< 150 KB` 内存，`< 5 ms` | 启动期预解析为紧凑 POD 结构与扁平 `ExprNode` 池 |
| 条件求值 & 头顶 `!`/`?` 刷新 | `200 ms` 节流（对话结束/进出图/物品变更立即刷新） | 仅扫描本图相关任务（通常 `3~12` 条）与当前层活体 NPC（`≤ 60` 个），`< 0.1 ms` | 按 `mapId` 建任务倒排索引，不遍历全游戏 157 条任务 |
| 多跳 `MapGraph` BFS 路由 | 仅在切图、切楼层、切主追踪任务或任务阶段跃迁时重算 | `|V| ≤ 260, |E| ≤ 600`，`< 0.05 ms` | 路径结果全缓存，渲染帧零 BFS、零堆分配 |
| 每帧四端矢量渲染 | `60 FPS`（脱战） | 每帧仅绘制视野内 `≤ 10` 个头顶标 + `1` 个边缘罗盘 | 复用预分配 `std::vector` 缓冲（`reserve(32)`），符合 `v1.3.2` 零分配快路径原则 |

---

## 五、风险矩阵与缓解策略

| 风险等级 | 风险项 | 触发场景 | 缓解与兜底方案 |
| :---: | :--- | :--- | :--- |
| **高** | **假叹号 / 无法接取误导** | 低智力（IQ<4）、阵营互斥（加入某家族/奴隶主纹身）、前置条件复杂或 NPC 仅特定时段发任务 | ① 发包 `!` 坚持保守策略（条件过于曲折的隐藏任务省略 `giver_cond`，仅接取后启用阶段追踪）；② 前置条件补齐位掩码与 `stat(4)>=4`；③ 验收强制覆盖 `智力=2` 与敌对/死亡用例 |
| **高** | **非 FO2 全转换 Mod 错乱显示** | 玩家使用同一 APK 运行 Sonora、FO1in2、Nevada 等总转换 Mod | 引入 `detectGameProfile()` 指纹校验，非 FO2/RPU 资产包自动静默关闭内置引导库，绝不乱画标 |
| **中** | **渲染期悬空 `Object*` 或 `LVAR` 副作用** | 脚本销毁 NPC（`destroy_object`）或访问未初始化脚本局部变量 | 缓存只存 `objectId` 并在 `UpdateFrame` 刷新；只读探针 `questPeekObjectLvar` 严禁分配 `gMapLocalVars`，ASan/UBSan 单测强断言内存字节零变化 |
| **中** | **5.5" 与 `4:3 640×480` 小屏视觉拥挤** | 新里诺/三番市多人同屏或窄矮屏 HUD 边缘冲突 | ① 头顶标固定 `18 dp` 且与浮字避让；② 仅主追踪显示边缘罗盘且动态避让 `touchHudGetElementRect`；③ 控制中心提供 `关闭 / 仅可接可交 / 全部显示` 独立开关 |
| **中** | **中后期 157 任务手工精校耗时过长** | 一次性写完所有城市才集成测试容易延期或烂尾 | 严格按 **Phase A（工具）→ B（引擎）→ C（前五章 48 任务 MVP 实机发版验证）→ D（中后期 109 任务分批合入）** 推进，Phase C 即可交付高价值闭环版本 |

---

## 六、推荐配置项、接口触点与多语言规划

### 6.1 `HandheldSettings` 新增配置项（`engine/src/settings.h` & `game_config.cc`）

- `int quest_overhead_markers = 2;`（`0 = 关闭`，`1 = 仅可接 ! 与可交金 ?`，`2 = 全部显示（含进行中灰 ?）`）
- `bool quest_compass_tracker = true;`（世界目标/门户追踪菱形、边缘罗盘、电梯高亮与小地图任务图层总开关）
- `bool quest_auto_track_new = false;`（接取新任务且当前无主追踪时是否自动设为当前主追踪，默认保守或仅在无主追踪时自动补位）

### 6.2 核心代码模块触点清单

| 模块 | 文件路径 | 变更内容 |
| :--- | :--- | :--- |
| 离线资产构建器 | `tools/build_quest_guidance_db.py`（新增） | 全量 `.map` + `elevator.cc` + `elevators.ini` 拓扑提取、孤岛检验、过程级 `.int` 挖掘初稿生成与 `map_portals.dat` 打包 |
| 离线验收门禁 | `tools/verify_release.py` | 新增 `quest_guidance.ini` / `map_portals.dat` 合法性校验与全任务阶段 BFS 0 孤岛断言 |
| 数据资产层 | `engine/files/ce.dat/quests/{map_portals.dat,quest_guidance.ini}`（新增） | 内置全游戏静态拓扑与声明式任务规则（支持外部同目录热覆盖） |
| 核心引擎层 | `engine/src/quest_guidance.{h,cc}`（新增） | 指纹识别、只读探针、位掩码条件求值器、`MapGraph` BFS 路由、多任务聚合与状态缓存 |
| 世界/HUD 渲染 | `engine/src/map_hints.cc`、`exploration_ux.{h,cc}`、`mui_elevator.cc`、`mui_worldmap.cc`、`mui_pipboy.cc` | NPC 头顶 `!`/`?`（浮字避让）、门户菱形与边缘罗盘、雷达小地图图层、电梯目标层高亮、大地图阶段城信标与 Pip-Boy 设为主追踪 |
| 配置与多语 | `engine/src/settings.{h,cc}`、`game_config.cc`、`mui_preferences.cc`、`ce.msg` | 新增 3 项 `[handheld]` 开关；`ce.msg` 预留 **`1895..1930`**（简/繁/英三语对齐，紧接当前最高 ID `1894`） |
| 自动化测试 | `engine/tests/quest_guidance_test.cc`（新增）、`engine/src/dev_autotest.cc` | 条件/位掩码求值、`LVAR` 零副作用内存不变量、多跳 BFS 路由、指纹熔断单测 + WSLg 实景剧本 |

---

## 七、建议落地实施路线（更新版里程碑）

| 里程碑 | 目标与关键交付 | 预计工期 | 退出验收标准 |
| :---: | :--- | :---: | :--- |
| **Phase A** | 实现 `tools/build_quest_guidance_db.py`：产出 `map_portals.dat`（含 7 个脚本孤岛补边与 8 个无出口图回程边）+ 过程级挖掘的 157 任务初稿 `quest_guidance_draft.ini` + 覆盖率与可达性审计报告 | 1 ~ 1.5 天 | 168/168 `.map` 解析 0 错；204 剧情节点可达率 **100%**；80%+ 任务自动命中精确候选 NPC |
| **Phase B** | 实现 `engine/src/quest_guidance.{h,cc}`（指纹门禁 + 只读探针 + 位掩码微语言 + BFS 路由 + 四端渲染）、接入 `mui_elevator`/`mui_worldmap`/`mui_pipboy`/`exploration_ux`/`mui_preferences` 与 `ce.msg` `1895..1930` | 2.5 ~ 3.5 天 | WSL2 `ASan+UBSan` `quest_guidance_test` 全绿；`LVAR` 零副作用与总转换熔断单测通过；WSLg 16:9 / 4:3 实景剧本通过 |
| **Phase C** | **前五章 MVP 精校（48 任务）**：阿罗由 (5)、丹恩城 (13)、克拉马斯 (7)、摩多克+鬼农场 (10)、掩体市 (13)，补齐全部前置位域/智力门禁、失败态与反剧透 `radius` 圈 | 1.5 ~ 2 天 | 真机/模拟器跑通低智商零假叹号、收集物品动态变金 `?`、毒洞多层梯子+电梯接力、战时自动隐藏与存档 PC 互通 |
| **Phase D** | **中后期与 RPU 全量精校（109 任务）**：蜥蜴城、破碎丘、新里诺、瑞丁、15/13 号避难所、NCR、三番市、那瓦罗、修道院、暗影部落、EPA；接入 `verify_release.py` 门禁 | 3 ~ 4 天 | 157/157 `quests.txt` 全覆盖、0 静态断路孤岛、全量 CI + 模拟器/真机多比例截图验收通过 |
