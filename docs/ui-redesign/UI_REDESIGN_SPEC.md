# Fallout 2 Handheld — 1998 原版重做旧 Pip-Boy 工业风 × 渐进式披露三端 UI 重构设计规范（v2 已确认执行版）

- **所属分支**：`feat/retro-ui-redesign`（基于 `main` / `v1.3.4`）
- **目标端**：**掌机（Handheld）** / **手机（Phone）** / **平板（Tablet）** 三端
- **核心策略**：**生图工具构建重铁锈做旧 + Pip-Boy 2000 实体硬件贴图套件（9-Slice Atlas）** + **严格渐进式披露（Progressive Disclosure）**
- **已确认设计拍板**：
  1. **材质工艺强化**：加重铁锈、氧化铜绿、油污积垢、漆面剥落与 Pip-Boy 2000 铸铁/模压外壳实体机器质感，更贴近 1998 原版《辐射 2》（`invbox2.png` / `loot2.png` / `IFACE` / `PIPBOY`）。
  2. **平板端**：采用致敬原版 PC 的居中底部重锈钢制底座（支持 `▲ 日志` 与 `▸ 辅助` 抽屉展开），模态窗居中悬浮保留地图上下文。
  3. **手机端**：采用左缘滚花黄铜滑出机械抽屉 + 右下拇指武器舱 + 宝石红主行动钮 + `[⋮]` 溢出扣 + 长按 CRT Tooltip。
  4. **主题体系收敛**：默认启用新版「**1998 原版复古（贴图版 / RetroAuthentic）**」，**保留「现代简绿（ClassicModern）」**，**正式下线纯代码荧光绿线框「Pip-Boy 复古绿（PipBoyRetroGreen）」**（旧配置 `handheld_theme=2` 自动迁移至新版默认 `1`）。

---

## 1. 现状诊断：为什么当前 UI 显得像“大绿框”

通过审查当前 `v1.3.4` 实机截图（`docs/screenshots/v1.3.4/`、`v1.3.1/`、`v1.3.0/`）与原生原版资源（`engine/files/ce.dat/art/intrface/invbox2.png`、`loot2.png`），当前 UI 的核心问题有三层：

1. **视觉材质停留在“代码绘制平面几何”**
   - 现有 `mui_skin.cc` 全部由 `muiFillRoundRect` / `muiStrokeRoundRect` / `muiFillCircle` 拼装，导致主界面按钮、HUD 快捷图标、控制中心设置项呈现刺眼的荧光绿线框与纯黑/深绿平铺底色，与 1998 原版《辐射 2》标志性的**锤纹橄榄青铜铁板、氧化铜绿锈斑、沉头一字钢螺钉、深凹曲面 CRT 玻璃井、凸面宝石红电木实体按键**相去甚远。
2. **主界面信息过载，缺乏渐进式披露**
   - 实机探索 HUD 同屏常驻 **17+ 个浮动绿框**（左上系统 3 键 + 左中工具 3 键 + 左下日志/轮盘 3 键 + 顶中状态条 + 右上 4 屏幕键 + 常驻小地图 + 右下战斗/武器区），严重侵占地图视野并造成视觉噪音。
   - 主菜单左侧平铺全部 6 个按钮且右上、右下额外散落多个入口；背包与控制中心把低频套装预设、防丢/废品标记、调试标签、说明徽章全量平铺在同一平面。
3. **三端未做真正的交互范式分流**
   - 现有 `hud_layout.cc` / `mui_screen_plan.cc` 仅对控件宽高与栏数做缩放适配，没有从**操作主权（物理手柄 vs 拇指触控 vs 混合大屏）**重构各端的信息露出策略。

---

## 2. 视觉语言规范：1998 Vault-Tec 锤纹铁艺 × 暖磷光 CRT

直接对齐原版 `invbox2.png` / `loot2.png` 的工业硬件 DNA，同时保证现代高清屏中文（CJK）的锐利可读性：

### 2.1 核心色板（摒弃刺眼荧光绿）

