Fallout 2 Handheld for Nintendo Switch（初代）—— 安装与使用说明
================================================================

前提
----
1. 一台已安装 Atmosphère 自制系统（CFW）的 Nintendo Switch（初代，含 Lite/OLED）。
   本产物只含开源引擎程序（.nro/.nso）与前端跳板预编译段，不含任何《辐射 2》游戏素材。
2. 你合法拥有的《辐射 2》+ HF 1.6.2D 整合包（电脑版文件夹，含 master.dat、critter.dat、mods/ 等）。

从哪里获取构建产物（GitHub Actions CI 构建，不在本地编译）
--------------------------------------------------------
在本仓库 GitHub 页面进入 Actions -> "Switch (NX) build" 运行记录，下载 artifact：
  fallout2-handheld-switch.zip
解压后包含：
  fallout2-ce.nro                     Switch 自制程序主文件（可直接 hbmenu 运行）
  fallout2-ce.nso                     NSO 版本（备用）
  README-switch.txt                   本说明
  SHA256SUMS.txt                      文件校验值
  forwarder-exefs/                    NSP 前端跳板的预编译 ExeFS / Control 段（无需本机编译）
  pack_prebuilt_forwarder_nsp.sh      用 hacBrewPack + 你自己的 prod.keys 在本机把 NSP 打出来的小脚本

若仓库配置了 GitHub Secret PROD_KEYS_B64，push 触发构建时还会额外生成 artifact：
  fallout2-handheld-switch-nsp.zip   已加密打包好的可安装 NSP（含 .nsp、fallout2-ce.nro、README 与 SHA256）

安装步骤
--------
1. 把 fallout2-ce.nro 放到 SD 卡的：
       sdmc:/switch/fallout2-ce.nro
   （请保持这个文件名与位置：hbmenu 直接运行和 NSP 前端默认都从这里读取它。）
2. 在 SD 卡上建立游戏目录  sdmc:/switch/fallout2-handheld/ ，把 HF 1.6.2D 游戏文件夹里的
   **全部内容**（master.dat、critter.dat、patch000.dat、DATA\、mods\、ddraw.ini 等）复制进去。
   整合包通常数 GB，请使用高速 SD 卡并耐心复制。
