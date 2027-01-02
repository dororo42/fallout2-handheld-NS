Fallout 2 Handheld for Nintendo Switch（大气层 Atmosphere）—— 安装与游戏数据指南
================================================================================

本压缩包/本说明对应 GitHub Actions 自动构建的开源引擎（.nro）与项目侧配置/资产覆盖层。
所有编译打包都在 GitHub Actions 完成；本包不包含任何《辐射 2》游戏本体文件。

一、包里有什么（按大气层 SD 根目录结构组织）
------------------------------------------------
解压后目录即 SD 卡相对结构（直接解压到 SD 卡根目录即可）：
  switch/fallout2-ce.nro                          引擎 NRO（NSP 前端默认也从这里读取）
  switch/README-Fallout2-Handheld-Switch.txt      本说明（放在 /switch/ 下，不放 SD 根目录碍眼）
  switch/fallout2-handheld/                       游戏目录（引擎启动后 chdir 到此）
    ce.dat/                                       项目自有资产：MiSans 中文字体、掌机中文 UI 文本、任务引导数据
    ddraw.ini                                     sfall 配置覆盖层（引擎按 sfall 规则读取，不是 Windows cnc-ddraw）
    handheld_guide.txt                            离线中文攻略（掌机内「攻略」查看）
    mods/mods_order.txt                           Mod 加载顺序（引擎自动跳过 mods/ 中不存在的 .dat 文件）
    mods/*.ini                                    Mod 参数配置

注意：本覆盖包【不包含】 master.dat / critter.dat / data 游戏资源 / sound 游戏音频，也不包含 NSP 安装包。
NSP 安装包（.nsp）是给 DBI / Awoo Installer 安装用的，不能靠解压放进目录运行。

二、「放游戏数据」具体步骤（强烈推荐电脑读卡器操作）
----------------------------------------------------
为什么不建议在 Switch 上解压游戏 zip：游戏 zip 里有上千个小文件（data/、text/），在 Switch 上解压到
exFAT/FAT32 卡非常慢；电脑 USB3 读卡器解压拷贝一两分钟即可完成。

步骤 1：把 SD 卡插进电脑读卡器
  - 退出 Switch 的 SD 卡托管/关机再拔卡，不要直接热拔正在读写的 SD 卡。
  - 打开 SD 卡根目录（能看到 Nintendo/、atmosphere/、switch/ 等目录）。

步骤 2：把游戏本体内容放进 switch/fallout2-handheld/
  - 假设你的游戏压缩包解压后是 Fallout 2/（里面含 master.dat、critter.dat、data/、sound/、fallout2.cfg），
    请进入 Fallout 2/ 这层文件夹，把【里面全部内容】复制到 SD 卡的 switch/fallout2-handheld/ 下。
  - 检查标准（最重要）：
      正确：sdmc:/switch/fallout2-handheld/master.dat
      错误：sdmc:/switch/fallout2-handheld/Fallout 2/master.dat  （多套了一层文件夹，会找不到 master.dat！）
  - 游戏目录里的 Fallout2.exe、ddraw.dll、f2_res.dll 等 Windows 程序引擎不会加载，可留可删。
  - 若你的游戏 zip 已有 mods/ 文件夹，合并覆盖到游戏目录的 mods/ 即可（下一步覆盖包只补充 ini 与 mods_order.txt）。

步骤 3：把本覆盖包 zip 直接解压到 SD 卡根目录
  - 选择覆盖同名文件。它只会写入 switch/fallout2-ce.nro 和覆盖 switch/fallout2-handheld/ 下的
    ce.dat/、ddraw.ini、handheld_guide.txt、mods/mods_order.txt、mods/*.ini，
    不会覆盖你的 master.dat、critter.dat、data/、sound/、fallout2.cfg。
  - 核对四个关键文件是否就位：
      sdmc:/switch/fallout2-ce.nro
      sdmc:/switch/fallout2-handheld/master.dat
      sdmc:/switch/fallout2-handheld/ce.dat/fonts/cjk/MiSans-Medium.ttf
      sdmc:/switch/fallout2-handheld/mods/mods_order.txt

三、关于 HF 1.6.2D 修复包与不同游戏底包
--------------------------------------
  - 如果游戏目录是【真正的 HF 1.6.2D】（mods/ 下有 rpu.dat、rpu_chinese_simplified.dat 等模组）：
      建议再补入 HF 掌机修复包 zz_hf162d_handheld_fix.dat 到 mods/zz_hf162d_handheld_fix.dat。
      获取方式（纯 Python 数据脚本生成，无需编译器）：
        python3 tools/audit_hf162d.py --game-dir "<你的 HF 1.6.2D 游戏目录>" --build-fix-only
      生成的 releases/zz_hf162d_handheld_fix.dat 拷进游戏目录的 mods/ 即可。
  - 如果游戏目录是【中文简体原版《辐射 2》】（fallout2.cfg 的 language=CHS，data/Text/CHS 存在，无 rpu.dat）：
      可直接运行（掌机中文 UI + 中文本体文本）。mods_order.txt 里不存在的 HF .dat 会被自动跳过；
      【请勿】把 HF 专用修复包 zz_hf162d_handheld_fix.dat 混进原版目录（它改的是 RPU/HF 脚本，不适用原版）。

四、可选：安装 NSP 前端到 HOME 菜单（或直接用 Sphaira 创建转发器）
------------------------------------------------------------------
方式 A（推荐、真机已验证的 NSP 前端图标）：在 https://nsp-forwarder.n8.io/?advanced 把目标路径设为 sdmc:/switch/fallout2-ce.nro 生成标准 NSP，
  用 DBI 安装到 HOME 菜单（仓库自改的 nx-hbloader 派生 NSP 跳板实机有 pre-main 黑屏，暂不推荐安装）。更新引擎只需替换 SD 上的 sdmc:/switch/fallout2-ce.nro。
方式 B（Sphaira 本机转发器，零密钥）：在 Sphaira 文件浏览器打开 sdmc:/switch/fallout2-ce.nro 运行，
  或使用 Sphaira 的「创建转发器」功能为 HOME 菜单建图标（Sphaira 1.1.5 建议 Core Mode 保持 3 (Default)）。

五、启动方式（务必使用全内存模式）
----------------------------------
  1. 推荐：NSP 前端图标启动，或「Title Takeover」——HOME 菜单按住 R 键启动任一已安装游戏进入 hbmenu，再运行 fallout2-ce.nro。
  2. 不推荐作为首选：从相册直接进 hbmenu（applet 模式内存较小，大地图和语音资源多时更易内存不足）。
  3. 游戏内从「退出」菜单正常退出；不要直接长按电源强制断电。

六、操作、中文与已知限制
------------------------
  - 触控 HUD、双轮盘沿用掌机版。手柄在 Switch 版默认已开启「互换 A/B 与 X/Y（Switch Layout）」（abxy_swap=1）与 Switch 提示图标：物理 A=确认/攻击、物理 B=返回/取消；若旧 fallout2.cfg 已存 abxy_swap=0，请在「掌机与 Mod 控制中心 → 操控手柄」把该开关打开一次。
  - 参考上游 Switch 方案，主菜单顶层按返回不会直接退出游戏；退出请用主菜单「更多」里的显式退出按钮（退出时卡卸载导致的黑屏已修复）。
  - 中文 UI（ce.dat 的 MiSans 字体与 ce.msg）与游戏 CHS 文本同源；首次进入主菜单请确认中文显示正常。
  - 屏幕键盘为 SDL2 英文 ASCII 布局：可输入英文角色名/存档名，暂不支持屏幕键盘直接输入中文姓名。
  - 震动暂不可用（Switch 的 SDL 驱动不支持，游戏内震动开关无效果）；无安卓 OTA 更新与内置压缩包导入界面，游戏数据按上文手动放置。
  - 插拔底座（掌机↔电视）时的分辨率切换未做运行时重建：请在启动游戏前接好或拔掉底座；若运行中切换后画面比例异常，退出游戏重新进入即可。
  - 界面密度按 6.2 英寸 720p 面板标定（1 dp ≈ 1.48 像素），HUD 按钮与菜单字号与手机掌机版设计尺寸一致；觉得偏大/偏小可在 fallout2.cfg 的 [touch] hud_scale（百分比）微调。

七、存档与排障日志（反馈问题时发回这些文件）
--------------------------------------------
  - 存档与配置：sdmc:/switch/fallout2-handheld/ 内的 SAVEGAME、fallout2.cfg 等。
  - 会话日志（已开启）：sdmc:/switch/fallout2-handheld/logs/session_latest.log（轮转旧文件 session_prev.log）
  - 操作日志：         sdmc:/switch/fallout2-handheld/actions.log（旧文件 actions.log.old）——默认关闭；需要时在 fallout2.cfg 的 [debug] 段写 action_log=1 后重启（会随操作写卡，排障结束请改回 0）
  - std::terminate：   sdmc:/switch/fallout2-handheld/logs/crash_latest.log
  - 提示：Switch 无信号级崩溃捕获（SA_SIGINFO 不可用），硬崩时 crash_latest.log 可能不存在，
    请把 logs/session_latest.log 发回定位（已开启 action_log 时连同 actions.log）。

许可与版权
----------
  - 引擎源码遵循 Sustainable Use License 1.0（禁止商业售卖）；ce.dat 内 MiSans 字体遵循 SIL OFL（随附 OFL 许可文本）。
  - NSP 前端跳板衍生自 nx-hbloader（ISC 许可证）。
  - 《辐射 2》本体与 HF Mod 版权归各自权利人；本覆盖包不包含、也不分发受版权保护的游戏本体与 HF Mod 数据。