| 角色 | 材质/语义 | 色值参考 | 应用场景 |
| :--- | :--- | :--- | :--- |
| **锤纹铁板高光 / 中调 / 深槽** | Hammered Olive-Bronze Steel | `#4F4935` / `#383424` / `#221F17` | 窗口机箱底板、底座控制台、抽屉面板、主菜单配电盘 |
| **曲面烟熏 CRT 玻璃井** | Recessed Curved CRT Well | `#070D08`（底） / `#1A211C`（顶反光） | 武器窗、背包列表、对话正文、Tooltip、消息滚动条 |
| **P1 暖磷光绿** | Primary Live Readout | `#4CE856`（亮） / `#276B2C`（暗） | HP/AP 正常读数、CRT 文本正文、雷达标点 |
| **古铜琥珀金** | Focus / Emphasis / Active | `#DFB544` / `#F5CE63` | 焦点框、选中武器/物品、主菜单“继续游戏”背光、AP 消耗标签 |
| **做旧军事黄铜漆** | Structural Stencil Label | `#B39E4D` | 蚀刻金属标签（`护甲`、`手部 1`、`HP`、`AC`、`日志`、`辅助`） |
| **宝石红电木** | Physical Tactile Button | `#C92820`（本体） / `#FF6B5A`（高光） | 原版标志性圆形/矩形确认键（`继续游戏`、`结束回合`、`完成`、`背包/角色`） |
| **危急警示红** | Critical / Danger | `#E54238` | 低血量 LED、覆盖存档危险操作、残废警示灯 |

### 2.2 细节打磨准则（细节质感的五大支柱）

1. **统一左上 45° 全局光源**：金属倒角高光、一字槽平头螺钉反光、宝石红凸面高光、曲面 CRT 玻璃顶沿弧光、抽屉投射阴影全部严格统一左上角入射光。
2. **双态物理机械反馈**：按钮按下态不仅变色，而是真实下沉 `1.5 dp` + 内部红/琥珀微光点亮 + 触发原版 `_gsound_red_butt_press` 机械咔哒声；抽屉/折叠卡扣带 `150 ms` 阻尼滑轨动效（自动尊重 `reduce_motion` 减弱动效开关）。
3. **数值仪表化**：HP / AC / AP / 弹药 / 日期采用深凹烟熏玻璃 + 7 段 LED 底座暗格（未点亮段可见），杜绝普通纯文字贴片感。
4. **零“框中框”冗余**：一个 CRT 玻璃井直接承接内容列表，不再在里面套一层绿线圆角卡片再套绿线按钮。
5. **视觉精致与触控热区解耦**：金属拉手、角落卡扣视觉精巧不占地，但触控层附加隐形 `Hit-Slop`（总热区 `>= 42 dp`），且严格避让 `hudGetSafeInsets()` 异形挖孔与圆角安全区。

---

## 3. 渐进式披露（Progressive Disclosure）三层架构

核心原则：**主界面只保留当前任务不可或缺的 20% 信息与操作；其余 80% 藏而不隐，通过清晰的物理工业暗示（滚花拉手、黄铜卡扣、方向三角、长按/悬停浮窗）随时一触即达。**

### 3.1 信息层级总览

| 层级 | 定义 | 展示形式 | 典型内容 | 可发现性锚点（Affordance） |
| :--- | :--- | :--- | :--- | :--- |
| **L0 常态核心层** | 当前任务最核心信息与高频主操作 | 始终可见、极致克制 | 生命/护甲胶囊、当前主武器与 AP、战斗态“结束回合”、主菜单 3 核心入口 | 简洁稳固的物理仪表盘布局 |
| **L1 按需展开层** | 次要操作、详情检视、快捷开关 | **滑出机械抽屉 / 折叠卡扣 / 长按与悬停 Tooltip / 折叠手风琴 / 机械轮盘** | 背包/角色/哔哔/地图/潜行/高亮/快存、小地图、战斗自动/悔棋、完整日志、物品/敌人详情、套装预设与防丢标记 | 边缘滚花黄铜拉手、角落呼吸绿灯雷达扣、`▲ 日志` / `▸ 辅助` / `▾ 套装预设` 机械卡扣、`[⋮]` 溢出铜钮 |
| **L2 次级深度层** | 低频设置、高阶工具、诊断信息 | 次级独立页面 + “展开高级设置 ▾”折叠组 | 主菜单开场/制作人员/切换游戏/问题反馈、Mod 顺序管理、主角修改器、三标签报错诊断中心、底层缩放/密度参数 | 底部合页 `更多 ▸`、控制中心顶栏二级入口与手风琴分组 |

### 3.2 六大界面渐进式披露映射表

