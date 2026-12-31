# Nintendo Switch（初代）移植说明 / Switch (NX) port

本仓库（fork `dororo42/fallout2-handheld-NS`）已将 Switch 移植与主线掌机审查修复合入 `main`，
在不改动游戏逻辑、掌机 UI 布局与本地化文本的前提下，把 HF 1.6.2D 掌机引擎交叉编译为 Switch 自制程序（`.nro`），
并提供可选的 NSP「前端」跳板源码与 CI 预编译跳板段。

- 移植基线源自上游 `main` @ `4c12f05`（v1.4.0）的 `switch-port`（提交 `01caf96`、`36104fd`），已合入本 fork 最新 `main` 审查修复。
- **本 fork 主要目标为 Nintendo Switch；所有构建与编译验证均在 GitHub Actions 完成，不在本地手工编译。**

## 1. 改动组成

| 路径 | 作用 |
|---|---|
| `engine/cmake/toolchain/switch.cmake` | devkitA64 工具链文件（保留异常/RTTI，`-D_GNU_SOURCE`） |
| `engine/CMakeLists.txt` | `SWITCH` 分支：portlibs SDL2/zlib、EGL/GLES 链接集、NACP→NSO→NRO 打包、排除桌面工具 |
| `engine/src/platform/switch/switch_platform.*` | 挂载 SD 卡并 `chdir` 到 `sdmc:/switch/fallout2-handheld` |
| `engine/src/win32.cc`、`svga.cc` | opengles2 渲染器、SDL2 屏幕键盘提示、按设备屏幕比例自适应 480 行逻辑高度 |
| `engine/src/touch.h`、`settings.h`、`game_config_migration.cc` | Switch 与安卓同待遇：touch-only 构建、移动 UI/触控 HUD 默认开启 |
| `engine/src/error_report.cc`、`action_log.cc` | 静态 NRO 无 dlfcn；libnx 无 `SA_SIGINFO`（不装信号处理器，保留 `std::terminate` 钩子与 `logs/session_latest.log`） |
| `engine/src/file_find.*`、`save_storage.cc`、`tile.cc` | newlib 缺 `fstatat/dirfd/O_DIRECTORY/O_CLOEXEC` 的回退 |
| `engine/os/switch/` | NRO 图标与中文安装说明 |
| `.github/workflows/switch-build.yml` | GitHub Actions：官方 `devkitpro/devkita64` 容器出 `.nro/.nso` + 前端跳板预编译段 |
| `switch/forwarder/`、`switch/build_forwarder_nsp.sh`、`switch/pack_prebuilt_forwarder_nsp.sh` | NSP 前端跳板源码（nx-hbloader 衍生，ISC）与本机 NSP 打包脚本（需自备 hacBrewPack 与自己的 keys） |

## 2. 构建 / Build（走 GitHub Actions）

- 推送代码到 `main` 或 `switch-port`、对相关分支提 PR，或在 Actions 页面手动运行 `Switch (NX) build`（支持 `workflow_dispatch`）即自动构建。
- 运行完成后在该次运行的 **Artifacts** 下载 `fallout2-handheld-switch.zip`，内容见 `README-switch.txt`。
- 产物只含开源二进制（引擎 `.nro/.nso`、跳板 exefs/control）与打包脚本/文档/SHA256，**不含游戏素材、不含任何密钥、不含 NSP 成品**。
- 若仓库管理员在 GitHub Secrets 配置了 `PROD_KEYS_B64`（推送 `prod.keys` 的 base64，不写入 git/产物），`push` 或手动触发时 `package-nsp` job 会在 CI 内从固定 commit 源码编译 `hacBrewPack v3.05` 并产出加密好的 NSP artifact `fallout2-handheld-switch-nsp`（该 job 强制跳过 `pull_request`，密钥绝不出现在日志与 artifact 中）；未配置 Secret 时只产核心引擎与预编译段包，或用手工脚本本机打包。
- 如需自行在电脑上调试交叉编译环境（非本 fork 常规流程），标准依赖为 devkitPro pacman 包
  `devkitA64 libnx switch-sdl2 switch-zlib switch-mesa switch-libdrm_nouveau switch-tools`，使用
  `engine/cmake/toolchain/switch.cmake` 配置 CMake 即可。

## 3. 安装与启动要点

1. `fallout2-ce.nro` → 固定放到 `sdmc:/switch/fallout2-ce.nro`（与 NSP 前端默认路径一致）。
2. HF 1.6.2D 游戏内容放到 `sdmc:/switch/fallout2-handheld/`，并按 `releases/` 叠加掌机修复层（`mods_order.txt`、`handheld_overlay/`、`zz_hf162d_handheld_fix.dat`）。
3. 建议用 **Title Takeover**（按住 R 启动游戏进 hbmenu）或 **NSP 前端** 启动，以获得完整应用内存；相册 applet 模式内存较小。
4. NSP 前端需用你自己的 `prod.keys` 与 `hacBrewPack` 在**自己电脑上**把 CI 预编译的 `forwarder-exefs/` 打包为 `.nsp`（执行 `pack_prebuilt_forwarder_nsp.sh`，无需本机编译）。
   密钥不上传 GitHub、不放入任何 artifact；请用 Lockpick_RCM 从自己的主机导出，不要下载网上他人密钥。
