Fallout 2 Handheld for Nintendo Switch（初代）—— 安装说明
==========================================================

前提
----
1. 一台已安装 Atmosphère 自制系统（CFW）的 Nintendo Switch（初代，含 Lite/OLED）。
   本包只含开源引擎程序（.nro/.nso），不含任何《辐射 2》游戏素材。
2. 你合法拥有的《辐射 2》+ HF 1.6.2D 整合包（电脑版文件夹，含 master.dat、critter.dat、mods/ 等）。

安装步骤
--------
1. 把本包的 fallout2-ce.nro（或 fallout2-ce.nso）复制到 SD 卡的  sdmc:/switch/  目录。
2. 在 SD 卡上建立游戏目录  sdmc:/switch/fallout2-handheld/ ，把 HF 1.6.2D 游戏文件夹里的
   **全部内容**（master.dat、critter.dat、patch000.dat、DATA\、mods\、ddraw.ini、f2_res.ini 等）
   复制进该目录。整合包通常数 GB，请耐心等待；建议使用高速 SD 卡。
3. 按本仓库 releases/ 目录的说明，叠加掌机修复层：
     releases/zz_hf162d_handheld_fix.dat  →  sdmc:/switch/fallout2-handheld/mods/zz_hf162d_handheld_fix.dat
     releases/mods_order_handheld.txt     →  sdmc:/switch/fallout2-handheld/mods/mods_order.txt
     releases/handheld_overlay/           →  覆盖到  sdmc:/switch/fallout2-handheld/  （ddraw.ini、mods/*.ini、handheld_guide.txt）
4. 把 SD 卡插回主机，进入 hbmenu（相册），运行 "Fallout 2 Handheld"。

操作
----
- 与安卓掌机版一致：左手柄/十字键移动光标或角色，A/B/X/Y、L/R、轮盘按键等均沿用本工程的
  「掌机与 Mod 控制中心」里的键位方案；支持 Xbox / Switch（ABXY↔BAYX）布局切换。
- 触摸屏可直接使用触控 HUD、双轮盘等触控交互。
- 需要输入文字（角色姓名、存档名）时，SDL2 会弹出屏幕键盘（用触摸屏操作）。

显示
----
- 掌机模式 1280×720，底座模式 1920×1080。首次启动若 UI 偏小/偏大，请在
  「掌机与 Mod 控制中心」里调整 UI 缩放预设（85% / 100% / 115%）。
- 游戏内分辨率（f2_res.ini 的 SCR_WIDTH/SCR_HEIGHT）建议保持 1280×720 或 1920×1080 与屏幕一致。

存档与配置
----------
- 存档、fallout2.cfg、handheld_meta.ini 等都写在  sdmc:/switch/fallout2-handheld/  游戏目录内，
  与电脑版存档格式兼容，可互拷。
- 退出游戏请使用游戏内「退出」菜单；直接强制关机可能损坏 SD 卡上的存档。

已知限制（Switch 版）
--------------------
- 不含安卓版特有的：APK 在线更新（OTA）、系统分享面板报错、Java 导入向导（zip/7z/rar 直接导入）、
  Java 存档管理器。游戏数据请按上述步骤手动复制到 SD 卡。
- SD 卡读取速度有限，首次载入和切换大地图时可能比安卓 UFS 掌机慢。
- 崩溃日志写在游戏目录的 logs/ 下（session_latest.log / crash_latest.log）。

许可
----
- 引擎源码遵循 Sustainable Use License 1.0（见 LICENSE.md），禁止商业售卖。
- 《辐射 2》及相关 Mod 素材版权归各自权利人，本包不包含也不分发这些素材。