| 界面 | 旧版痛点（平铺堆砌） | 新版 L0 常态展示 | 新版 L1 按需披露（抽屉 / Tooltip / 折叠） | 新版 L2 次级页面 |
| :--- | :--- | :--- | :--- | :--- |
| **探索 HUD** | 17+ 浮动绿框占满四边、小地图常驻 | 左上微型 `HP/AC` 胶囊 + 右下主武器/AP 控制台 + 1 处边缘拉手/底部微提示 | 拉出左侧铁艺抽屉（掌机为 `LB/RB` 机械轮盘）访问全部系统与工具；点右上雷达扣展开小地图；长按/点按 `HP` 胶囊展开状态与队友浮窗 | 暂停菜单 / 控制中心 |
| **战斗 HUD** | 右侧常驻 6 个分散绿框 | 紧贴武器台平滑滑出：当前攻击模式切换条 + 1 颗大号宝石红 `结束回合` 按钮 | 紧邻红钮的 `[⋮]` 铜扣展开：自动战斗、战术视角、撤销移动、结束战斗；悬停/点击目标弹出铆钉黄铜命中率与血量 Tooltip | — |
| **主菜单** | 左侧 6 个荧光绿框 + 右上 3 按钮 + 右下长条 | 左侧锤纹配电盘仅展示 3 项核心：`继续游戏`（暖琥珀主牌 + 存档地名）、`新游戏`、`读取进度` | 底部紧凑合页栏：`设定` + `更多 ▸`（点击展开机械抽屉：开场动画、制作人员、切换游戏、问题反馈、离开） | 完整设置中心 / 诊断反馈页 |
| **背包界面** | 套装 4 槽 + 锁/废品/轮盘 3 钮 + 主按钮全部挤压 | 左侧 CRT 背包格（顶部精简图标筛选）+ 右上人物与 `护甲/手1/手2` 黄铜槽 + 右下精简详情与主红钮（`穿戴/卸下`）+ 翼形拨盘 `完成` | 详情区下方 1 条收起的黄铜手风琴 `套装预设 / 批量管理 ▾`（展开后显示 3 套装槽 + 锁定/废品/轮盘固定）；长按物品弹详细数值 Tooltip | — |
| **角色 / 哔哔小子** | 左侧多行绿框 + 右侧大块留白或堆叠 | 核心 `S.P.E.C.I.A.L.` / 当前追踪任务清单（单焦主区） | 点击/悬停任意属性或专长弹出 CRT 说明浮窗；低频筛选器与已完结任务折叠至顶部胶囊下拉 | 外观/特征编辑次级页 |
| **控制中心** | 所有移植标签、滑块、调试开关单页堆叠 | 顶部仅保留基础常用项（主题、缩放、操作模式、音量） | 每个分类底部放 `高级与兼容选项 ▾` 折叠面板；右侧 `[?]` 铜徽悬停/轻点显示原理解释 Tooltip（替代大段占行副标题） | Mod 可视化管理 / 主角修改器 / 完整报错诊断 |

---

## 4. 掌机 / 手机 / 平板三端差异化原型矩阵

引擎将新增统一的形态识别器 `UiFormFactor`（`Handheld` / `Phone` / `Tablet`，支持设置中手动指定，默认结合“活跃物理手柄 + 屏幕短边 `dp` + 宽高比”自动切换）：

| 维度 | 掌机端（Handheld） | 手机端（Phone） | 平板端（Tablet） |
| :--- | :--- | :--- | :--- |
| **典型设备** | Retroid Pocket 4/6、Odin、Steam Deck、4:3 复古掌机 | 6.1"–6.8" 19.5:9 / 20:9 异形挖孔手机 | 联想拯救者 Y700（8.8" 16:10 3K）、10–12" 平板 |
| **操作主权** | **物理手柄优先（Gamepad-First）** | **双手拇指扇区优先（Touch-First）** | **混合交互（触控 + 键鼠/外接手柄）** |
| **主视口净空率** | **> 90%**（零冗余触控图标阵） | **~84%**（抽屉收起时四边极简） | **~82%**（底部经典复古中控底座） |
| **核心 HUD 形态** | 四角微量化：左上 `HP/AC` 胶囊、右上折叠雷达扣、右下含 `[Y]/[X]` 物理徽标的武器台、底中超薄手柄提示条 | 拇指友好：左缘**滚花黄铜机械抽屉拉手**（拉出系统与工具）、左上安全区 `HP/AC`、右上微雷达扣、右下拇指武器舱 + 宝石红主钮 + `[⋮]` 溢出扣 | **致敬 1998 原版居中底部钢制中控台**：左段 2 行微日志（带 `▲ 日志` 展开扣）、中段武器 CRT + AP 灯条 + 竖排 `HP/AC` 烟熏 LED、右段 2×2 宝石红按键 + `▸ 辅助` 侧滑扣 |
| **Tooltip 触发方式** | 焦点停留 `400 ms` 或按 `Y`/`Select` 检视键弹出 | 长按 `350 ms`（带触觉微震）锚定在手指上方安全区 | 鼠标/触控笔悬停即时弹出，触控短按信息徽标/长按弹出 |
| **模态窗口形态** | 全屏无浪费铆钉机箱，肩键 `[LT]/[RT]` 切页、琥珀金焦点轨清晰高亮 | 全屏安全区自适应，窄屏自动 2 栏切页 + 底部折叠手风琴 | **居中悬浮铆钉铁艺机箱**（周围微暗保留世界上下文），右侧附着竖排机械切页轨 |