5. 详细步骤与排障说明见 `engine/os/switch/README-switch.txt`。

## 4. 提 PR / Contributing 与纪律

- 请勿提交任何密钥（`prod.keys`/`title.keys` 等，已在 `.gitignore` 忽略 `*.keys`）、游戏素材、`.nro/.nsp` 产物或个人日志；只提交源码与文档。
- 非发布版本不修改 `VERSION` / `engine/VERSION`，不打 tag、不发布 Release。
- 遵守仓库根目录 `AGENTS.md`：显式 `git add <path>`，不用 `git add .` / `git add -A`；绝不 force-push `main`。
- 所有编译构建走 GitHub Actions，不在本地跑编译；Switch 专属改动放在 `#ifdef __SWITCH__` 守卫或 `engine/src/platform/switch/`、`engine/os/switch/` 下，避免影响安卓/桌面构建（CI 同时验证安卓 NDK 编译与 C++/Java 单元测试）。

## 5. 实机验证结论与启动/按键要点（2026-12-31 更新）

- **NSP 启动**：仓库 `switch/forwarder/` 自改的 `nx-hbloader` 派生跳板（同进程 CodeMemory 加载内嵌 NRO）在实机上卡在内部 NRO `main()` 之前（纯黑屏、`main` 第一行日志都没执行到）。**已真机验证可用的是官方标准生成器 [nsp-forwarder.n8.io](https://nsp-forwarder.n8.io/?advanced)（TooTallNate `nsp-forwarder`）**：目标路径填 `sdmc:/switch/fallout2-ce.nro` 生成 NSP 安装后，从 HOME 启动正常；更新引擎只需覆盖 SD 上的 `sdmc:/switch/fallout2-ce.nro`。
- **手柄原生映射与黑屏根因**：Switch 版默认开启 `abxy_swap=1`、`button_style=1`（`settings.h` `__SWITCH__` 分支），因为 SDL 在 Switch 手柄上按 Xbox 位置映射（物理 A 变成 `SDL_CONTROLLER_BUTTON_B`）。若 `abxy_swap=0` 留在旧 `fallout2.cfg` 中，物理 A 会被当成返回键导致点【设定/新游戏】触发退出。
- **退出卸载与主菜单防误退**：移除了 `atexit` 里的 `fsdevUnmountDevice`（实测死锁在黑屏退不出）；并按上游 `ryandeering/fallout2-ce-switch` 的 Switch 规则在主菜单 `__SWITCH__` 下禁用 Esc/顶层返回直接退出（保留「更多」抽屉里的显式退出按钮）；补上了 `muiPreferencesScreenRun` 漏掉的手柄 B 返回。
- **远程排障工具**：Switch 装 TooTallNate 的 `sys-autopilot`（常驻 sysmodule，端口 `4150`）后，即使前台游戏卡黑屏也能远程抓屏和拉 SD 日志（`logs/session_latest.log`、`logs/switch_boot.log`、`logs/switch_phase.txt`）。访问局域网地址请绕过本机 HTTP 代理（如 `curl --noproxy '*'`）。

## 5. 已知限制与真机待验证清单

已知限制：
- 屏幕键盘为 SDL2 英文 ASCII 布局，暂不能直接输入中文姓名（后续可接 libnx `swkbd` 系统中文输入法）。
- 震动不可用（SDL2 `SDL_HAPTIC_DUMMY`）；不支持信号级崩溃捕获（仅 `std::terminate` 钩子与 `logs/session_latest.log`、`actions.log`）。
- NSP 成品因加密需要密钥，不在 GitHub CI 生成；CI 提供免编译打包的 `forwarder-exefs/` 与脚本供用户本机一键生成 NSP。
- 调试追踪（`logs/switch_boot.log`、`logs/switch_phase.txt`）为**按需开启**：在 SD 卡上创建空文件 `sdmc:/switch/fallout2-handheld/logs/trace.enable` 后重启游戏才会写入（每次启动检查一次；心跳最多每 200 ms 写一次）。平时不开，避免每个输入事件都写 SD 卡。

真机待验证清单（按优先级）：
1. **启动内存与主菜单**：Title Takeover / NSP 前端能否进入主菜单（无 `master.dat` 时正确报错到日志）。
2. **中文渲染**：MiSans 字体图集与 GBK `.msg` 是否正常显示（依赖 `ce.dat` 在 `DATA`/游戏目录能被 `SDL_RWops` 正确读取）。
3. **手柄映射**：默认 Nintendo 布局还是 Xbox 布局、控制中心 ABXY 切换是否顺手；Joy-Con 分体横握行为。
4. **触控**：双轮盘、HUD 按钮在 720p 逻辑映射下的可点性。
5. **屏幕键盘**：新建角色时是否弹出、ASCII 输入是否正常。
6. **存档与设置持久化**：`SAVE.DAT`、`handheld_meta.ini`、`mods/mods_order.txt` 写入 SD 卡后重启是否保留。
7. **大地图载入耗时**：丹恩城等大地图与世界地图切换时间。
8. **日志落盘**：`sdmc:/switch/fallout2-handheld/logs/session_latest.log` 与游戏目录 `actions.log` 是否生成及内容是否完整。
