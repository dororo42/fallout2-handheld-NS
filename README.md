# Fallout 2 Handheld (HF 1.6.2D 安卓掌机深度定制版) `v1.4.0`

> ## 🎮 Nintendo Switch 用户看这里
> 本仓库是 Switch 移植分支：**到 [Releases](https://github.com/dororo42/fallout2-handheld-NS/releases) 下载 `Fallout2-Handheld-v*-switch-sd-overlay.zip`，解压到 SD 卡根目录，再把自备的游戏本体（`master.dat`、`critter.dat`、`data/`、`sound/`、`fallout2.cfg`）放进 `sdmc:/switch/fallout2-handheld/`，按住 R 启动任一游戏进入 hbmenu 运行即可**（想要 HOME 菜单图标可用 Sphaira 创建转发器，不需要密钥）。完整说明见下方「Nintendo Switch 版」章节；下面的安卓 APK 内容与 Switch 无关。

基于 `fallout2-ce`（Community Edition 移动端分支）重构定制的《辐射 2》Android 掌机版，专为 **5.5 英寸 1080p（16:9 横屏）内置实体手柄安卓掌机**、`4:3 / 3:2` 小屏复古掌机与 Android 平板优化，完整适配 **HF 1.6.2D**（RPU 2.4.34 + 拓展队友 + 语音头像包 + 中文整合）。

- **当前版本**：`v1.4.0`（见 [VERSION](VERSION)，更新记录见 [CHANGELOG.md](CHANGELOG.md)，可直接前往 [GitHub Releases](https://github.com/haha2345/fallout2-handheld/releases) 下载编译签名好的 APK）
- **开源单仓库**：<https://github.com/haha2345/fallout2-handheld>（已整合 `engine/` C++/Android 引擎源码、构建工具与 HF 1.6.2D 掌机修复层）
- **问题反馈 / 联系邮箱**：`woden3702@gmail.com`
- **玩家交流 QQ 群**：`1141653394`

---

## 实机运行截图

| 主菜单（内置邮件与 GitHub 入口） | 掌机与 Mod 控制中心 |
| :---: | :---: |
| ![主菜单](docs/screenshots/01_main_menu.png) | ![控制中心](docs/screenshots/03_control_center.png) |

| 战斗走近预演与掩体透视剪影 | VATS 部位瞄准与绿线人体靶框 |
| :---: | :---: |
| ![走近攻击预演](docs/screenshots/04_combat_approach.png) | ![部位瞄准](docs/screenshots/05_vats_called_shot.png) |

| 对话终端与已读标记 | 四区交易面板与自动配平瓶盖 |
| :---: | :---: |
| ![NPC 对话](docs/screenshots/06_dialog.png) | ![交易界面](docs/screenshots/07_barter.png) |

| 三栏钢板背包与过滤 | 关于页面与离线诊断日志分享 |
| :---: | :---: |
| ![背包界面](docs/screenshots/08_inventory.png) | ![离线日志与关于](docs/screenshots/02_about_logs.png) |

---

## 核心特性

1. **彻底根治安卓中文乱码与高清 `MiSans` 渲染**
   - 内置 `MiSans-Medium.ttf`、`MiSansLatin-Medium.ttf`、`MiSansLatin-Demibold.ttf` 取代臃肿字库，修复初始化时序与字库槽位竞争缺陷，实现 `8` 页 `1024×1024` LRU 分页动态字形图集与描边渲染，简/繁/英三语新增条目零缺字。
2. **HF 1.6.2D 多 Mod 深度排障与脚本补丁**
   - 补丁移除 `scripts\glochkzf.int` 误触发 `signal_close_game` 的启动强退问题；
   - 修正 `mods_order_handheld.txt` 加载顺序（`talking_heads_audio.dat` 先于 `talking_heads.dat`，消除 18 个脚本降级），启用汉化路标 `WM_CHS_v0.5.dat`、狗肉补丁 `DOGMET.dat`、高清动画 `Z_UP_video.dat` 与车辆模型 `D_car.dat`；
   - 清洗并统一 66 个 `.msg`（纯 GBK）与 7 个 `.ini` 覆盖层，补全队友护甲外观与缺失对话条目（详见 [docs/MOD_AUDIT_REPORT.md](docs/MOD_AUDIT_REPORT.md)）。
3. **1998 废土工业风 UI 与掌机一等公民操控**
   - 原生支持 `SDL_GameController` + Android KeyCode 双通道手柄输入与震动反馈，支持 Xbox / Switch（`ABXY` ↔ `BAYX`）一键切换，自定义探索/战斗改键与菜单 UI 键位作用域严格隔离，触控与手柄 0ms 自动无缝切换；
   - **单级全宽“掌机与 Mod 控制中心”**（浏览掌机页签时自动收起左栏释放横向空间、三档 HUD 复杂度预设、即时保存与一键重置本页默认、无线传档快捷入口）；
   - 重塑背包三栏（`30 dp` 三槽预设解耦存/换装、右栏底部常驻 `[锁定/废品/轮盘]` 工具条破除焦点死区）、对话终端+历史回看、四区交易（双层宽按钮 + 手柄聚焦物品实时检视条 + 七段 LED 比价与 `[Select]` 配平瓶盖）及 **单页 ≤8 扇区按住快拨（Hold & Flick）系统/战术双轮盘**。
4. **现代战斗、任务日志与探索体验（持续演进的可配置 CRPG 交互闭环）**
   - **手柄技能与目标瞄准闭环**：直控模式下选定主动技能或“对目标使用物品”自动切入临时战术准星、首帧智能吸附（支持对主角自身与队友急救/医疗、对门箱/陷阱开锁维修、对 NPC 偷窃）、十字键 `◀/▶` 切换目标、`A` 施放、`B` 取消及智能开锁条 `X` 键直开；
   - **实时废土任务追踪与四态日志**：接取/完成任务弹出 CRT 顶部提示横幅（读档静默不误报），`LB` 轮盘与 Pip-Boy 直达 `[进行中 / 已完成 / 全部 / 按地区]` 四态日志，支持最多 3 条置顶追踪并联动 `Select` 区域情报卡与世界大地图闪烁追踪靶标（元数据存侧车 `handheld_meta.ini`，零侵入原版 `SAVE.DAT`）；
   - **战斗辅助与 HUD 人体工学**：`Approach & Attack` 走近攻击绿色虚线路径与 AP 浮标预演、战斗纯移动一键 `B` 键撤销并全额退还 AP、4 种战术自动战斗风格（均衡 / 激进突袭 / 保守风筝 / 续航自愈）、柱体遮挡红绿透视剪影、敌人血条与致残状态徽标、投掷/爆炸波及环、友军误伤脉冲警示、`42 dp` 四角按钮与 `36 dp` 实高+防穿透武器模式条、中央浮卡互斥协调器、VATS 绿线人体靶框部位瞄准、仅敌方回合加速及腰带快捷医疗；
   - **探索与掌机交互**：点击空包裹/无掉落尸体/上锁箱动态世界反馈气泡、主动搜索声呐脉冲、重叠目标点选消歧、免开界面悬浮快捷拾取卡、智能上锁快捷开锁辅助条、左缘可折叠队友头像角标、自定义战术轮盘槽位、彩色分类全自动地图与 HUD 右上角实时雷达小地图、大地图 `1x/2x/3x` 行军调速与遭遇侦察横幅；
   - **装备、攻略与无线传档**：背包**保底锁定防丢**（保护已穿戴件及最后 1 件，放行多余同名战利品出售）+ 废品标记交易页一键清仓、`战斗装 / 交涉装 / 技术装` 三套装备预设一键切换与长按覆写、可视化掌机手柄按键图解与自由改键页面、内置 19 章全地图全分支真实攻略百科（Pip-Boy 离线速查），以及局域网二维码无线扫码传档（免数据线手机/电脑浏览器直接上传下载 `.zip` 存档并同步任务追踪侧车）。
5. **高感知掌机体验套件（`v1.3.0` / `v1.3.2` 新增）**
   - **三套实时主题与 `4:3 / 3:2` 紧凑适配**：支持在控制中心实时切换 `现代简绿 / 1998 工业风 / Pip-Boy 2000 复古磷光绿 CRT`（含声纳雷达轮盘与珊瑚红危险警示）及 `85% / 100% / 115%` UI 缩放预设；为 `4:3 / 3:2` 与 3.5 寸小屏重构背包/交易 2 栏布局、HUD 自动避让与 Android 动态密度 `320 dp` 短边保底；
   - **存档直接覆盖、内置金手指与 Zip64 大包导入引导**：存档页面支持直接覆盖已有手动档及快速档转正（配居中新旧存档对比确认弹窗，手柄默认焦点停在取消）；控制中心可按需开启内置金手指（默认关闭、不占轮盘，`SAVE.DAT` 100% 原生兼容）；修复 2–4 GiB Zip64 官方整合包导入偏移问题并在导入完成页清晰提示可安全删除原压缩包；
   - **体验与稳定性精修（`v1.3.2`）**：新增战斗 HUD 外置「自动战斗」一键胶囊开关（开启期间点击/长按/动画中/`B` 键均可即刻停火）、三档探索镜头平滑自动跟随、控制中心内置 `mods_order.txt` Mod 可视化启停管理、小地图长按地图键快捷恢复、RPU 丹恩城任务弹窗对齐防重播、跑图 60 FPS 保活与手柄切页首按 `A` 零丢键修复；
   - **三大独立立项完整落地（`v1.3.3`）**：① **内置「废土主角修改器」**（六大分区：状态/属性/技能/119 项专长与特征/声望物资/6 项无痕开关含无限弹药与无限汽车能源 + 一键撤回本次修改，严格限定主角 `gDude`）；② **国内极速免费 OTA 在线更新**（4 路 jsDelivr 热更新镜像清单并发竞速、`HTTP 206` 断点续传与游戏内后台非阻塞下载、SHA-256 校验与主菜单安全安装护栏）；③ **游戏内三标签完整报错诊断中心与零成本一键直发邮箱**（首屏直显 `0x8202` 等原始十六进制错误码、全部 Mod 顺序及崩溃堆栈，通过 Cloudflare Pages 国内免代理直连 + Worker 双路转发直达 `woden3702@gmail.com`，主菜单/暂停菜单/控制中心三处直达，支持离线队列自动补发与卡死弹窗直发）；
   - **社区实机报错集中清零（`v1.3.4`）**：修复察觉专长查看目标 `snprintf` 崩溃（类型安全 `proto_format_safe.h`）、地图边缘地板光照越界崩溃、战斗动画结束空指针崩溃；中文 `.msg` 字段扩至 4096 并支持无 DBCS 重试与英文回退、彻底移除对话缺文本 `exit(1)` 强杀；修复失焦 `focus paused` 误报卡死弹窗，并为无应用帧崩溃补齐 Android Tombstone 堆栈兜底合并；
   - **重锈复古工业 UI × 157 任务渐进引导大升级（`v1.4.0`）**：全新预渲染 1998 重锈 Pip-Boy 2000 硬件图集与零接缝九宫格 UI（默认「1998 原版复古」主题、掌机/手机/平板三形态统一轮盘/抽屉/经典底座与拟物拳击踢击图标）、157 项全流程渐进式 CRPG 任务引导与一键声呐扫描（零污染 `SAVE.DAT`）、VATS 瞄准界面按 8 类生物形态自适应呈现、废土主角修改器全 6 页签重排版，以及战斗对象销毁保护、`.msg` 中文目录别名回退、存档目录递归自建与 RPU 丹恩/蜥蜴城/红镇三城任务自愈。
6. **离线黑盒日志与崩溃追溯（无 PC 连接也可排障）**
   - 详见下方「离线崩溃与诊断日志」章节。

---

## 离线崩溃与诊断日志（无需连接电脑）

考虑到外出携带掌机或平板游玩时不方便连接电脑 `adb logcat`，本版本内置了完整的离线自包含黑盒日志与原生崩溃捕获体系：

- **用户可直接浏览的日志路径**（安卓 11–15 文件管理器可直接访问，无需 Root）：
  `/sdcard/Android/media/io.github.imbaner.fallout2ce/logs/`
  （同时应用私有目录 `/sdcard/Android/data/io.github.imbaner.fallout2ce/files/logs/` 会同步保留镜像）
- **生成的文件说明**：
  - `session_latest.log` / `session_prev.log`：实时记录带时间戳的游戏事件（切图、存档、对话、模组挂载、脚本报错、前后台切换），自动轮转（上限 2 MB）；
  - `native_crash_<epoch>.log` / `crash_latest.log`：C++ 层捕获 `SIGSEGV`、`SIGABRT`、`SIGFPE`、`SIGILL`、`SIGBUS` 及 `std::terminate` 时，使用异步信号安全栈回溯（`_Unwind_Backtrace` + `dladdr`）记录崩溃信号、故障地址、调用栈偏移及崩前最近 20 条操作上下文；
  - `java_crash_<timestamp>.log`：捕获主进程或 `:import` 导入进程未处理 Java 异常堆栈；
  - `hang_latest.log` / `hang_<timestamp>.log`：Android 看门狗检测到无响应卡死时记录当时上下文；
  - 下次启动时自动汇总最近崩溃弹窗提示，并永久归档最近 10 份报告。
- **一键导出/分享日志**：
  - 在 **设定 → 关于 → 导出或分享诊断日志（分享）** 或 **回报问题** 弹窗点击 **分享**，会生成包含 `report + session_latest/prev + crash_latest + hang_latest` 的 `diagnostic_<timestamp>.log`，并通过系统 `ContentProvider` 拉起系统分享面板（兼容微信、QQ、邮件或另存至文件）。
  - 也可通过电子邮件直接联系 `woden3702@gmail.com` 或加入玩家交流 QQ 群 `1141653394` 并附上该 `.log` 文件。

---

## 安装与部署指南

> [!IMPORTANT]
> 本开源仓库**不包含**任何受版权保护的《辐射 2》游戏本体资产（`master.dat`、`critter.dat`、`HF 1.6.2D` 整合包、构建产物 `.apk` 等）。请使用您合法拥有的正版《辐射 2》与相应补丁包。

1. **获取安装包（推荐直接下载 GitHub Release 编译成品，或自行从源码构建）**
   - 直接从 [GitHub Releases](https://github.com/haha2345/fallout2-handheld/releases) 下载 `Fallout2-Handheld-HF162D-v1.4.0-arm64.apk`（或详见下方「从源码构建」本地生成）。
2. **导入游戏数据与掌机修复包**
   - 首次启动可通过 App 内置导入界面导入电脑端 **HF 1.6.2D** 游戏文件夹或压缩包（`.zip` / `.7z` / `.rar`）；
   - 将仓库 `releases/` 目录下的修复包与配置覆盖到设备的游戏目录（或直接运行 `tools/deploy_to_handheld.ps1`）：
     - `releases/zz_hf162d_handheld_fix.dat` → 游戏目录 `mods/zz_hf162d_handheld_fix.dat`
     - `releases/mods_order_handheld.txt` → 游戏目录 `mods/mods_order.txt`
     - `releases/handheld_overlay/` → 覆盖 `ddraw.ini`、`mods/*.ini` 与离线攻略覆盖文件 `handheld_guide.txt`
     - 清理原整合包遗留散文件 `data/text/CHS/{dialog/VCCasidy.msg, dialog/ectrappr.msg, game/map.msg, game/scrname.msg}`，避免高优先级散文件覆盖修复 `.dat`。
   - 注：由于开源仓库不托管受版权保护的游戏/Mod 脚本与文本资产，克隆源码后若本地尚无 `releases/zz_hf162d_handheld_fix.dat`，可指向你合法拥有的 **HF 1.6.2D** 游戏目录一键生成（详见下方「从源码构建」第 2 步）。

---

## Nintendo Switch 版（大气层 Atmosphere 自制系统）

本仓库已将 Nintendo Switch 移植与掌机主线合入同一 `main` 分支：**Switch 引擎交叉编译全部在 GitHub Actions 完成，无需也不建议在本地编译**。

> **直接下载**：到 [Releases](https://github.com/dororo42/fallout2-handheld-NS/releases) 取最新的 `Fallout2-Handheld-v*-switch-sd-overlay.zip`（解压到 SD 卡根目录即可，不含游戏本体）。想尝鲜每次提交的构建，用下方 Actions 产物。

### 1. 产物分工（先分清 3 个包，操作顺序不乱）

| 包 | 来源 | 内容 | 作用与放法 |
|---|---|---|---|
| **项目 SD 覆盖包**（按大气层 SD 根目录结构） | [Releases](https://github.com/dororo42/fallout2-handheld-NS/releases) 里的 `Fallout2-Handheld-v*-switch-sd-overlay.zip`（由 `Switch (NX) build` 产物组装，附 SHA256 清单）；开发版可用 GitHub Actions 产物 `fallout2-handheld-switch` 中的 `SD-Overlay/` | `switch/fallout2-ce.nro`（引擎主程序）、`switch/fallout2-handheld/` 下的 `ce.dat/`（MiSans 字体 + 掌机中文 UI + 任务引导，项目自有资产）、`ddraw.ini`、`handheld_guide.txt`、`mods/mods_order.txt` 与 `mods/*.ini` | **不含游戏本体**。直接解压到 **SD 卡根目录**（覆盖同名配置文件，不会碰你的 `master.dat`/`critter.dat`） |
| **HOME 菜单图标 / NSP 前端**（可选，**不需要密钥**） | 两种已验证方式：① 主机上的 **Sphaira**「创建转发器」指向 `sdmc:/switch/fallout2-ce.nro`；② 网页 [nsp-forwarder.n8.io](https://nsp-forwarder.n8.io/?advanced) 填同一路径生成 NSP | 生成的 `.nsp` | `.nsp` 用 **DBI / Awoo Installer** 安装到 HOME 菜单（不是直接解压到 SD 目录）；安装后仍会运行 SD 卡上的 `sdmc:/switch/fallout2-ce.nro`，更新引擎只需替换该 NRO。仓库自改的 nx-hbloader 派生跳板（`switch/pack_prebuilt_forwarder_nsp.sh`）真机有 pre-main 黑屏，**不推荐**，仅保留作实验 |
| **完整游戏目录**（用户自备） | 你合法拥有的游戏文件夹或压缩包 | `master.dat`、`critter.dat`、`data/`、`sound/`、`fallout2.cfg` 等 | 放到 **`sdmc:/switch/fallout2-handheld/`** 下（引擎启动后会 `chdir` 到此目录） |

> **基线版本提醒**：引擎与 `mods_order.txt` 针对 **HF 1.6.2D（RPU 2.4.34 + 拓展 mod）** 调校。若你的游戏包是**中文简体原版《辐射 2》**（`language=CHS`、带 `data/Text/CHS/`、无 `rpu.dat`），引擎同样可以直接运行它（掌机中文 UI、MiSans 字体与中文本体文字），`mods_order.txt` 会自动跳过 `mods/` 中不存在的 HF `.dat`；但它不包含 HF 的 RPU/拓展队友内容，也不需要（不能强行混用）HF 专用的 `zz_hf162d_handheld_fix.dat`。

### 2. 「放游戏数据」具体方法（推荐用电脑读卡器，几千个小文件解压最快）

**为什么不建议在 Switch 端解压游戏 zip**：原版/HF 游戏目录有上千个 `data/`、`text/` 小文件，在 Switch 上用 homebrew 解压到 exFAT/FAT32 SD 卡非常慢且容易卡；用 USB3 读卡器在电脑上解压拷贝通常一两分钟完成。

1. **关 Switch 机或安全退出 SD 卡访问**（大气层设置 → 托管 SD 卡 / 关机后拔卡，避免 FatFs 脏挂载损坏存档），把 SD 卡插进电脑读卡器（macOS/Linux 挂载 SD 卡分区，Windows 直接打开盘符，根目录可见 `Nintendo/`、`atmosphere/`、`switch/` 文件夹）。
2. **把游戏本体文件拷进游戏目录**（目标目录固定为 SD 卡上的 `switch/fallout2-handheld/`）：
   - 如果你的游戏压缩包**外面套了一层顶层文件夹**（例如解压后是 `Fallout 2/master.dat`、`Fallout 2/data/`），请进入这层文件夹，把它**里面的全部内容**（`master.dat`、`critter.dat`、`data/`、`sound/`、`fallout2.cfg` 等）复制到 SD 卡的 `switch/fallout2-handheld/` 下；
   - **正确示例**：`sdmc:/switch/fallout2-handheld/master.dat` 存在；
   - **错误示例**：`sdmc:/switch/fallout2-handheld/Fallout 2/master.dat`（多套一层目录会导致引擎找不到 `master.dat`！）。
   - 游戏目录里的 `Fallout2.exe`、`ddraw.dll`、`f2_res.dll` 等 Windows 程序 CE 引擎不会加载，保留在文件夹里也不影响运行（也可手动删掉节省空间）。
3. **把项目 SD 覆盖包解压到 SD 卡根目录**（选择「覆盖/替换同名文件」）：
   - 覆盖后确认以下关键文件就位：
     - `sdmc:/switch/fallout2-ce.nro`（引擎 NRO，NSP 前端也默认从这里读取它）
     - `sdmc:/switch/fallout2-handheld/ce.dat/fonts/cjk/MiSans-Medium.ttf`（中文字体）
     - `sdmc:/switch/fallout2-handheld/mods/mods_order.txt`（由 `mods_order_handheld.txt` 重命名而来）
     - `sdmc:/switch/fallout2-handheld/ddraw.ini` 与 `sdmc:/switch/fallout2-handheld/handheld_guide.txt`
4. **若你使用的是真正的 HF 1.6.2D 合并游戏目录**（`mods/` 内有 `rpu.dat` 等 HF 模组），再补上 HF 专用掌机修复层：
   - 将 `zz_hf162d_handheld_fix.dat` 放到 `sdmc:/switch/fallout2-handheld/mods/zz_hf162d_handheld_fix.dat`；
   - 该文件不在 git 仓库中托管（含派生脚本），可用 Python 脚本指向你自己的 HF 目录一键生成（纯 Python 数据脚本，不需要编译器）：
     ```bash
     python3 tools/audit_hf162d.py --game-dir "<你的 HF 1.6.2D 游戏目录>" --build-fix-only
     ```
     生成的 `releases/zz_hf162d_handheld_fix.dat` 拷入上述 `mods/` 即可。若是**不含 HF 模组的中文原版游戏目录，请勿放入 HF 专用修复包**。

### 3. 不用拔卡：通过局域网 WebDAV 把包下载到 Switch

如果你不想拔 SD 卡，也可以在电脑上起一个 WebDAV 服务指向存放压缩包的目录，然后在 Switch 上用支持 WebDAV/HTTP 的工具拉取：

- **电脑端**：确认 WebDAV 监听所有网卡（不是只监听 `127.0.0.1`）且防火墙放行对应端口。先用另一台设备或手机浏览器访问 `http://<电脑局域网IP>:<端口>/`，能看到目录列表即正常（WebDAV 标准响应码为 `207 Multi-Status`）。
- **Switch 端**：连同一 Wi-Fi（Switch 设置 → 互联网 → 测试连接看本机 IP 网段要和电脑一致）。
  - **传 zip 到 SD**：用支持 WebDAV 文件管理的 homebrew 或 DBI / FTP 工具把 zip 下载到 SD 卡；NSP 用 **DBI 或 Awoo Installer** 从 SD 安装（NSP 不需要也不能靠解压放进目录运行）。
  - **Sphaira 用户**：也可以直接用 Sphaira 文件浏览器找到 `sdmc:/switch/fallout2-ce.nro` 打开运行，或用 Sphaira 的「创建转发器」为 NRO 在 HOME 菜单创建图标（Sphaira 1.1.5 及修复版建议 Core Mode 保持 **3 (Default)**）。若希望获得完整应用内存，推荐下文「Title Takeover」或安装好的 NSP 前端启动。

### 4. 启动方式（强烈建议用全内存模式）

《辐射 2》整合包加载地图和语音资源较大，**尽量用完整应用内存模式启动**，不要用内存受限的「相册 applet 模式」：

1. **方式 A（推荐，已真机验证）——标准 NSP 前端**：在官方生成器 [nsp-forwarder.n8.io](https://nsp-forwarder.n8.io/?advanced)（TooTallNate `nsp-forwarder`）里把目标 NRO 路径设为 **`sdmc:/switch/fallout2-ce.nro`**，生成 NSP 后用 DBI 安装到 HOME 菜单。之后确保最新构建的 `fallout2-ce.nro` 始终放在 `sdmc:/switch/fallout2-ce.nro` 原位（更新引擎只需覆盖这个 `.nro`，无需重装 NSP）。
   - 注意：本仓库 `switch/forwarder/` 下基于 `nx-hbloader` 自改的同进程加载跳板在实机测试中卡在内部 NRO `main` 之前（纯黑屏），暂时不建议安装仓库 CI 里 `package-nsp` 打出的那个旧跳板 NSP，优先用上面的 n8.io 官方生成器。
2. **方式 B（零安装全内存）——Title Takeover**：在 HOME 菜单**按住 R 键启动商业游戏**（注意确认大气层 `override_config.ini` 未把它劫持到 `hbl.nsp`）进入全内存 hbmenu，运行 `fallout2-ce.nro`。
3. **方式 C（Sphaira 直接启动）**：在 Sphaira 文件管理器中打开 `sdmc:/switch/fallout2-ce.nro`（Sphaira 创建转发器时 Core Mode 保持 `3 (Default)`）。

### 5. 操作、中文与限制

- **手柄（Switch 原生任天堂键位）**：Switch 版默认开启 `Swap A/B & X/Y`（`abxy_swap=1`）并使用 Switch 风格提示图标（`button_style=1`）——**物理 A = 确认/攻击，物理 B = 返回/取消，X/Y 与屏幕提示一致**（因为 SDL 在 Switch 上按 Xbox 位置上报按键）。
  - 如果你之前已在卡上生成过 `fallout2.cfg` 且里面写着 `abxy_swap=0`，旧配置会覆盖新默认值：请在「掌机与 Mod 控制中心 → 操控手柄」里把「**互换 A/B 与 X/Y（Switch Layout）**」打开一次（或直接把 `fallout2.cfg` 中 `abxy_swap` 改为 `1`、`button_style` 改为 `1`）。
  - 参考上游 Switch 移植 `ryandeering/fallout2-ce-switch` 的防误退规则：**主菜单根层级按返回/Esc 不会直接退出游戏**（只会收起「更多」抽屉），要退出请走「更多」里的显式退出按钮。此外已移除了退出时手动 `fsdevUnmountDevice` 导致的退出黑屏假死（退出卸载由 libnx 自动完成）。
- **触控与中文**：沿用安卓掌机版的触控 HUD、双轮盘与交互；中文界面（`ce.dat` 的 MiSans 字体与 `ce.msg`）与游戏 `chs` 文本已实机验证正常显示。
- **已知差异**：屏幕键盘为 SDL2 英文 ASCII 键盘（角色名/存档名暂不能直接用屏幕键盘输中文）；手柄震动暂不可用；无安卓 OTA 在线更新与内置压缩包导入界面。

### 6. 存档与排障日志（反馈问题时发这些文件）

- 存档与配置都保存在 `sdmc:/switch/fallout2-handheld/` 内（`SAVEGAME`/`SLOT*`、`fallout2.cfg`、`mods/mods_order.txt`），与电脑版格式兼容。
- **会话日志**：`sdmc:/switch/fallout2-handheld/logs/session_latest.log`（以及轮转的 `session_prev.log`）——Switch 版已开启会话日志写入 SD 卡。
- **启动与阶段追踪日志**：`logs/switch_boot.log`（每次启动覆盖上一轮，上一轮保存在 `switch_boot.prev.log`）与 `logs/switch_phase.txt`（实时循环阶段心跳）。
- **`std::terminate` 崩溃报告**：`logs/crash_latest.log`。操作日志 `actions.log` 默认关闭（`fallout2.cfg` 里 `action_log=0`，需要时改为 `1`）。
- **黑屏时远程取日志**：在 Switch 安装 TooTallNate 的常驻模块 [`sys-autopilot`](https://github.com/TooTallNate/sys-autopilot) 后，即使前台游戏卡黑屏也能从电脑用局域网访问 `http://<Switch-IP>:4150/` 抓屏截图（`GET /screenshot`）和拉取上述 SD 日志，无需 GBAStation 在前台。
- 注意：Switch 静态 NRO 无信号级崩溃捕获（`SA_SIGINFO`/`sigaltstack` 不支持），若是段错误硬崩退回 HOME，`crash_latest.log` 可能不存在，此时优先提供 `logs/session_latest.log` 和 `logs/switch_boot.log`。

详细技术说明见 [`docs/SWITCH_PORT.md`](docs/SWITCH_PORT.md)。

---

## 从源码构建

### 1. 克隆仓库

```bash
git clone https://github.com/haha2345/fallout2-handheld.git
cd fallout2-handheld
```

### 2. 生成 HF 1.6.2D 掌机兼容修复包（`zz_hf162d_handheld_fix.dat`）

指向本地已解压合并的 **HF 1.6.2D** 游戏根目录（含 `master.dat` 与 `mods/`），生成 `releases/zz_hf162d_handheld_fix.dat`、`releases/mods_order_handheld.txt` 与 `releases/handheld_overlay/` 下的 7 个 GBK `.ini`（同目录 `handheld_guide.txt` 为仓库静态维护）：

```powershell
python tools\audit_hf162d.py --game-dir "<你的 HF 1.6.2D 游戏目录>" --build-fix-only
```

### 3. 构建 Android ARM64 Release APK

前置依赖：JDK 17、Android SDK、NDK `27.3.13750724`、CMake `3.22.1`、Python 3。
正式发布建议先在 `engine/.android-signing/`（已被 Git 忽略）下放置持久化 `release.keystore` 与 `release-keystore.properties`（需离线备份，保证后续覆盖升级与应用内更新签名一致）。

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_apk.ps1 -Variant Release -Abi arm64-v8a
```

构建完成后将输出至 `releases/Fallout2-Handheld-HF162D-v1.4.0-arm64.apk` 并自动生成 `.sha256` 校验文件，随后可运行离线整体验收脚本：

```powershell
python tools\verify_release.py
```

### 4. 运行 Linux ASan/UBSan 与单元测试（WSL2 / Linux）

```bash
cd engine
cmake -B out/build/linux-asan -G Ninja -DFALLOUT_DIAGNOSTICS=ON \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build out/build/linux-asan --target ce_unit_tests -j
ctest --test-dir out/build/linux-asan --output-on-failure
python3 tests/script_serialization_test.py
```

### 5. 更多文档与验证报告

- [版本更新记录与实机截图归档 (CHANGELOG)](CHANGELOG.md)
- [构建、测试与真机验证报告](docs/BUILD_AND_TEST_REPORT.md)
- [第三阶段人体工学重构与任务日志工程方案](docs/PHASE3_ERGONOMICS_UX_AND_QUEST_LOG_PLAN.md)
- [第二阶段掌机增强工程方案](docs/PHASE2_HANDHELD_ENHANCEMENTS_PLAN.md)
- [辐射 2 HF 1.6.2D 全地图全分支真实攻略集](docs/辐射2_HF162D_全地图全分支真实攻略集.md)
- [HF 1.6.2D 多 Mod 审计与脚本逆向报告](docs/MOD_AUDIT_REPORT.md)
- [掌机移植与现代化改造需求文档](docs/辐射2安卓掌机版移植与现代化改造需求文档.md)

---

## 许可与致谢

- 本项目源码遵循上游 [Sustainable Use License 1.0](LICENSE.md)（非商业/个人使用及开源分发规范，禁止商业售卖；保留全部原作者许可与版权声明）。
- 感谢上游项目：
  - [alexbatalov/fallout2-ce](https://github.com/alexbatalov/fallout2-ce)（Fallout 2 Community Edition）
  - 移动端移植作者与中文社区前置适配（`fallout2-ce-mobile`、`fallout2-ce-mobile-chs`）
  - RPU / UPU / sfall 开源团队及 HF 1.6.2D 中文整合贡献者
  - 小米 `MiSans` 字体家族（[engine/files/ce.dat/fonts/cjk/MiSans-LICENSE.txt](engine/files/ce.dat/fonts/cjk/MiSans-LICENSE.txt)）