---

## 5. 原型预览索引（生图工具绘制）

以下视觉原型已归档至本分支 `docs/ui-redesign/prototypes/` 目录：

1. **掌机端 HUD 原型**：[01_handheld_hud_retro.jpg](prototypes/01_handheld_hud_retro.jpg)
2. **手机端 HUD + 渐进式抽屉与 Tooltip 原型**：[02_phone_hud_drawer_retro.jpg](prototypes/02_phone_hud_drawer_retro.jpg)
3. **平板端复古经典底座 HUD 原型**：[03_tablet_console_retro.jpg](prototypes/03_tablet_console_retro.jpg)
4. **主界面复古配电盘原型**：[04_main_menu_switchboard_retro.jpg](prototypes/04_main_menu_switchboard_retro.jpg)
5. **背包复古机械舱原型**：[05_inventory_chassis_retro.jpg](prototypes/05_inventory_chassis_retro.jpg)
6. **生图引擎 9-Slice UI 组件贴图集规范样张**：[06_ui_asset_kit_atlas.jpg](prototypes/06_ui_asset_kit_atlas.jpg)

---

## 6. 生图驱动的 SDL2 引擎 UI 资产落地管线

本方案不是纯视觉概念图，引擎内部已经内置 `lodepng`（`loadsave.cc` / `art.cc`）与硬件加速 RGBA 贴图缓存 `muiRgbaTexture()` + 局部切片绘制 `muiDrawTexturePart()`（`mui_draw.cc`），零新增第三方依赖即可落地：

### 6.1 模块化图集目录规划（打包入 `engine/files/ce.dat/art/ui_retro/`）

| 文件 / 组件组 | 渲染模式 | 关键切图元素 |
| :--- | :--- | :--- |
| `panels_9slice.png` | **9-Slice（九宫格）** | 锤纹橄榄铁主窗框（带四角沉头螺钉）、曲面 CRT 玻璃井边框、古铜黄铜装备槽（常态 / 琥珀选中）、铆钉 Tooltip 浮窗框 |
| `controls_sheet.png` | **Sprite / 3-Slice** | 宝石红圆钮（常态 / 按下 / 发光）、宝石红大行动钮、金属条形开关（暗 / 琥珀亮 / 危险红）、滚花黄铜抽屉拉手（左缘 / 底部 `▲` / 右缘 `▸` / 角落雷达扣） |
| `gauges_sheet.png` | **Sprite / Tiled** | 烟熏玻璃 LED 计分槽、AP 磷光绿灯管（灭 / 绿 / 琥珀 / 红）、7 段 LED 纹理位图、翼形 Vault-Tec 铜拨盘、散热百叶槽 |
| `radial_plate.png` | **Sprite + Sector Mask** | 8 扇区机械黄铜刻度环 + 中心曲面 CRT 轴承井 |

### 6.2 自动化切图管线与 C++ 渲染扩展

1. **生图母版生成 + Python 自动切片（`tools/build_retro_ui_atlas.py`）**：
   - 使用生图工具按独立正交组件生成高清母版（固定左上 45° 光源与统一锤纹色卡），通过脚本完成自动去背、Alpha 边缘防渗色扩张（Color Bleeding / Dilation）、统一分辨率规范化与图集打包，同时输出 `engine/src/mui_retro_atlas_data.h`（编译期 `constexpr` 矩形坐标与九宫格 `inset` 表）。
