# Nintendo Switch（初代）移植说明 / Switch (NX) port

本分支（`switch-port`）在 **不改动任何游戏逻辑、掌机 UI 与本地化代码** 的前提下，把 HF 1.6.2D 安卓掌机版引擎交叉编译为 Switch 自制软件（`.nro`），并提供可选的 NSP「前端」跳板源码。基于上游 `main` @ `4c12f05`（v1.4.0）。

This branch cross-compiles the handheld engine to a Nintendo Switch homebrew `.nro` (devkitA64 + libnx + SDL2 portlibs) with the handheld UI, gamepad layer, touch HUD and MiSans Chinese UI unchanged, and adds the source of an optional NSP forwarder. Rebase it onto upstream `main` to pick up new releases.

## 1. 改了什么 / What changes

| 路径 | 作用 |
|---|---|
| `engine/cmake/toolchain/switch.cmake` | devkitA64 工具链文件（保留异常/RTTI，`-D_GNU_SOURCE`） |
| `engine/CMakeLists.txt` | `SWITCH` 分支：portlibs SDL2/zlib、EGL/GLES 链接集、NACP→NSO→NRO 打包、排除桌面工具 |
| `engine/src/platform/switch/switch_platform.*` | 挂载 SD 卡并 `chdir` 到 `sdmc:/switch/fallout2-handheld` |
| `engine/src/win32.cc`、`svga.cc` | opengles2 渲染器、屏幕键盘提示、按设备屏幕取分辨率 |
| `engine/src/touch.h`、`settings.h`、`game_config_migration.cc` | Switch 与安卓同待遇：touch-only 构建、移动 UI/触控 HUD 默认开启 |
| `engine/src/error_report.cc`、`action_log.cc` | 静态 NRO 无 dlfcn；libnx 无 `SA_SIGINFO`（保留 `std::terminate` 钩子） |
| `engine/src/file_find.*`、`save_storage.cc`、`tile.cc` | newlib 缺 `fstatat/dirfd/O_DIRECTORY` 的回退 |
| `engine/os/switch/` | NRO 图标与中文安装说明 |
| `.github/workflows/switch-build.yml` | GitHub Actions：`devkitpro/devkita64` 容器出 `.nro` |
| `switch/forwarder/`、`switch/build_forwarder_nsp.sh` | NSP 前端跳板（nx-hbloader 衍生，ISC）与打包脚本（需自备 hacBrewPack 与自己的 keys） |

## 2. 构建 / Build

```bash
# 依赖：devkitPro pacman -S devkitA64 libnx switch-sdl2 switch-zlib switch-mesa switch-libdrm_nouveau switch-tools
export DEVKITPRO=/opt/devkitpro PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
cd engine
cmake -B out/build/switch -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/switch.cmake -DFALLOUT_DIAGNOSTICS=OFF .
ninja -C out/build/switch          # -> out/build/switch/fallout2-ce.nro
```

GitHub Actions 会在推送到 `switch-port` 或对其提 PR 时自动执行同一流程。

## 3. 安装 / Install

1. `fallout2-ce.nro` → `sdmc:/switch/`。
2. 把合法拥有的 HF 1.6.2D 游戏文件夹内容放到 `sdmc:/switch/fallout2-handheld/`，并按 `releases/` 叠加掌机修复层（`mods_order.txt`、`handheld_overlay/`、`zz_hf162d_handheld_fix.dat`）。
3. 建议以 Title Takeover（按住 R 启动任意游戏进 hbmenu）或 NSP 前端启动，以获得全部内存。
4. 详见 `engine/os/switch/README-switch.txt`。

## 4. 跟进上游 / Staying in sync

```bash
git fetch upstream && git rebase upstream/main switch-port   # 解决冲突后
ninja -C engine/out/build/switch                                # 增量编译
```

## 5. 提 PR / Contributing

- 请勿提交任何密钥、游戏素材、`.nro/.nsp` 产物或个人日志；只提交源码与文档。
- 不要修改 `VERSION` / `engine/VERSION`（版本号由上游发布流程统一管理）。
- 遵守仓库根目录 `AGENTS.md`：显式 `git add <path>`，不用 `git add -A`。
- Switch 专属改动请放在 `#ifdef __SWITCH__` 守卫或 `engine/src/platform/switch/`、`engine/os/switch/` 下，避免影响安卓/桌面构建。

## 6. 已知限制 / Known limitations

- 屏幕键盘为 SDL2 内置英文布局，无法输入中文姓名；震动不可用（`SDL_HAPTIC_DUMMY`）。
- 无信号级崩溃捕获，仅 `std::terminate` 钩子与 `logs/session_latest.log`。
- 载入速度取决于 SD 卡；真机验证清单见 `docs/BUILD_AND_TEST_REPORT.md`（Switch 段落待补）。