3. 按本仓库 releases/ 的掌机修复层叠加到游戏目录：
     releases/zz_hf162d_handheld_fix.dat  →  sdmc:/switch/fallout2-handheld/mods/zz_hf162d_handheld_fix.dat
     releases/mods_order_handheld.txt     →  sdmc:/switch/fallout2-handheld/mods/mods_order.txt
     releases/handheld_overlay/           →  覆盖到  sdmc:/switch/fallout2-handheld/（ddraw.ini、mods/*.ini、handheld_guide.txt）
4. 启动方式（重要：内存模式）：
   - 推荐 A：Title Takeover —— 按住 R 键启动任意已安装游戏进入 hbmenu，再运行 fallout2-ce.nro（占满应用内存）。
   - 推荐 B：NSP 前端 —— 在 HOME 菜单图标直接启动（应用全内存；需先在电脑上按下节方法打包 NSP 并安装）。
   - 相册直接进 hbmenu（applet 模式）可用内存较小，HF 大地图/语音包场景可能更容易内存不足。

可选：在电脑上把 forwarder-exefs/ 打包为可安装的 NSP（不使用也不上传他人密钥）
----------------------------------------------------------------------
NSP 安装包需要主机密钥（prod.keys）加密，密钥绝不上传到 GitHub，也不应下载网上他人导出的密钥：
1. 在你自己的 Switch 上用 Lockpick_RCM 导出 prod.keys。
2. 在你的电脑上准备开源工具 hacBrewPack（rlaphoenix/hacBrewPack）并放进 PATH（或设 HACBREWPACK=/path/to/hacBrewPack）。
3. 在本 artifact 解压目录执行（不需要 devkitPro 编译环境）：
       sh pack_prebuilt_forwarder_nsp.sh /path/to/prod.keys
   成功后会在 nsp-out/ 下生成 01f2a11ce7f2a100.nsp（Title ID 0x01F2A11CE7F2A100）及 .sha256。
4. 用你喜欢的安装器（如 Awoo Installer / Tinwoo）安装该 NSP 到 HOME 菜单。
   NSP 前端启动后默认运行 sdmc:/switch/fallout2-ce.nro；若找不到该文件，屏幕会显示英文提示并在 10 秒后返回 HOME；
   游戏正常退出后前端也会直接退出回 HOME（不会回落到 hbmenu）。

操作
----
- 与安卓掌机版一致：摇杆/十字键移动光标或角色，A/B/X/Y、L/R、轮盘按键等沿用本工程的
  「掌机与 Mod 控制中心」键位方案；支持 Xbox / Switch（ABXY↔BAYX）布局切换。
- 触摸屏可直接使用触控 HUD、双轮盘等触控交互。
- 文本输入：SDL2 内置屏幕键盘为**英文 ASCII 布局**，可输入英文角色名/存档名；
  **本版暂不支持屏幕键盘直接输入中文姓名**（后续计划接入 libnx swkbd 系统中文输入法）。

显示与 UI
---------
- 掌机模式屏幕 1280×720、底座模式 1920×1080。与安卓掌机版相同，引擎按设备屏幕比例自动取
  480 行逻辑高度计算游戏内部分辨率并全屏铺满（例如掌机模式 16:9 下约为 853×480 逻辑像素，
  由 SDL 逻辑分辨率缩放到物理屏幕），无需也不建议手工改配置文件强行指定分辨率。
- 若 UI 字号偏小/偏大，可在「掌机与 Mod 控制中心」调整 UI 缩放预设。

存档、配置与日志（排障时把这些文件从 SD 卡拷回）
----------------------------------------------
- 存档、fallout2.cfg、handheld_meta.ini 等都写在 sdmc:/switch/fallout2-handheld/ 内，
  与电脑版存档格式兼容，可互拷。
- 退出游戏请使用游戏内「退出」菜单；直接强制关机可能损坏 SD 卡上的存档。
- 日志文件位置：
    会话日志（本会启用）：sdmc:/switch/fallout2-handheld/logs/session_latest.log（及轮转的 session_prev.log）
    C++ terminate 异常： sdmc:/switch/fallout2-handheld/logs/crash_latest.log（仅 std::terminate 类异常）
    操作/动作日志：       sdmc:/switch/fallout2-handheld/actions.log（上一轮为 actions.log.old）
- 重要说明：Switch 静态 NRO 环境无 dlfcn、libnx 无 SA_SIGINFO/sigaltstack，因此**不安装信号级
  崩溃处理器**。若是段错误等硬崩溃导致瞬间黑屏退回桌面，crash_latest.log 可能不存在——此时请把
  logs/session_latest.log（查看最后停在哪一步）和 actions.log 一起发回分析。

已知限制（Switch 版）
--------------------
- 不含安卓版特有的：APK 在线更新（OTA）、Java 导入向导、Java 存档管理器与原生系统分享报错面板。
  游戏数据与 mods 请手动复制到 SD 卡。
- 震动暂不可用（SDL2 haptic dummy）；屏幕键盘仅 ASCII（不支持直接输中文姓名）。
- SD 卡读取速度影响大地图/世界地图载入耗时；真机首次测试清单见 docs/SWITCH_PORT.md。

许可
----
- 引擎源码遵循 Sustainable Use License 1.0（见 LICENSE.md），禁止商业售卖。
- NSP 前端跳板衍生自 nx-hbloader（ISC 许可证，见 switch/forwarder/LICENSE.md）。
- 《辐射 2》及相关 Mod 素材版权归各自权利人，本产物不包含也不分发这些素材。