2. **九宫格渲染器（`engine/src/mui_retro_atlas.{h,cc}`）**：
   - 首次调用时通过 `xfile` 从 `ce.dat` 读取 PNG、`lodepng::decode()` 解码并交由 `muiRgbaTexture()` 上传至 GPU（自动响应 `muiDrawGeneration()` 重建）。
   - 提供 `muiRetroDrawNineSlice(id, rect, dpScale, tint)`：四角按物理 `dp` 恒定绘制，保证螺钉与倒角永不变形；边缘与中心无缝缩放/平铺。
   - 若外部旧版 `ce.dat` 缺失贴图文件，无缝降级回 `mui_skin.cc` 矢量绘制，保证向后兼容零崩溃。
3. **新增通用渐进式披露控件（`engine/src/mui_disclosure.{h,cc}`）**：
   - `MuiSlideDrawer`（带阻尼滑轨与边缘滚花拉手）
   - `MuiTooltipPopover`（自动视口边缘避让、支持长按 / 悬停 / 手柄焦点触发）
   - `MuiAccordionBar`（收起/展开二级配置与套装预设）
   - `MuiFoldLatch`（小地图/微日志折叠卡扣）

---

## 7. 实装进度与实景引擎渲染验收（`feat/retro-ui-redesign` 分支）

- **已完成落地**：
  1. **生图资产母版与自动化九宫格管线**：[tools/build_retro_ui_atlas.py](../../tools/build_retro_ui_atlas.py) 将 5 张重铁锈 Pip-Boy 2000 正交母版自动去背并打包为 `1024×1024` 贴图集 [retro_atlas.png](../../engine/files/ce.dat/art/ui_retro/retro_atlas.png)（18 个模块化组件），同步生成编译期坐标/九宫格表 [mui_retro_atlas_data.h](../../engine/src/mui_retro_atlas_data.h)。
  2. **SDL2 九宫格与重做旧皮肤引擎**：新增 [mui_retro_atlas.{h,cc}](../../engine/src/mui_retro_atlas.cc) 与平滑贴图接口 `muiRgbaTextureSmooth()`，全量重构 [mui_skin.{h,cc}](../../engine/src/mui_skin.cc)、[mui.cc](../../engine/src/mui.cc)（彻底去除 `kIndustrialWastelandTheme = kClassicModernTheme` 绿框继承，升级分段选择器为烟熏 LED 槽 + 宝石红电木钮）、[mui_items.cc](../../engine/src/mui_items.cc)（全套古铜重锈物品格与筛选卡）、[mui_radial.cc](../../engine/src/mui_radial.cc)（重锈 8 扇区机械黄铜轮盘）与 [mui_icons.cc](../../engine/src/mui_icons.cc)（统一直通 Alpha 消除软件渲染黑底）。
  3. **主题收敛与配置兼容**：保留「现代简绿 (`0`)」，默认启用「1998 原版复古 (`1`)」，正式下线「Pip-Boy 复古绿 (`2`)」并在 [game_config.cc](../../engine/src/game_config.cc) 自动将旧配置 `2` 迁移至 `1`。
  4. **三端形态识别与渐进式披露控件库**：新增 [mui_disclosure.{h,cc}](../../engine/src/mui_disclosure.cc)（`UiFormFactor` 自动/手动四档识别、`MuiSlideDrawer`、`MuiTooltipPopover`、`MuiAccordionBar`、`MuiFoldLatch`），落地主界面重锈配电盘与「更多 >」次级抽屉（[mui_main_menu.cc](../../engine/src/mui_main_menu.cc)）、掌机/手机/平板三端渐进式 HUD（[touch_hud.cc](../../engine/src/touch_hud.cc)、[exploration_ux.cc](../../engine/src/exploration_ux.cc)）、背包折叠手风琴（[mui_inventory.cc](../../engine/src/mui_inventory.cc)）及控制中心双主题+终端形态设置（[mui_preferences.cc](../../engine/src/mui_preferences.cc)）。
- **验证状态**：
  - WSL2 `ASan+UBSan` 全量构建与 `ce_unit_tests` **`27/27` 全部通过**（含新增 [mui_retro_ui_test.cc](../../engine/tests/mui_retro_ui_test.cc)、`cjk_font_coverage_test`、`chinese_ui_localization_test`、`message_dbcs_test` 960 条三语对齐）。
  - `script_serialization_test.py` 通过（`2,328 + 608`）。
  - `linux-touch` + 新打包 `ce.dat`（44 条目）在 HF 1.6.2D 全 28 Mod 实景下通过 `retro_ui_mainmenu` 与 `retro_ui_three_devices` 自动化剧本，实景引擎渲染截图归档于 [docs/ui-redesign/live_captures/](live_captures/)。
