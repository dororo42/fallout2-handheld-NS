# Fallout 2 Handheld 全量代码审查与修复评估报告（v1.4.0）

- **审查基线**：分支 `main`，提交 `4c12f05`（`release: bump version to v1.4.0 with changelog and screenshots`）。
- **审查范围**：C++ 引擎定制模块（战斗/对象生命周期、脚本执行、背包与交易、存档与 `SaveCatalog`、`.msg` DBCS、任务追踪与渐进引导、手柄/触控/HUD/MUI、CJK 字体与字符集、崩溃黑盒日志、局域网传档与压缩包导入、JNI）、Android Java 启动器（OTA 更新、导入、存档事务、反馈中心、崩溃捕获）、Python 工具链、局域网标注 Studio、Cloudflare 反馈中转 Worker、GitHub Actions 工作流与测试注册。
- **方法**：
  - 依据 `code-review-skill` 分阶段审查规范（🔴 阻断 / 🟡 重要 / 🟢 可选 / 💡 建议）与 C/C++/Java/Python/安全参考清单执行 7 个领域并行深审；
  - 遵循 `eagle-eye-senior-dev` 与 `ub-mode` 纪律：**所有拟修问题均由主线程再次打开源码核对调用链与根因，不以子代理结论直接落地**；对存疑点用 Python 做数据交叉校验、字节级编码对照、状态机/指针推进模拟，并据此推翻或校准了多项初筛结论（见「已排除/校准的结论」）。
  - 遵循项目长期纪律：**本机不执行任何 C++/Java/APK 编译构建**（不跑 `cmake --build`、`make`、`javac`、Gradle 构建），本地仅运行 Python/Node 脚本测试与静态语法/数据检查；所有 C++/Java 编译与单元测试、Android NDK 全引擎编译均在 GitHub Actions CI 执行。
- **版本与发布边界**：本报告及对应修复**不递增 `VERSION`、不打 tag、不发布 Release**（严格遵守「用户明确要求发布时才递增版本并发布」的纪律）。合并目标仅为仓库 `main` 分支，验证走 CI。

---

## 一、总体结论

代码库整体质量在同类移植项目中属于较高水平，尤其是以下既有机制经核查**确实可靠**（非虚设）：

- **OTA 真实性与防降级信任链完整**：`.part` 临时文件下载、SHA-256 不符即删并污染镜像集合、安装前复核包名/非 debuggable/`versionCode` 大于已装版本/`sameSigners`/固定签名证书指纹；手动重定向逐跳强制 HTTPS、禁内网字面量与降级；206 响应严格核对 `Content-Range`（`UpdateDownloader.java`、`UpdateRelease.java`、`UpdateManager.java`）。两个 `ContentProvider` 均 `exported="false"` 且仅允许单段白名单文件名与 `"r"` 模式。
- **Zip64 与导入 Zip Slip 主路径扎实**：2–4 GiB Zip64 EOCD/Locator 解析有下溢与偏移保护；Java 落盘统一经 `GameImport.targetFile` 做 canonical path 前缀校验；LAN ZIP 槽内文件名白名单与 `lstat` 拒符号链接有效；`FileTree` native 复制/删除不跟随符号链接。
- **战斗纯移动撤销、轮盘角度计算与切后台输入清理细致**：撤销前校验 HP/物品/弹药/参战人数/AP/落点阻挡；`angleToSector` 处理 `count<=0`/`count==1`；切后台同时重置手势与手柄状态。
- **崩溃信号主路径格式化为自写定长 `SignalBuf`**，避开 `malloc`/`snprintf`/`std::string`；UTF-8 脱敏与截断逐字节有界；GBK/Big5 映射表 24,066 槽位与 Python 标准编码表 0 误差。
- **157 项任务引导数据高度一致**：三语 hints 与 guidance ID 集合完全对齐（157/157，差集为空），`tools/quest_db_src/` 分片按编译规则重组后与内置 `quest_guidance.ini`（180,100 字节）及三语 hints 产物**逐字节一致**；`map_portals.dat` 拓扑连通；引用 `ce.msg` ID 与 `%d/%s` 占位符三语匹配。
- **测试注册覆盖完整**：`engine/tests/` 下 29 个 `*_test.cc` 100% 被 CMake 编译并注册进 `ctest`（29 项）与 `ce_unit_tests` 依赖（29 项）；3 个 `*TestMain.java` 均在 `ci.yml` 手动 `javac` 运行，12 个 JUnit 类由 `testDebugUnitTest` 运行。

同时，本次审查确认了一批**真实存在的高危缺陷**，包括：
1. **脚本/伤害/战斗结束回调后的对象与脚本指针 UAF**（`scriptExecProc`、`_damage_object`、`_combat_anim_finished`、`_report_explosion`）；
2. **`windowWordWrap` 遇到换行符、无空格长词或无空格中文长句时确定性死循环空串分配直至 OOM**（Python 逐语句模拟已复现）；
3. **`GameSaves.finish` 替换全部存档的提交日志重放非幂等，进程中断后下次启动重放会同时删掉新旧两份存档**（已核实 `plan.removed` 与 `plan.slots` 在 `replaceAll=true` 时高度重叠）；
4. **局域网传档 PIN 锁定全局优先于正确 PIN，可被无认证请求或跨站 `no-cors` GET 永久拒绝服务**；
5. **纯逻辑/数据一致性缺陷**：`schinese`/`tchinese` 别名在 `message.cc` 已用于回退但 `game_language.cc` 不识别导致 Big5/GBK 误判损坏；任务失败态被当作「完成」弹提示播音效、或被强制留在「进行中」；同 GVAR toast 合并吞掉完成事件与音效；存档事务 `recover` 失败后仍把半写 `SLOTxx` 当最新有效档；`ScopedObjectDestroyWatch` 32 槽耗尽静默失效且非 LIFO 析构泄漏槽位等。

### 统计概览

| 领域 | 🔴 确认（本轮修） | 🟡 确认（本轮修） | 转后续专项（架构/时序大改） | 🟢/💡（本轮顺带修或记录） | 排除误报/校准 |
|---|---:|---:|---:|---:|---:|
| Java OTA / 导入 / 存档 / 反馈 | 1（存档日志重放丢档） | 11 | 3（LAN ZIP 线程化、导入大小模型重构等） | 3 | 4（LAN/导入 Zip Slip 等） |
| Python 工具 / 标注 Studio / Worker / CI | 0 | 8 | 1（Worker 原生 Rate Limiting binding） | 6 | 5（绑定回环、adb 参数注入、DOM XSS 等） |
| 战斗 / 物品 / 脚本生命周期 | 4（另含 1 项 UAF 机制基础设施） | 5 | 3（爆炸 Attack 全周期注册表、预设原子回滚合并、异步用药扣 AP） | 3 | 3（含 `ApplyLoadout` 标志污染被 `item.cc:495` 推翻） |
| 存档 / `.msg` / 侧车元数据 | 0（1 项路径溢出部分加固） | 6 | 2（`COMPAT_MAX_PATH` 260 全局扩容、meta 截断校验协议） | 2 | 4（`.msg` 4096 切字、对话死循环、Pip-Boy 排序等） |
| 任务追踪与引导 | 0 | 6（本轮修其中 4 项核心状态/提示缺陷） | 3（RPU 新行补插五元组表、Pip-Boy 行控件键重构等） | 3 | 3（计时器回绕、屋顶遮挡与 hex 距离、barter 会话 guard） |
| 输入 / HUD / 轮盘 / MUI | 1（输入重置吞手柄抬起/断连事件） | 6（本轮修核心输入、目标指针顺序、滚动前缀、VATS clamp、HUD 穿透/重叠） | 3（布局大重构与全尺寸重排纯函数化） | 2 | 4（VATS 8 部位映射、轮盘数学、ABXY 对合映射等） |
| CJK / 字体 / 崩溃黑盒 / 测试有效性 | 0 | 7（本轮修退出原因空串、SA_RESETHAND、pending 保留、色表映射、字宽契约、UTF-8 嗅探等） | 2（信号内 FP 遍历替代 `_Unwind_Backtrace`、每线程 altstack） | 4（`assert` 消除与 `-UNDEBUG`、LRU tick） | 5（信号主路径无 malloc、DBCS 表零误差等） |

---

## 二、已排除或校准的结论（避免误修引入回归）

以下初筛候选经主线程核查后**不成立**或**严重度需下调**，特此记录反证，后续审查不再重复误报：

1. **`ApplyLoadout` 脱下装备不清 `OBJECT_WORN` / `OBJECT_IN_*_HAND` 导致多件装备标志污染 —— 误报**。
   - 反证：`critterStripEquipped`（`inventory.cc:3743`）通过 `itemRemoveWithReason` 把穿戴物移入 `gInventory*`；底层 `itemRemoveInternal` 在 `engine/src/item.cc:495` 明确执行了 `itemToRemove->flags &= ~OBJECT_EQUIPPED;`。因此窗口打开期间 `gInventory*` 中物品本就不带装备标志，`unequipSlotToBackpack` 调用 `inventoryPlaceItem(..., Backpack)` 放回 `data.inventory` 时不会留下装备标志，退出时由 `_exit_inventory`（`inventory.cc:2430-2444`）统一恢复当前槽位标志。
2. **`objectGetCarriedQuantityByProtoId` 因 `data` union 重叠把武器弹药数当 `length` 导致立即崩溃 —— 严重度校准为 🟡 防御与 CPU 优化**。
   - 反证：`ObjectData`（`obj_types.h`）是 **struct** 而非 union，第一个成员固定为 `Inventory inventory`，非容器物品 `length == 0`，不存在 union 重叠越界。
   - 仍然成立的问题：函数入口未判 `object == nullptr` / `inventory->items == nullptr`、对非容器也无条件递归调用、无嵌套深度上限（容器环风险）且与普通物品比较白耗调用开销。本轮做轻量加固（空值保护 + 仅容器递归 + 深度上限 16），不夸大为 🔴。
3. **背包内切换装备 0 AP 问题 —— 属设计边界而非崩溃**。
   - 背包窗口内 `ApplyLoadout` 不查 AP，HUD 路径扣一次 `inventoryGetInvenApCost()`，两者口径不一属实；但原版背包 UI 本身就支持窗口内自由换装后结算/退出扣 AP，且合并两套实现涉及行为契约变更，本轮不强行合并，列入「后续专项」记录；只修两套路径共同受益的确切缺陷。
4. **RPU 自愈会误改 GVAR/刷奖励 —— 排除**。
   - `questTrackerRepairVanillaShiftIfRpuMsg` 只改内存中 `QuestShiftEntry.description` 文案索引，有 RPU 探针门控与幂等判断，不写 GVAR、不写 `SAVE.DAT`。
   - 其真实局限是「只平移 vanilla 已有行文案、不补插 RPU 新增行」（GVAR 728 / 158 等），属于数据表覆盖缺口，列入后续专项（补插需要核实完整五元组阈值，避免臆造阈值误判进度）。
5. **Release `workflow_dispatch` 重跑旧 tag 会覆盖同名 Release 资产 —— 有意设计，不改默认行为**。
   - `engine/AGENTS.md:152-154` 明确规定「若目标 tag 创建后发布自动化变更，用当前 `main` workflow 带该 tag dispatch」，即有意使用新 workflow 重建并发布该 tag。保留现有覆盖能力，仅补齐版本号整数溢出边界与 C++/Python 测试门禁；在报告中提示团队知悉重跑同 tag 会改变 APK 字节哈希。
6. **其它已核查排除项**：VATS 8 部位映射与 `kCalledShotTargetCount=8` 卡片数组（有 `clamp(0,7)` 与固定长度）；`pch` 方向转换、ABXY 对合互换、`angleToSector` 除零；局域网传档与导入 Zip Slip、`%2e%2e` 穿越、符号链接跟随；`device_annotator` 绑定 `0.0.0.0`、`shell=True` 命令注入、DOM XSS（均绑定 `127.0.0.1`、list argv、前端 `textContent`）；`.msg` 4096 读取缓冲越界与 `exit(1)` 去除后死循环；Pip-Boy `qsort` 地区排序；任务引导 3 秒脉冲 `uint32_t` 回绕、屋顶遮挡四重保护、hex 距离奇偶列公式（8000 对随机格点 BFS 对照 0 误差）。

---

## 三、本轮落实修复的详细清单与验证方案

严重级别沿用 🔴 / 🟡 / 🟢。行号对应审查基线 `4c12f05`。

### A. Python 工具链、标注 Studio、Worker 与 CI（本地红/绿测试 + CI 双跑）

#### PY-01 🟡 标注 Studio 无 Host/Origin/Content-Type 校验，存在 CSRF 与 DNS Rebinding 风险
- 位置：`tools/device_annotator.py:521`（`do_GET`）、`:571`（`do_POST`）、`:594`（`/api/adb/connect` 等破坏性接口）。
- 根因：虽然绑定 `127.0.0.1`，但任意网页可通过 `no-cors` `text/plain` POST 触发连接攻击者指定 ADB 地址、远程截屏、清空截图会话；DNS Rebinding 下还能读取截图与设备信息。
- 修复：
  - `do_GET`/`do_POST` 入口校验 `Host` 头端口与 server 端口一致且主机名为 `127.0.0.1` 或 `localhost`（拒绝外部域名 Host 防 DNS Rebinding）；
  - POST 拒绝带非回环 `Origin` 的请求，并要求 `Content-Type` 为 `application/json`（前端 `api()` 已固定发送该类型，见 `device_annotator_ui.html:1064-1067`，不受影响）。
- 验证：Python `unittest` 在 `127.0.0.1` 临时端口启动 `ThreadingHTTPServer`，用 `http.client` 发送恶意 Host/Origin/`text/plain` 断言 403，正常请求 200。

#### PY-02 🟡 `/api/export/shot` 与旧 `/api/export` 信任客户端 `filename`，可目录穿越/绝对路径复制任意本地文件
- 位置：`tools/device_annotator.py:747-748`、`:834-841`。
- 修复：优先按 `item["id"]` 从服务端 `load_session()` 记录取 `filename`；对回退传入的 `filename` 强制要求 `Path(fname).name == fname`、不含 `..`/`/`/`\`，且 `resolve()` 仍位于 `SHOTS_DIR.resolve()` 内（拒绝逃逸符号链接），否则 400。旧 `/api/export` 同样校验。
- 验证：传入 `/etc/hostname`、`../secret`、`filename` 指向外部 symlink 均 400 且不生成导出副本。

#### PY-03 🟡 分块导出 `exportId` 秒级碰撞、index 校验缺失、`finish` 先删状态后生成 Markdown、异常直接断连
- 位置：`tools/device_annotator.py:718-730`、`:743`（`int(body.get("index") or 1)` 把 0 变 1）、`:770-773`（非原子写 state）、`:787-795`（先 unlink state 再 `build_export_markdown`）、`:754`（`b64decode` 无 `validate=True`）。
- 修复：
  - `exportId` 改为 `feedback_%Y%m%d_%H%M%S_<uuid4.hex[:8]>`，`mkdir(exist_ok=False)`，放在 `STATE_LOCK` 内；`exportId` 校验正则更新为 `^feedback_[0-9]{8}_[0-9]{6}_[0-9a-f]{8}$`（不含路径分隔符）；
  - `index` 强制 `type(raw_idx) is int and 1 <= raw_idx <= 100000`；按 `index` 键控保存 `items`（同 index 重试幂等覆盖，支持乱序/重发），写 state 用临时文件 + `os.replace`；
  - `finish` 先按 `index` 排序并在内存中完成 `build_export_markdown` 与 JSON 序列化，全部成功后再原子写正式文件、最后删除 state；失败保留 state 供重试；
  - `b64decode(..., validate=True)`；`do_POST` 分发外层统一捕获 `ValueError`/`binascii.Error` 返回 400 JSON，捕获其它 `Exception` 返回 500 JSON，不再裸断 TCP。
- 验证：同秒两次 `begin` ID 不同；`index` 为 0/-1/`"abc"`/bool 返回 400；`finish` 非法坐标失败后 state 仍存在且可重试成功；乱序/重复提交后导出顺序正确。

#### PY-04 🟡 `worker.js` CORS `*` 放行浏览器跨站调用发邮件接口，限流 Map 无硬上限
- 位置：`tools/feedback_relay_worker/worker.js:18-24`、`:27-47`、`:331-333`。
- 根因：原生 Android `HttpURLConnection` 不需要 CORS 也不发送 `Origin`；放开 `Access-Control-Allow-Origin: *` 且允许 `X-F2-App` 头，使恶意网页可借访客浏览器（各自不同真实 IP，绕过单 IP 5 条/10 分钟限流）群发邮件轰炸维护者邮箱。
- 修复：移除 `Access-Control-Allow-Origin: *` 等 CORS 放行响应头；对携带 `Origin` 头的请求（浏览器跨源场景）一律返回 403（原生无 `Origin` 请求不受影响）；`OPTIONS` 预检返回 403；`ipBuckets` 先清过期，若仍超硬上限（5000）删除最老键，保证内存有界。
- 验证：Node 脚本测试（`worker_test.mjs`，通过 `data:text/javascript;base64,...` 动态 import 加载 ESM 源码，无需改 `package.json`）覆盖带 `Origin` 预检/POST 403、无 `Origin` 原生 POST 正常通过鉴权进入投递、限流 Map 不超限增长。

#### PY-05 🟡 `deliverViaGas` 把任意 HTTP 200（含 Google 登录 HTML 或空串）当发信成功，导致反馈静默丢失
- 位置：`tools/feedback_relay_worker/worker.js:240-249`；契约对照 `google_apps_script_fallback.gs`（`jsonOut({ ok: true })` 输出严格 JSON `{"ok":true}`）。
- 修复：`resp.ok` 后执行 `JSON.parse(text)`（异常则抛出投递失败），仅当 `data && data.ok === true` 才视为成功；若 `resp.url` 非空，校验最终主机为 `script.google.com` 或 `script.googleusercontent.com` 子域；手动跟随 GAS 302 的 `location` 同样限制在 Google 域名，防开放重定向外发报告内容。
- 验证：Node mock `globalThis.fetch`，覆盖 200 HTML、200 空串、`{"ok":false}`、`{"ok":true}`、跳转非 Google 域五种情况断言结果。

#### PY-06 🟡 `verify_release.py` 的 `assets/ce.dat`「Full parity」只比文件名和非空，陈旧/篡改文件照样 PASS
- 位置：`tools/verify_release.py:891-906`。
- 依据：`engine/os/android/app/build.gradle:350-353` 的 `bundleCeDat` 是 Gradle 纯 `Sync`（逐字节复制 `engine/files/ce.dat` 到 `assets/ce.dat`），无内容转换。
- 修复：抽出纯辅助函数 `verify_ce_dat_asset_parity(zf, expected_rel_names, src_ce_dat)`，逐文件比对字节（SHA-256 或 `hmac.compare_digest`）完全一致，失败列出前若干不一致文件路径；成功日志标明字节级一致。
- 验证：Python `unittest` 构造内存/临时 zip，覆盖全一致通过、某文件内容改动（大小非零）失败、缺失/0 字节失败。

#### PY-07 🟡 任务库生成器 `parse_ini_sections` 去重键后只校验字典，却把含重复键的原始行写入产物
- 位置：`tools/build_quest_guidance_db.py:281-298`、`:2558-2564`、`:3185-3186`。
- 修复：新增 `strict: bool = False` 参数（默认 False 不影响 `maps.txt` 等共享调用方 `:307/:323/:444`）；`strict=True` 时拒绝 `[name] junk` 尾随垃圾 header 与重复键（含大小写归一冲突）；在 `write_quest_guidance_ini` 内对原始分片文本先跑 `strict=True` 解析校验再写出，并在 `validate`/`--verify-bundled` 路径使用 `strict=True`。确保「校验的数据 == 写出的数据」。
- 验证：Python `unittest` 测重复 `gvar`、大小写变体重复 key、`[Quest.1] junk` 均抛 `ValueError`；当前仓库真实分片编译与 `--verify-bundled` 保持通过（回归无破坏）。

#### PY-08 🟢 `--out-quests` 自定义输出时仍覆写仓库 tracked `map_portals.dat`，多文件非原子覆盖
- 位置：`tools/build_quest_guidance_db.py:3012`、`:3248-3251`。
- 修复：新增 `--out-portals` 可选参数；未指定时若给了 `--out-quests` 则写到 `out_quests.parent / "map_portals.dat"`，不再碰 `BUNDLED_PORTALS_DAT`；日志打印真实写出的 portals 路径。5 个产物统一先写同目录临时文件再 `os.replace`（避免半新半旧）。
- 验证：Python 测试在临时目录执行写出辅助逻辑，断言源 `map_portals.dat` 内容不变。

#### PY-09 🟢 `audit_hf162d.py` `DatArchive` 缺少偏移/长度闭环校验，fix DAT 先覆盖正式文件再自检
- 位置：`tools/audit_hf162d.py:500-525`、`:549`、`:1903-1907`。
- 修复：`_load_index` 校验 `file_size == 实际文件大小`、`tree_size` 合法且不超过 `file_size - 8`、每条 `nlen` 有界（不越出目录树）、`off + stored_size <= file_size - tree_size - 8`；`read_file` 断言读回长度等于声明存储长度、解压用 `zlib.decompressobj` 限制输出不超过 `real_size + 1` 且最终长度等于 `real_size`。`write_dat2` 先写 `out_path` 同目录临时文件并关闭，调用方自检通过后 `os.replace`（或提供 `write_dat2_atomic` 包装：先写临时文件再自检再替换）。
- 验证：Python `unittest` 构造正常小 DAT 往返通过、篡改 `real_size`/`file_size`/截断抛异常、模拟自检失败时原目标文件字节不变。

#### CI-01 🟡 CI 不编译主引擎 native 代码（`ci.yml` 只编译纯逻辑单测且跳过 native 库），引擎大文件改坏也只有发布 tag 时才暴露
- 位置：`.github/workflows/ci.yml:17-103`。
- 修复：新增 `android-native-compile` job（`ubuntu-24.04`，JDK 17，sdkmanager 安装 `platforms;android-35` / `build-tools;35.0.0` / `ndk;27.3.13750724` / `cmake;3.22.1`），执行 `./gradlew --no-daemon assembleDebug -PabiFilters=arm64-v8a`（debug 自动签名，无需签名 secrets），完整编译并链接全部引擎 C++ `.so`。所有引擎 C++ 改动均靠该 job 验证可编译。

#### CI-02 🟡 工具 Python 测试与 Worker Node 测试未进 CI；部分 C++ 测试裸用 `assert` 存在 `NDEBUG` 假绿与副作用吞没风险；Release 门禁缺 C++/序列化测试
- 位置：`.github/workflows/ci.yml:104-141`、`:34-49`；`engine/CMakeLists.txt:1006-1151`；`engine/tests/message_dbcs_test.cc:83-85` 等 3 文件共 225 处 `assert`；`.github/workflows/android-release.yml:96-119`、`:43-49`。
- 修复：
  - `ci.yml` `tools-check` 增加 `tools/tests` Python `unittest` 与 `node tools/feedback_relay_worker/worker_test.mjs` 运行步骤，AST 检查改为 `rglob("*.py")`；
  - `engine/CMakeLists.txt` `ce_add_test` 及显式测试 target 增加 `-UNDEBUG` 编译选项；`message_dbcs_test.cc`、`diagnostic_sanitizer_test.cc`、`mui_retro_ui_test.cc` 中的 `assert(` 全部替换为不受 `NDEBUG` 影响的 `CHECK`（先定义 `CHECK` 宏；把 `assert(f(...))` 形式保留为 `CHECK(f(...))` 确保函数在 release 下也真实调用）；
  - `android-release.yml` 增加运行 `engine/tests/script_serialization_test.py`；版本范围检查增加 `MAJOR` 上限（如 `MAJOR > 20000` 拒绝，防止 `versionCode = 10000000 + MAJOR*100000 + ...` 超 Java 32 位 `int` 溢出，以及 bash `10#` 超长数字回绕）。

---

### B. Java 层缺陷（CI `testDebugUnitTest` + 3 个独立 `TestMain` 验证）

#### J-01 🔴 `GameSaves.finish` 提交日志重放非幂等：`replaceAll` 中断恢复时同时丢失旧备份与新导入存档
- 位置：`engine/os/android/app/src/main/java/com/alexbatalov/fallout2ce/GameSaves.java:944-956`（先生成全部 `O` 再生成全部 `M`）、`:988-1035`（`finish` 的 `O`/`M` 执行与 `old` 清理）；触发入口 `MainActivity.java:127-130`。
- 已验证重叠：`plan(..., replaceAll=true)` 中 `taken` 为空（`:802`），`plan.removed` 收集现有全部槽位名（`:808`），`plan.slots` 从全部槽位挑空位（`:816-850`），因此 `O SLOT01` 与 `M SLOT01` 几乎必然同现于一份日志。
- 重放灾难链：第一轮已完成 `O SLOT01`（旧档入 `old/SLOT01`）与 `M SLOT01`（新档入 `saves/SLOT01`），在 `journalFile.delete()` 前进程被杀或删除失败抛异常 -> 下次启动 `finish` 重放 `O SLOT01` 时，`saves/SLOT01` 存在（已是新档），于是删掉 `old/SLOT01` 的原备份，把新档移入 `old/SLOT01`；随后 `M SLOT01` 因 `staging/SLOT01` 已不存在而跳过；最后 `deleteRecursively(old)` 把刚移入 `old` 的新档永久删除。
- 最小修复：在 `finish` 解析 journal 时先收集所有 `M` 目标名集合 `moveInNames`；执行 `O <name>` 仅当 `folder.exists()` 且（`!moveInNames.contains(name)` 或 `new File(staging, name).isDirectory()`）时才移入 `old`。原理：若 `staging/<name>` 已不存在，说明该槽位 `M` 已完成，`saves/<name>` 是新导入档，绝不能再当旧档搬走；纯删除 `O`（无对应 `M`）保持按 `folder.exists()` 幂等（移走后 `saves` 不会再出现同名目录）。
- 验证：在 `GameSavesTest.java` 新增 3 个纯 JVM 测试：
  1. 模拟 `O+M` 均已执行但未删 journal 的现场 -> `finish` 后新档字节仍在、`old` 清理、journal 删除；
  2. 模拟仅 `O` 执行、`M` 未执行 -> `finish` 后新档就位、旧档被清理；
  3. 混合不重叠的纯删除 `O SLOT05` 与替换 `O SLOT01+M SLOT01` 在中途多次重放均收敛到同一正确结果。

#### J-02 🟡 `FolderSource.listChildren` 递归无深度/环路保护，`StackOverflowError` 逃出 catch 导致 `busy=true` 永久卡死导入页
- 位置：`GameImport.java:124-165`；`ImportActivity.java:328-333`（只 catch `IOException | RuntimeException`）、`:208-209`（`showError` 会复位 `busy=false`）。
- 修复：
  - 将 `FolderSource` 遍历改为显式栈的迭代 DFS，配合包可见纯 Java 辅助类 `FolderWalkGuard`（维护已访问 `documentId` 集合、最大深度 64、最大累计条目数 100,000），重复 `documentId`（环）/超深/超量直接抛 `IOException`（进入现有 catch -> `showError` 复位 `busy`）；
  - `ImportActivity` 的 `look` 等后台 worker 额外 `catch (OutOfMemoryError e)`：调用 `releaseSource(...)` 并 `postUi(() -> showError(...))` 复位状态并给出提示，不让导入进程直接 OOM 崩溃。
- 验证：纯 JUnit `FolderWalkGuardTest`（或加入现有测试类）覆盖正常深树、A↔B 环形 documentId、超 64 层深链、超条目上限；`GameFilesTest` 覆盖不完整字节流。

#### J-03 🟡 导入缺少「实际接收字节数 == 声明大小」闭环，`StagingSink` 源缩短时静默保留旧文件，`LibArchive::readPass` 不校验已知大小
- 位置：`GameFiles.java:274-331`（`StagingSink`）、`engine/src/import_archive.cc:1116-1149`（`LibArchive::readPass`）、`:27`（`kMaxArchiveEntries = 1000000`）。
- 修复：
  - `StagingSink` 增加 `received` 计数（`data()` 累加 `length`），`end()` 中若 `entry.size > 0 && received != entry.size` 则关闭流并抛 `IOException`（拒绝把半文件或错旧档提交）；`begin` 重置 `received`；
  - C++ `LibArchive::readPass` 在内层读取结束且 `ok` 时，若 `_hasSize[index] && entryWritten != _entries[index].size` 则 `fail(ImportArchiveError::kCorrupt, path + ": uncompressed size mismatch")`，与 `ZipArchive::readItem`（`import_archive.cc:610`）对齐；
  - `kMaxArchiveEntries` 降为 `100000`（正常游戏+Mod 文件数在数万量级，足以防 100 万条中央目录撑爆 Java 堆）。
- 验证：`GameFilesTest` 用自定义 `MemorySource` 声明 size=1000 但只喂 600 字节，断言 `install` 抛 `IOException` 且无 staged 残留；声明 1000 实发 1000 正常通过。C++ 部分由 `android-native-compile` 验证编译。

#### J-04 🟡 OTA `raceTextGet` 竞速不取消落后连接/线程，外层 `await` 预算短于单线程多跳重定向预算
- 位置：`UpdateManager.java:659-701`（`:696` `await(readTimeoutMs + 1500L)`，`:678` `readSmallText` 不检查 `winner`）、`:703-738`（最多 6 次请求，调用方超时参数 `:367` 为 connect 5000 / read 6000，单线程理论预算可达数十秒而 `await` 只等 7.5s）。
- 修复：
  - 维护本批 `activeConns` 并发集合（`ConcurrentHashMap.newKeySet()`）与全部 `Thread` 列表；胜者 `winner.compareAndSet(null, text)` 成功后（以及外层 `finally`）统一 `disconnect()` 其余未完成任务连接并 `interrupt()` 对应线程；
  - 将 `readSmallText` 替换为类内私有 `readRacedText(InputStream, maxBytes, winner)`，每次 `read` 前检查 `winner.get() != null` 立即中止退出；
  - 外层 `await` 预算与单次连接合理预算对齐（例如 `connectTimeoutMs + readTimeoutMs + 3000L`，兼顾多跳合理延迟与及时失败），并在返回前清理 `activeConns`。
- 验证：参考 `UpdateDownloaderTest` 用本地回环 `ServerSocket`（纯 JUnit 可运行，需确认 `UpdateManager` 类加载不触发 Android 静态依赖——若 `UpdateManager` 静态字段引用 Android 类导致纯 JUnit 不可加载，则将竞速清理/读取循环抽为纯 Java 包私有辅助类 `OtaRaceRunner` 供单测直接测一快一慢两源场景）。实现时先检查 `UpdateManager` 静态初始化器再决定挂载点。

#### J-05 🟡 OTA `install` 等待 UI 线程 5s 超时后走回退安装，原 UI 任务未取消，主线程恢复后会叠加启动第二个安装器
- 位置：`UpdateManager.java:966-1005`。
- 修复：引入共享启动门 `InstallLaunchGate`（包可见小类，内部 `synchronized boolean tryClaim()` 仅第一次返回 true）：UI `Runnable` 在通过 `activeScreen`/`token`/`foreground`/`run` 检查之后、`startActivity` 之前调用 `tryClaim()`（未抢到直接 return，`finally` countDown）；worker 在 `latch.await` 超时或 `!viewLaunched[0]` 后必须先 `gate.tryClaim()` 成功才调用 `installViaPackageInstaller`；`InterruptedException` 恢复中断标志并直接返回不再启动回退安装。
- 验证：纯 JUnit `InstallLaunchGateTest` 覆盖「UI 先 claim -> 超时方 claim 失败」、「超时方先 claim -> 迟到 UI claim 失败」、「并发 N 线程同时 claim 恰好 1 个成功」。

#### J-06 🟡 反馈端点列表无数量上限、`submitWithFailover` 无总墙钟预算，长占 `submitting` 锁；outbox 双线程并发 flush 可重复发送同一报告
- 位置：`FeedbackClient.java:321-355`、`:488-503`、`:634-673`；`FeedbackManager.java:56-68`（启动 8s 自动 flush 线程）与 `:106-161`（`submitAsync` 线程内 `:146` flush）、`:179-188`（`flushOutboxInternal`）；`ProblemDialog.java:86-108`（250ms 自续期轮询在对话框关闭后未移除）。
- 修复：
  - `FeedbackClient` 定义 `static final int MAX_ENDPOINTS = 4`，`parseEndpointsManifestJson` 满 4 个即停止解析，`submitWithFailover` 最多尝试 4 个有效端点并加单调时钟（`System.nanoTime()`）总预算（默认 40s，增加带预算参数的重载保持原签名兼容测试）；`flushOutbox` 单次最多处理 32 条，避免单次任务无限拉长；
  - `FeedbackManager` 增加 `private static final Object OUTBOX_LOCK = new Object()`，同时包住 `flushOutboxInternal` 与 `enqueueSafely`（含裁剪），消除进程内两条线程同时读同一快照重复 POST；
  - `ProblemDialog` 将 `poll` 用 `final Runnable[]` 或字段持有，在对话框 `setOnDismissListener`（或返回/关闭路径）`uiHandler.removeCallbacks(poll)`。
- 验证：`FeedbackClientTest`（已有纯 JUnit 测试文件）新增 manifest 1000 端点截断为 4、超过总预算提前终止不再访问后续端点的测试；`OUTBOX_LOCK` 并发行为由代码结构保证（互斥锁保护 enqueue 与 flush 全区间）。

#### J-07 🟡 JNI `pathOf` 与 `SaveComposition_nativeCompare` 直接用 `GetStringUTFChars`（Modified UTF-8/CESU-8）当 UTF-8 路径与文本
- 位置：`engine/src/file_tree_jni.cc:28-37`、`engine/src/import_archive_jni.cc:421-428`；仓库内已有三处正确的本地 `jstringToUtf8` 重复实现（`game_card.cc:171`、`platform/android/paths.cc:82`、`error_report.cc:466`）。
- 修复：抽取公共头 `engine/src/jni_utf8.h`：纯函数 `utf16ToUtf8(const uint16_t* units, size_t count)`（无 JNI 依赖，可在桌面单测直接测）+ `#ifdef __ANDROID__` 下的 `jstringToUtf8(JNIEnv*, jstring)`（`GetStringChars`/`GetStringLength`/`ReleaseStringChars`）。`file_tree_jni.cc` 与 `import_archive_jni.cc` 改用它，并清理上述三处重复本地实现统一引用（Dryer 去重）。
- 验证：新增纯 C++ 测试 `jni_utf8_test`（注册进 CMake 与 `ce_unit_tests`）覆盖 BMP 中文、`U+0000`、emoji `U+1F600`（UTF-16 surrogate pair -> 4 字节 UTF-8 `F0 9F 98 80`）、CJK Ext B `U+20000`、孤立高/低 surrogate 替换为 `U+FFFD`。

---

### C. C++ 引擎纯逻辑模块（PR CI 先跑红灯 TDD，再推修复跑绿灯）

#### C-01 🟡 `schinese` / `tchinese` 已用于 `.msg` 兄弟目录回退，但语言谓词不识别导致按单字节解析 DBCS 而回退英文
- 位置：`engine/src/message.cc:423`、`:450`、`:460`；`engine/src/game_language.cc:100-130`；`GameLanguage.java:14-19, 69-95`。
- 根因：`message.cc` 对候选目录调 `messageDbcsModeForLanguage(candidateLang)` -> `gameLanguageIsChinese` / `gameLanguageIsTraditionalChinese`，两者名单漏了 `schinese`/`tchinese`，返回 `None`；Big5 `散開`（`B4 B2 B6 7D`）第二字节 `0x7D` 是 `}`，被当字段结束符导致解析失败退回英文。
- 修复：`game_language.cc` 简体名单加 `"schinese"`、繁体名单加 `"tchinese"`；Java `GameLanguage.java` `SIMPLIFIED`/`TRADITIONAL` 数组与 `canonical` 的 switch 同步加 `"schinese"`/`"tchinese"` 保持跨语言一致。
- 验证（TDD 红灯 -> 绿灯）：`game_language_test.cc` 增加两别名及大小写/下划线形式断言；`message_dbcs_test.cc` 新增 `text/schinese/...`（GBK 含 `0x7D` trail）与 `text/tchinese/...`（Big5 `散開`）从 `chs`/`cht` 回退加载成功且逐字节相等的用例；`GameLanguageTestMain.java` 增加 `canonical("schinese")`/`canonical("tchinese")` 断言。

#### C-02 🟡 `SaveCatalog::refresh` 在事务恢复失败后仍把未提交半成品槽位 `read` 成最新有效存档
- 位置：`engine/src/save_catalog.cc:344-356`；`identity` 仅查前 131 字节签名（`:116`）；Continue 取 `newest()`（`loadsave.cc:3006-3015`）。
- 修复：`interrupted[slot]` 且 `recover(slot)` 返回 false 时，设置 `lastError_`/`recovered=false` 后执行 `entries[slot] = Entry(); continue;`（不读入半成品，也不更新 `lastOrder`）。
- 验证：`save_catalog_test.cc` 新增用例：构造合法头部 `SLOT01/SAVE.DAT` 加普通文件 `.ce-write-0`（使 `recover` 因非目录返回 false），`refresh()` 断言返回 false 且 `entry(0)` 不可用（按 `Entry` 无效判据核对 `save_catalog.h`）、`newest() == -1`（或对应空目录语义）。

#### C-03 🟡 `saveStorage::syncFile` 未容忍 `fsync` 的 `EINVAL`/`ENOTSUP`/`EROFS` 导致假失败回滚存档；`handheld_meta.ini` 原地覆写非原子
- 位置：`engine/src/save_storage.cc:22-33`（对比 `syncDirectory:338` 与 `syncTree:392` 的 errno 白名单）、`:313-322`；`quest_tracker.cc:1369`。
- 修复：
  - `save_storage.h` 暴露纯内联判定 `isSyncUnsupportedErrno(int err)`（`EINVAL`/`ENOTSUP`/`EROFS`），`syncFile` 与 `syncTree` 共用；`syncDirectory` 复用并保留其额外的 `EPERM`/`EBADF`；
  - 新增 `saveStorage::writeFileAtomic(path, value)`：写 `path + ".tmp"`（复用 `writeFile` 含 flush+fsync）-> POSIX `::rename` 原子替换（注意 `saveStorage::move` 注释声明目标存在会失败，故不直接复用 `move`）-> 对父目录 `syncDirectory`；失败清理临时文件。`questTrackerSaveSlotMeta` 改用 `writeFileAtomic`。
- 验证：`save_catalog_test.cc`（已链接 `save_storage.cc`）测 `isSyncUnsupportedErrno` 真值表与 `writeFileAtomic` 覆盖旧内容完整、无 `.tmp` 残留；`quest_tracker_test.cc` 覆盖 meta 写读往返兼容。

#### C-04 🟡 `handheld_meta.ini` BOM 拒绝首段、整数解析未查范围/`ERANGE`、`maxSeq=UINT32_MAX` 时 `nextSeq_` 回绕为 0
- 位置：`quest_tracker.cc:58-69`（`trimCopy` 不含 BOM）、`:169-197`（`parseIntStrict`/`parseUint32Strict`）、`:829-852`（`nextSeq_ = maxSeq + 1` 回绕点，以及 `syncBaseline` 尾部 `maxSeenSeq + 1`）、`:763`（要求 `next_seq > 0` 的不变量）。
- 修复：`trimCopy` 在修剪空白后剥除开头 UTF-8 BOM（`EF BB BF`）再修剪一次空白；两个严格整数解析函数先 `errno = 0` 并检查 `errno != ERANGE` 与目标类型上下界（`INT_MIN..INT_MAX` / `<= UINT32_MAX`）；`maxSeq`/`maxSeenSeq` 计算 `nextSeq_` 处做饱和保护（`maxSeq == UINT32_MAX` 时取 `UINT32_MAX`，保证恒 `>= 1` 且不回绕为 0）。
- 验证：`quest_tracker_test.cc` 新增：首行带 BOM 的完整 ini 反序列化成功；`next_seq=4294967296`、`player_level=4294967297` 被拒绝；某任务 `acceptedSeq=4294967295` 后解析/同步 `nextSeq_ >= 1` 不回绕。

#### C-05 🟡 任务失败态被当完成（35 项命中）或强制留 Active；`failed_cond` 被 `completed_cond` 为空短路跳过
- 位置：`quest_guidance.cc:1857-1891`（`questGuidanceEvalCompletionOverride`）、`quest_tracker.cc:225-234`（`evaluateDefCompleted`）与 `syncBaseline`/`pollTransitions` 可见性循环。
- 数据实证：任务 DB 中至少 35 项在 `failed_cond` 为真且 `completed_cond` 为假时返回 `+1`，触发「完成」toast、`ib1p1xx1` 音效、`everCompleted` 持久化；另 99 项 `completed_cond` 为空的任务从不检查 `failed_cond`（如 `VaultCityLynetteHolodisk` GVAR 89=2 失败仍留在 Active）；`failedCond` 真但 `gvarVal < completedVal` 返回 `-1` 强制 Active 并允许置顶。
- 最小修复（不破坏现有 `completionOverride` -1/0/+1 测试契约）：
  - 扩展 `completionOverride` 第 4 种取值 `+2`：表示**终结性失败（已关闭但未完成）**（更新 `quest_tracker.h:86-90` 注释）；`QuestTrackerState` 在 `syncBaseline` 与 `pollTransitions` 中遇到 `completionOverride == 2` 直接跳过该条目（不进 Active/Completed/All、不计入完成数、不可置顶、不发完成 toast、不置 `anyCompleted`）；
  - 新增纯决策函数到 `quest_guidance_logic.{h,cc}`（纳入 `quest_guidance_test` 编译范围）：`int questGuidanceDecideCompletionOverride(bool hasCompletedCond, bool completedMatched, bool hasFailedCond, bool failedMatched)`：
    - `completedMatched && hasCompletedCond` -> `1`；
    - `hasFailedCond && failedMatched` -> `2`；
    - `!hasCompletedCond` -> `0`；
    - 其余 -> `-1`。
  - `quest_guidance.cc` 的 `questGuidanceEvalCompletionOverride` 改为先构造 `ctx` 并短路求值 `completedMatched`，未命中时若 `failedCond` 非空再求值 `failedMatched`，调用上述纯函数决定返回值。
- 验证（TDD）：`quest_guidance_test.cc` 测 `questGuidanceDecideCompletionOverride` 全 16 组合矩阵；`quest_tracker_test.cc` 用 `completionOverride = 2` 验证 `getItems(Active/Completed/All)` 与 `getCounts` 均不含该项、`pollTransitions` 返回 `anyCompleted == false` 且无 `isCompleted` toast、`togglePin` 返回 `InvalidOrCompleted`。

#### C-06 🟡 同 GVAR 合并 toast 时「新激活」吞掉「已完成」导致完成音效与完成提示丢失
- 位置：`quest_tracker.cc:594-605`（`if (pending.hasActive) ... else if (pending.hasCompleted)`）。
- 触发实证：GVAR 631 从 1->2 时 `ModocInvestigateGhostFarm`（comp=2）完成与 `ModocDeliverSlagMessage`（disp=2）新激活同时发生，当前只发 active toast 和 `anyAccepted`，丢 `anyCompleted` 与完成音效 `ib1p1xx1`。
- 最小修复：每 GVAR 最多 1 条合并横幅的设计保持不变，但优先级改为完成优先：有 `pending.hasCompleted` 时发出 `completedToast` 并置 `result.anyCompleted = true`；仅当无完成候选但有 `hasActive` 时发 `activeToast` 并置 `result.anyAccepted = true`（若本轮其它 GVAR 仍有激活则 `anyAccepted` 照常置位）。
- 验证：`quest_tracker_test.cc` 构造共享 `gvar=631` 的两任务在 `1->2` 同步完成+激活，断言 `res.anyCompleted == true`、弹出至少一条 `isCompleted == true` toast，且 `Completed` 页签含已完成项。

#### C-07 🟢/🟡 任务置顶满 3 条时 `promotePrimaryPin` 静默挤掉玩家旧置顶；`promotePrimaryPin` 满 3 淘汰与 `togglePin` 拒绝语义冲突
- 位置：`quest_tracker.cc:962-995`。
- 评估结论：代码本身保留兼容返回值 `bool`，直接改为满 3 拒绝会影响 `quest_tracker.cc:1310` 处自动置顶主追踪的内部调用（新接任务自动设为 waypoint 可能是期望行为）。为避免改变自动 waypoint 行为，本轮**保留 `promotePrimaryPin` 语义**，仅在报告中明确记录 UI 层可后续对「手动 Set Active 按钮」与「自动 waypoint」区分反馈；不改此函数行为。标记为「已评估、保留现状」。

#### C-08 🟡 主角修改器 `cheatControllerHasSessionChanges` 漏检 `partyChildkillerGvar`、`goodMonsterGvar`、`karmaTierFlags`、`owedPerkLevels`，导致 Revert 按钮被禁用
- 位置：`cheat_controller.cc:1354-1366`（对比 `:1398-1411` Revert 实际恢复字段）与 UI 门控 `mui_cheats.cc:1255-1263`。
- 实证序列：队友杀孩童使 `GVAR_PARTY_CHILDKILLER=1` 而主角 `GVAR_CHILDKILLER_REPUTATION=0`，快照后点「清除 Childkiller」只改 `partyChildkillerGvar`，`hasChanges` 返回 false，按钮永久灰掉无法撤回。
- 修复：抽纯头 `src/cheat_session_policy.h` 定义 GVAR/旗标子结构 `CheatSessionFlags` 与纯函数 `cheatSessionFlagsEqual`（含 4 个遗漏字段与既有 GVAR 字段，数组逐项比较），`SessionSnapshot` 嵌入该子结构并在 `HasSessionChanges` 与 `Revert` 统一使用（Capture 处同样填充该子结构，杜绝「Capture/Revert/HasChanges 三处字段漂移」）；`owedPerkLevels` 也用向量相等比较（在 `HasSessionChanges` 直接比较 `gSessionSnapshot.owedPerkLevels != characterEditorGetOwedPerkLevels()`）。
- 验证：`cheat_controller_test.cc`（带 `CHEAT_CONTROLLER_LOGIC_ONLY`，可直接 include 纯头）逐个翻转 `CheatSessionFlags` 每个字段断言 `cheatSessionFlagsEqual` 返回 false。

#### C-09 🟢/🟡 `combat_tactics_logic` 纯函数与生产内联公式脱钩（测试假覆盖）及 `int` 乘法溢出 UB
- 位置：`combat_tactics_logic.cc:19-29`；生产 `combat_tactics.cc:1459-1476`（内联 `55%` 与 `stopPct`）与 `inventory.cc:1648-1656`（内联 Quick Pockets 公式）。
- 修复：
  - `combatTacticsShouldStopAutoLowHp(int hp, int maxHp, int stopPct = 35)` 增加默认参数 `stopPct`，内部用 `int64_t` 计算避免溢出；`combatTacticsAutoStep` 两处（55% 医疗线、`stopPct` 停止线）改调它；
  - `inventory.cc` 的 `inventoryGetInvenApCost()` 改为调用 `combatTacticsQuickMedApCost(quickPockets, inventoryApCost, quickPocketsApCostReduction)`（确认 `combat_tactics_logic.cc` 在主目标源列表中并 include 头文件），使测试覆盖的就是生产实际公式。
- 验证：`combat_tactics_logic_test.cc` 增加 20/30/35/50/55 各档边界断言及 `INT_MAX` 附近大 HP 值不触发 UBSan 的断言（CI 启用 `-fsanitize=address,undefined`）。

#### C-10 🟢/🟡 CJK 流内 UTF-8 嗅探单 3 字节序列 + ASCII trail 碰撞吞字，以及编码回写未映射码点静默丢失
- 位置：`cjk_charset.cc:85-113`（`isValidUtf8Run`）、`:136`、`:284-290`（`cjkEncodeString`）。
- Python 实证：GBK 字节 `E0 A0 81 40`（GBK 为 `"酄丂"`）前 3 字节恰为合法 UTF-8，第 4 字节 `0x40`（`@`）触发 `isValidUtf8Run` 遇 ASCII 停止并返回 valid，结果输出 `"ࠁ@"`。
- 修复：`isValidUtf8Run` 统计整个连续非 ASCII 段 `[start, stop)` 内的多字节 UTF-8 字符数 `multiByteCount`，缓存的 `valid` 改为 `validChain && multiByteCount >= 2`（缓存区间 `[start, stop)` 语义不变，前面已证明区间内任意合法 UTF-8 起点共享同一 `valid` 判定）；`cjkEncodeString` 对 `encoded == 0` 的码点追加 `'?'` 占位而非丢弃。
- 验证（TDD）：`cjk_charset_test.cc` 新增 `{0xE0, 0xA0, 0x81, 0x40}` 解码 GBK 得 `"酄丂"`（`U+9144 U+4E02`）、正常混合 GBK+连续 UTF-8 中文不回归、`cjkEncodeString` 未映射 emoji 输出 `"?"` 的断言。

#### C-11 🟡 `chsDrawImpl` 用 `alpha / 26` 查混合色表，实心笔画落入第 8–9 行提亮段导致彩字发白与亮度非单调
- 位置：`chs_font_manager.cc:686-691`；`color.cc:375-431`（row 0 恒等、rows 1..7 从 1/7 前景到 7/7 纯前景、rows 8+ 为 `_calculateColor` 提亮段）。
- 修复：抽纯内联函数到头文件 `src/chs_font_blend.h`：`inline int chsFontAlphaBlendRow(unsigned char alpha)` 对 `alpha` 映射到 `1..7`（`alpha == 0` 返回 0 供跳过，正常绘制分支 `alpha == 0` 已 `continue`，返回 `1 + (static_cast<int>(alpha) - 1) * 7 / 255`）；`chsDrawImpl` 改用 `palette[(chsFontAlphaBlendRow(alpha) << 8) + *dest]`。
- 验证：`cjk_charset_test.cc` include 该纯头，断言 `alpha=0 -> 0`，`alpha` 从 1 到 255 结果恒在 `[1, 7]` 且单调不减，`alpha=1 -> 1`、`alpha=255 -> 7`。

#### C-12 🟡 局域网传档 PIN 全局锁定优先于正确 PIN（无认证/跨站 DoS）与请求头慢连接占满槽位
- 位置：`lan_save_transfer.cc:1641-1655`、`:1813-1825`（锁定判断先于 PIN 比较）、`:1739-1782`（`lastActiveMs` 每收 1 字节即续期，无请求头绝对期限，`clients` 上限 6）。
- 修复：
  - 在 `lanTransferDetail`（纯逻辑区，已进 `lan_save_transfer_test`）新增 `enum class PinGateAction { Allow, RateLimited, RejectAndRecordFailure }` 与 `decidePinGate(bool pinMatches, bool currentlyLocked)`：PIN 匹配恒返回 `Allow`（调用方随后 `recordSuccess()`）；不匹配且锁定返回 `RateLimited`（不计失败不延长锁）；不匹配未锁定返回 `RejectAndRecordFailure`（计失败并拒绝）。两个 PIN 检查点统一调用它（PIN 比较需先算 `constantTimeEqual` 再调 `decidePinGate`）。
  - 慢连接头期限：在 `lanTransferDetail` 新增 wrap-safe 纯函数 `isClientHeaderTimedOut(std::uint32_t acceptedMs, std::uint32_t nowMs, std::uint32_t headerTimeoutMs = 10000u)`，在 `ClientConn` 记录接入时刻，对请求头尚未解析完成的连接额外检查该绝对头期限（不依赖滑动 `lastActiveMs`），到期即关闭连接。注意回绕安全与 `acceptedMs` 初始化一致性。
- 验证：`lan_save_transfer_test.cc` 测 `decidePinGate` 三态与锁定期正确 PIN 可解锁；`isClientHeaderTimedOut` 普通/边界/`uint32_t` 回绕差值测试。

---

### D. C++ 引擎全局逻辑与生命周期（由 `ci.yml` 新增 `android-native-compile` job 验证编译，可纯测部分补 `ce_unit_tests`）

#### D-01 🔴 `scriptExecProc` 执行 `start` 过程后未重取 `script` 指针，`HOOK_STDPROCEDURE` 后亦未重取
- 位置：`scripts.cc:1680-1695`、`:1718-1721`（对照 `:1703`、`:1727` 已用 `scriptGetScript(sid, ...)` 重取的写法）。
- 修复：
  - `programInterpret` 之后在读取 `program->flags` 前先 `if (scriptGetScript(sid, &script) == -1 || script->program != program) { return 0; }`（确保后续 `script->procs`、`script->action`、`script->owner` 全部来自重新校验的槽位）；
  - `if (scriptHooks_StdProcedure(...))` 分支内不直接写旧 `script` 指针，改为 `Script* hookScript = nullptr; if (scriptGetScript(sid, &hookScript) != -1 && hookScript->program == program) { hookScript->action = 0; hookScript->source = nullptr; } return -1;`。
- 验证：`scripts.cc` 由 `android-native-compile` 编译验证；逻辑与文件内既有 `:1727` 成熟模式完全一致。

#### D-02 🔴 `_damage_object` 在 `critterAdjustHitPoints`（触发 `OnDeath` 脚本钩子）后未立即检查 `targetWatch` 即写 `damageLastTurn`
- 位置：`combat.cc:5404-5423`。
- 修复：`critterAdjustHitPoints(target, -damage)` 后立即 `if (targetWatch.destroyed()) { return; }`；同时为 `damageSource` 增加 `ScopedObjectDestroyWatch` 或在 `objectIsPartyMember(damageSource)` 前判空（先读函数头确认 `damageSource` 是否可能为 null/悬空）。
- 验证：native 编译 job + 新增 `ScopedObjectDestroyWatch` 单测保证 watch 基础机制可靠。

#### D-03 🔴 `_combat_anim_finished` 在 `_scr_end_combat()` 后使用缓存的局部 `attacker` 并写回 `_main_ctd`
- 位置：`combat.cc:5994-6013`。
- 修复：把 `_scr_end_combat()` 结果存入局部 `bool endCombat = _scr_end_combat();` 后立即 `attacker = _main_ctd.attacker;`（`combatNotifyObjectDestroyed` 已在销毁时清空 `_main_ctd.attacker`），随后再执行原 `if (endCombat)` 块与 `attackInit`；先核实 `critterGetWeaponForHitMode(nullptr, ...)` 是否安全，若不安全则仅在 `attacker != nullptr` 时调用 `attackInit`（或确认原版对 null 的处理）。
- 验证：native 编译 job。

#### D-04 🔴 爆炸结算 `_report_explosion` 与非动画分支对已被置空的 `attack->extras[index]` 无判空解引用，`sourceObj` 在 `_apply_damage` 后可能悬空
- 位置：`actions.cc:1809-1814`、`:1834-1907`（c7a8e9c 让 `_apply_damage` 在生物销毁时置 `attack->extras[index] = nullptr`（`combat.cc:5295` 等），但 `:1867-1869` 直接 `critter->data...`）。
- 修复：
  - `_report_explosion` 的循环上界改为 `std::min(attack->extrasLength, static_cast<int>(EXPLOSION_TARGET_COUNT))`，所有 `attack->extras[index]` 解引用前判 `!= nullptr`；非动画分支 `:1809-1813` 同样加 null 保护；
  - `sourceObj` 用 `ScopedObjectDestroyWatch sourceWatch(sourceObj)` 保护，在 `_apply_damage` 后若 `sourceWatch.destroyed()` 置 `sourceObj = nullptr`（后续 XP/反击分支自然跳过）；
  - `_apply_damage` 前的 `mainTargetWasDead`/`extrasWasDead` 读取同样判空与 `extrasLength` 上界保护。
  - 记录为后续专项的部分：爆炸动画排队期间 `Attack` 指向的敌人被**其它**并发事件销毁（非 `_apply_damage` 内同步销毁、非 `_main_ctd` 内）需给动态 `Attack` 引入对象销毁注册表联动，架构改动大，列入「后续专项」并在报告说明残余窗口。
- 验证：native 编译 job。

#### D-05 🟡 `ScopedObjectDestroyWatch` 固定 32 槽、耗尽静默 fail-open、非 LIFO 析构永久残留槽位
- 位置：`object.cc:123-151` 与 `objectDeallocate` 标记循环；`object.h` 类声明（私有成员 `int slot_`）。
- 根因：单层伤害链占约 7 个 watch，5 层嵌套伤害/爆炸脚本即可突破 32；析构要求 `slot_ == count - 1`，非 LIFO 析构直接不清槽。
- 修复（侵入式栈链表重构，零堆分配、支持任意深度与非 LIFO）：
  - 新建独立小模块 `engine/src/object_destroy_watch.h` / `.cc`：`class ScopedObjectDestroyWatch`（接口与原来完全兼容：`explicit ScopedObjectDestroyWatch(const void* obj)`、`~`、`destroyed()`，禁拷贝；内部成员为 `const void* obj_`、`bool destroyed_`、`ScopedObjectDestroyWatch* prev_`/`next_` 双向链指针）以及 `void notifyObjectWatchDestroyed(const void* dying)`；
  - 构造函数推入双向链表头（`obj == nullptr` 时不入链或入链但恒 false——与原语义对齐 `obj==nullptr` 不入链，`destroyed()` 返回 `destroyed_`）；析构按指针把自己的节点从双向链表摘除（O(1) 摘除、天然支持任意析构顺序、零堆内存、永不超容量）；`destroyed()` 直接返回自身 `destroyed_` 成员；
  - `object.h` 改为 `#include "object_destroy_watch.h"` 并删除旧类定义（所有调用方源码无需改动）；`object.cc` 删除旧 32 槽实现，`objectDeallocate` 释放前调用 `notifyObjectWatchDestroyed(dying)` 替代遍历旧数组；把 `object_destroy_watch.cc` 加入 CMake 主引擎源列表，并新增 `ce_add_test(object_destroy_watch_test "src/object_destroy_watch.cc")` 加入 `ce_unit_tests`。
- 验证（TDD，新增纯单测）：`object_destroy_watch_test.cc` 测试 128 层嵌套全部有效、`destroy` 回调标记后仅匹配指针的 watch 报 destroyed、**非 LIFO 顺序析构**后剩余 watch 依然正确且析构全部后新 watch 不残留脏状态、`nullptr` watch 恒 false、同指针多个 watch 同时被标记（在 ASan/UBSan 下运行）。

#### D-06 🟡 `windowWordWrap` 遇到换行符/无空格长词/中文长句死循环并无限 realloc，且回退可越过缓冲区起点；`chsGetCharacterWidthImpl` 宽度契约不符
- 位置：`engine/src/window.cc:1170-1240`；`chs_font_manager.cc:592-605`（`chsGetCharacterWidthImpl` 对非空格字节返回 `wordSpacing + letterSpacing` 而 `window.cc` 又加一次 `fontGetLetterSpacing()`，且 `chsGetStringWidthImpl` 用 `characterAdvance` 口径不同）；调用方 `dialog.cc:332-340`（`_printStr`）、`movie.cc:746`、`windowWrapLine*` 系列。
- Python 逐语句实证：`"abc\ndef"`、`maxLength=200` 输出 `['abc', '', '', ...]` 无限循环；无空格中文与超宽长词同样无限空串循环。
- 修复：
  - 新建纯逻辑模块 `engine/src/window_word_wrap_logic.h` / `.cc`：函数 `std::vector<std::string> wrapTextToLines(const char* text, int maxWidth, int indent, const std::function<int(const char*, int* byteLen)>& charWidth)`。算法对每个字符通过回调取得 `{width, byteLen}`（调用方传入避免劈开 GBK/Big5 双字节字节的字节步长），循环按「当前行起点 `pos` 严格前进」不变量推进：
    - 遇换行符：取 `[lineStart, nlPos)` 为一行（去除末尾空格），`pos = nlPos + 1`，确保消费 `\n`；
    - 普通行：从 `lineStart` 累加字符宽度至下一字符超 `maxWidth` 或到 `\0`/`\n`，记录最后字符边界 `fitEnd` 与行内最后一个空格位置 `lastSpace`（及空格前切点 `spaceBreak`）；
    - 若存在合法空格切点 `spaceBreak > lineStart` 则在该处断行（去掉行尾空格、跳过下一行开头空格），否则在 `fitEnd` 硬断行；若连一个完整字符都放不下（`fitEnd == lineStart`），强制推进 1 个完整字符（保证必终止且永不产出死循环空串）；
    - `indent` 仅参与首行宽度预算（与原 `width = indent` 初始一致），`text` 为空或无剩余字符时正确收尾。
  - `window.cc` 的 `windowWordWrap` 改为调用 `windowWordWrapLines` 并把结果用 `internal_malloc_safe` 分配为原有 `char**`（`windowFreeWordList` 释放方式完全不变）；字符回调用 `fontGetCharacterWidth` 测单字节宽，字节步长根据当前 `chsFontsActive()`（或现有 DBCS 字符长度接口）对 GBK/Big5 lead byte 取 2，确保不劈汉字。
  - `chsGetCharacterWidthImpl`：空格返回 `wordSpacing`；非 ASCII 字节返回 `std::max(1, wordSpacing)`（半宽每字节、两字节约全宽，不重复含 `letterSpacing`）；ASCII 返回 `getGlyph(byte)->advance`（无 `letterSpacing`，对齐 stock `interfaceFontGetCharacterWidthImpl` 契约）。
- 验证（TDD 新增纯单测 `window_word_wrap_test` 加入 `ce_unit_tests`）：
  - 含 `\n` 多行（含连续 `\n`、末尾 `\n`、以 `\n` 开头）全部有限返回且无无限空串；
  - 无空格英文长词按宽度硬断且拼接还原所有非空格字符；
  - 模拟 GBK 双字节回调下中文长句不产生半字切片、总消费字节与输入一致、空行不产生死循环；
  - 单字符宽度大于 `maxWidth`、`indent >= maxWidth` 等极端边界均返回有限非空行序列且每行 `byteLen` 对齐字符边界。
  - 在修复前先提交纯模块接口与上述测试（初版接口先占位返回空/旧逻辑导致测试失败）在 CI 验证红灯，再提交实现跑绿灯。`chsGetCharacterWidthImpl` 与接线由 `android-native-compile` 编译验证。

#### D-07 🟡 输入重置排空 SDL 队列吞掉手柄抬起/轴回零/断连/窗口/QUIT 事件；切屏 `preserveCommands` 保留无关 `EndTurn`/`QuickLoad`
- 位置：`engine/src/input.cc:377-394`（`while (SDL_PollEvent(&e))` 全丢弃）；`mui.cc:321-327`、`:1255-1258`、`:1380`；`game_commands.h` 契约注释。
- 修复：
  - 新建纯头 `engine/src/input_event_filter.h`：`inline bool inputEventShouldDrainOnReset(Uint32 type)` 只对 `SDL_KEYDOWN`、`SDL_KEYUP`、`SDL_TEXTEDITING`、`SDL_TEXTINPUT`、`SDL_MOUSEMOTION`、`SDL_MOUSEBUTTONDOWN`、`SDL_MOUSEBUTTONUP`、`SDL_MOUSEWHEEL`、`SDL_FINGERDOWN`、`SDL_FINGERMOTION`、`SDL_FINGERUP` 返回 true；`inline void filterInputEventQueueOnReset()` 调用 `SDL_FilterEvents` 配合仅读取 `type` 的无副作用回调剔除上述事件（保留 `SDL_CONTROLLER*`、`SDL_WINDOWEVENT`、`SDL_QUIT` 交由主循环正常分发处理，摇杆回零与按键抬起不再丢）；
  - `inputEventQueueResetEx` 改调 `filterInputEventQueueOnReset()`（移除只能在 Poll 循环里做的逐手指 drain 调试日志副作用，避免在 `SDL_FilterEvents` 锁内分配/记录日志）；
  - `game_commands.h` 增加 `constexpr bool gameCommandIsScreenSwitch(GameCommandType t)`（仅 `Inventory`、`Character`、`Pipboy`、`Automap` 四种——与 `mui_game_dialog.cc:1704-1737` `muiSwitchGameScreen` 且唯一调用 `muiHoldFrameForSwitch` 的 4 种完全对应）；`game_commands.cc` 增加 `void gameCommandsRetainScreenSwitches()` 移除所有非切屏命令；`inputEventQueueResetEx` 在 `clearGameCommands == false` 时改调它（不再放任 `EndTurn`/`QuickLoad` 残留）。
- 验证（TDD）：`p0_regressions_test.cc` 已链接 SDL2 与 `gamepad_input.cc`——在其中 `SDL_Init(SDL_INIT_EVENTS)`（若未初始化）后用 `SDL_PushEvent` 投入 `SDL_KEYDOWN`、`SDL_FINGERUP`、`SDL_CONTROLLERBUTTONUP`、`SDL_CONTROLLERAXISMOTION`、`SDL_CONTROLLERDEVICEREMOVED`、`SDL_WINDOWEVENT`、`SDL_QUIT`，调用 `filterInputEventQueueOnReset()` 后用 `SDL_PollEvent` 核对只剩手柄 3 种 + 窗口 + QUIT 共 5 类事件；并 `CHECK` `gameCommandIsScreenSwitch` 对 4 种为真、对 `EndTurn`/`QuickLoad`/`Hud`/`Menu` 为假。

#### D-08 🟡 战术准星缓存目标 `gGamepadSnappedTarget` 先做解引用检查、后做存活检查（UAF 读顺序）
- 位置：`engine/src/touch_controls.cc:2563-2568`（对照同文件 `:2576` 正确的 `touchControlsObjectExists` 先判写法）；`touchControlsObjectExists`（`:1145-1153`）为纯指针身份遍历不解引用入参。
- 修复：改为 `if (!touchControlsObjectExists(gGamepadSnappedTarget) || !(targetingMode ? touchControlsIsSkillTargetable(...) : isGamepadInteractableObject(...))) { gGamepadSnappedTarget = nullptr; }` 利用 `||` 短路先判存活。同时检查 `:3015-3021` 施放后残留缓存目标在目标已销毁/地图切换时的重置（保持最小改动）。
- 验证：native 编译 job 编译；逻辑与相邻 `:2576` 既有模式一致。

#### D-09 🟡 `objectGetCarriedQuantityByProtoId` 缺空指针/深度上限且对非容器无谓递归
- 位置：`engine/src/inventory.cc:3900-3915`。
- 修复：保持原 2 参数公开签名不变，内部委托 `static int objectGetCarriedQuantityByProtoIdDepth(Object* object, const ProtoId& protoId, int depth)`：入口 `if (object == nullptr || depth > 16) return 0;`，循环内 `if (inventoryItem->item == nullptr) continue;`，仅当 `itemGetType(inventoryItem->item) == ITEM_TYPE_CONTAINER` 时才递归（非容器 `inventory->length` 正常为 0，无需遍历）。
- 验证：native 编译 job。

#### D-10 🟢 `.msg` 对话回复缓冲 900 字节硬切 GBK 半字
- 位置：`game_dialog.cc:697`（`dialogReplyText[900]`）、`:2720-2721`（`strncpy` 至 899）；`pipboy.cc:1445` 附近 `formattedText[1024]`。
- 评估与最小修复：将 `dialogReplyText` 容量扩到 `MESSAGE_LIST_ITEM_FIELD_MAX_SIZE`（4096，与 `.msg` 字段上限一致，先 Read 检查其下游数组/布局是否硬编码 900 或换行限制，若有固定布局风险则保持 900 仅做 DBCS 尾边界回退），并在拷贝处做安全边界截断（确保末尾不残留孤立 GBK/Big5 lead byte，且 NUL 终止）。同理给 `pipboy.cc` 截断处加 DBCS 尾边界保护。改动小、仅改善截断显示，由 native 编译 job 验证。

---

### E. UI / 手柄提示 / 崩溃黑盒修复项

#### E-01 🟡 UI 标签 `gamepadHintLabel` 与菜单/对话/现代轮盘实际响应键（UI 作用域忽略改键）不一致
- 位置：`gamepad_input.cc:1045-1061`；调用方 `mui_game_dialog.cc:479,485`、`exploration_ux.cc:1027-1037`、`touch_controls.cc:2461,2469`。
- 依据：`gamepadResolveUiActionSource`（`gamepad_math.cc:128-135`）明确让 UI 忽略 `gamepad_remap`，`muiFocusPollUiButton` 走 `gamepadUiJustPressed`；而标签函数查 `gRemapTable`、现代轮盘用 `gamepadJustPressed`。
- 修复：在 `gamepad_input.h/.cc` 新增 `gamepadUiHintLabel(GamepadAction action)`（按 UI 逻辑动作对应的固定物理位置生成标签，不查 `gRemapTable`）；将 `mui_game_dialog.cc`、`exploration_ux.cc` 中走 UI 快捷键的标签改用它，`touch_controls.cc` 现代 `muiRadial` 的确认/取消改调 `gamepadUiJustPressed`（先读对应行确认上下文确为模态 UI 轮盘而非游戏内战斗动作轮盘——战斗轮盘若执行游戏动作应保持 gameplay 语义或只改标签保持一致）。核对每一个修改点使「提示标签与实际响应键」严格一致。
- 验证：若纯映射逻辑可放 `gamepad_math.cc`（`gamepad_math_test.cc` 已链接）则把「UI 动作 -> 不查 remap 的物理按钮」抽成纯函数并在 `gamepad_math_test.cc` 测试改键表不影响 UI 映射；native 编译 job 验证其余接线。

#### E-02 🟡 主角编辑器滚动容器 ID `"cheats.rows"` 与子按钮 ID 前缀不匹配导致从按钮区起手滑动不能滚动
- 位置：`mui_cheats.cc:216`（及 410、631、781、903、1138 各页 `ui.scroll("cheats.rows", ...)`）与 `"cheats.status.heal"`、`"cheats.stats.max_special"`、`"cheats.bonus.*"`、`"cheats.skill.*"`、`"cheats.perk.*"`、`"cheats.rep.*"` 等子按钮 ID；机制 `mui.cc:714-722` 要求 `gActiveId.rfind(scrollId + ".", 0) == 0`。
- 修复：定义页内统一小辅助（如 `const std::string scrollId = "cheats.rows";` 并将各子按钮 ID 统一以 `scrollId + "."` 拼接，如 `"cheats.rows.status.heal"`、`"cheats.rows.stats.max_special"` 等），保证所有行内按钮 ID 均以 `"cheats.rows."` 开头（已是该前缀的保持唯一不重复拼接）；核对页面上是否有滚动区外的固定按钮误改了 ID（只改 `ui.scroll` 区域内的行内按钮）。
- 验证：native 编译 job 编译；在 `cheat` 相关纯逻辑测试或源码一致性审计脚本确认前缀一致（不造假测试，主要靠框架既有 `mui.cc` 前缀规则保证 + 真机/自动测试复核）。

#### E-03 🟡 VATS `crtWidth` 的 `std::clamp` 上下界可能倒置（UB），`freeArea` 可用高度无下限保护
- 位置：`engine/src/mui_called_shot.cc:443-447`、`:529-531`、`:566`、`:613`（及同文件其它 `std::clamp` 通查）。
- 修复：`freeArea` 当 `safe.bottom() - top` 小于最小可用高度（如 `200dp`）时回退使用 `safe`（并保证返回宽高非负）；`crtWidth` 上限 `maxCrtW` 用 `std::max(ui.dp(120.0f), body.h * 185.0f / 235.0f)` 保证 `lo <= hi` 后再 clamp，`rowHeight` 设合理正下限（如 `std::max(ui.dp(28.0f), rowHeight)`）并避免负宽度列。
- 验证：native 编译 job；通查 `mui_called_shot.cc` 中所有 `std::clamp(x, lo, hi)` 确认 `lo <= hi` 在极端分辨率下恒成立。

#### E-04 🟡 Retro HUD 悬浮托盘/抽屉背景缺少 `ui.region` 导致触摸穿透地图；Tablet 悬浮 AutoCombat/托盘与 `modesRect` 重叠；`consoleW` 下限未按 `safe.w` 封顶
- 位置：`touch_hud.cc:2177-2183`、`:2739-2740`、`:3193-3199`（背景仅加入 `gExtraHudAvoidRects` 避让外部控件，未加入 `mui.cc` 触摸捕获 `gRegions`）；`:2971-3013`、`:3124-3131`；`:2835-2850`。
- 修复：
  - 在三处面板背景绘制处调用 `ui.region(...)`（先 Read 参考项目其它面板背景的 `ui.region` 标准用法与矩形坐标系，确保传入屏幕/逻辑坐标一致），使边框与按钮间隙由 UI 捕获不透给地图；
  - 非战斗或非对应形态分支在 `buildRetroHud` 顶部统一确保 `gCombatOverflowOpen` 不残留；
  - Tablet 分支悬浮 `autoRect` 与溢出托盘底部锚点改为对齐 `modesRect.y`（参照同文件 `:2565-2568` Phone 分支已用 `modesRect.y` 不重叠的既有写法），消除与武器模式条的重叠和「先建底层热区抢占后画上层」错位；
  - `consoleW` 计算后加 `consoleW = std::min(consoleW, std::max(ui.dp(1.0f), safe.w - margin * 2.0f));` 并按 `safe` 边界收束 `console.x`。
- 验证：native 编译 job；重叠消除与屏幕内收束数学关系用 Python 按原几何公式做前后对照验证（只读模拟确认无相交）。

#### E-05 🟢 Feedback Center Retro 日志折行宽度与字号缓存参数和实际绘制不一致导致行尾被裁剪
- 位置：`error_report.cc:1509-1523`（`rebuildWrapped` 用 `10.5dp` 与 `innerWidth - 16dp` 折行）对比 `:1807-1815`（Retro 实际用 `11dp` 与 `content.w = inner.w - 28dp` 绘制并裁剪）。
- 修复：先读 `rebuildWrapped` 签名与缓存键逻辑，让折行宽度与字号直接使用绘制时的 `content.w` 与 Retro `logSize`（把 `logSize` 纳入缓存失效条件），确保折行参数与绘制参数同源。
- 验证：native 编译 job。

#### E-06 🟡 崩溃黑盒：`exitReason` 返回空串（Android <30 系统不告知）被误判为游戏崩溃；`SA_RESETHAND` 架空重入链回 handler 分支；pending 文件解析失败仍被无条件删除
- 位置：`error_report.cc:3298-3304`（只排除 `"none"` 不排除 `""`，`MainActivity.java:499-500, 527-530` 在 SDK<30 或异常时返回 `""`）；`:3002`（`SA_RESETHAND`）与 `:2929-2936`；`:2538-2552`（`O_TRUNC` 直接写正式文件）与 `:3044-3046`（解析失败也 `remove`）。
- 修复（均为信号安全或纯逻辑局部改动，不大改栈回溯机制）：
  1. `exitReason` 判定条件增加 `!reason.empty()`，且 `reason` 白名单归类（仅 `"crash"`、`"native-crash"`、信号描述等明确崩溃原因归 `Crash`，`"low-memory"` 保持 `LowMemory`，`"anr"` 等不冒充游戏崩溃详情——保持 `ErrorReason` 现有枚举，非 `low-memory` 的已知崩溃原因才标 Crash；核对 `MainActivity.exitReason` 返回值字符串集合后定白名单）；
  2. 去掉 `sa.sa_flags` 中的 `SA_RESETHAND`（`restoreAndRaiseSignal` 已显式恢复 `oldAct` 并解屏蔽重发信号，保留默认标志才能让二次崩溃进入 `gCrashHandling` 分支正确链回 bionic/ART debuggerd handler 生成系统 tombstone）；
  3. `readPendingCrashFile` 改为只有解析成功（返回 true）时才 `remove(path)`，解析为空/半写时保留文件避免把唯一线索删掉；
  4. 崩溃日志写正式文件改为「写 `<path>.tmp` 临时文件（预先用栈缓冲拼固定 `.tmp` 后缀，全程 async-signal-safe）-> `fsync` -> `close` -> `rename` 原子替换」，rename 本身 async-signal-safe 且读者不会看到 `O_TRUNC` 半截文件；多线程并发崩溃第二个线程进入时（`gCrashHandling` 已非 0）延迟极短或直接走链回不覆盖正在写的临时文件。
  - 注：信号内 `_Unwind_Backtrace` 取 loader 锁死锁风险、非主线程未安装 altstack 两项属于深层信号运行时改造，列入「后续专项」（见第四节），不在本次盲改栈遍历代码。
- 验证：native 编译 job；把 `exitReason` 归类抽成纯策略小函数（放 `crash_archive_policy.{h,cc}` 中——该文件已有 `crash_archive_policy_test` 单测！）并在 `crash_archive_policy_test.cc` 加空串/`"none"`/`"low-memory"`/`"crash"`/`"native-crash"`/`"anr"` 测试（TDD 先红后绿）。

---

## 四、已评估但本轮不强行修改的「后续专项」清单

以下问题经评估**确实成立或风险合理**，但因修复需要引入跨子系统架构变更、改变既定产品语义或需要真机/多分辨率专项回归，为遵守 `ub-mode`「最小有效编辑、一次解决一类问题、不塞半成品大重构」，本轮不强行塞入，在此给出明确优先级与方案建议：

| 编号 | 级别 | 问题与位置 | 为什么本轮不直接改 | 建议后续方案 |
|---|---|---|---|---|
| FUT-1 | 🟡 | 信号处理器 Phase 2 调 `_Unwind_Backtrace`（`error_report.cc:2874-2881`）间接取 loader 锁可能死锁（把 crash 变成 ANR 丢 tombstone）；`sigaltstack` 仅安装主线程（`:2993-3002`）但 `SA_ONSTACK` 对所有线程生效 | 需要实现并真机压测纯内存 FP/LR 帧链遍历器 + 每线程 `thread_local` altstack 接入各 SDL/Java worker 入口；盲改栈遍历易丢帧或引入新 fault | 启动时缓存各线程栈区间，信号内仅做对齐且落在 `[bottom, top)` 内的有界 FP 链遍历（≤24 帧）；提供 `errorReportInstallThreadAltStack()` 在工作线程入口调用；Android 真机 `dlopen` 并发崩溃测试 |
| FUT-2 | 🟡 | LAN 传档 ZIP 打包/解压与落盘 `fsync` 全部在游戏模态线程同步执行（`lan_save_transfer.cc:1680,1705-1711`），192MiB 上限单次冻结画面数秒甚至触发 `HangWatchdog` 误报 | 需要引入后台 worker 线程 + 主循环任务队列 + 屏幕关闭取消/join 协议 + 上传超时与连接挂起状态机配合 | 单后台 worker 串行处理导出/导入任务，HTTP 层异步挂起该客户端响应直到任务完成队列投递，关屏置取消标志并安全 join |
| FUT-3 | 🟡 | 爆炸动画排队期间 `Attack`（堆分配）的 `defender`/`extras`/`sourceObj` 可能被非 `_apply_damage` 路径的脚本销毁，而 `combatNotifyObjectDestroyed` 只清理 `_main_ctd`（`combat.cc:5474-5500`） | 需维护全部活动 `Attack*` 注册表或统一生命周期容器，涉及动画回调释放责任（`internal_free(attack)` 在 `_report_explosion`）与 sfall metarules 对 `Attack` 的访问 | 引入轻量 `Attack` 活动实例栈（RAII 注册/注销）并在 `combatNotifyObjectDestroyed` 同步所有活动实例指针；为 sfall 直接访问补存活守卫 |
| FUT-4 | 🟡 | 装备预设两套执行路径分裂（背包 `ApplyLoadout` 不查 AP 且非原子，HUD 路径 `exploration_ux.cc:3861-3945` 脱装备成功即算 `changedAny` 扣 AP 且失败不回滚却报 `"Equipped ... preset"`） | 改变战斗换装备 AP 与失败回滚行为需产品确认（AP 定价、部分槽位失败的 UI 提示） | 统一入口与纯计划函数：预检各槽可用性 -> 失败回滚原槽 -> 以 `critterGetArmor/Item1/Item2` PID 复核真实装备结果 -> 按同一策略扣 AP 与提示 |
| FUT-5 | 🟡 | Quick Meds / 自动治疗在动画回调真正使用物品前就扣 AP（`combat_tactics.cc:688,1775`），被 `scriptHooks_UseItemOn` 拦截或动画取消时白扣 AP 并可 180ms 循环空扣 | 需要专用包装回调核对物品消耗/HP 变化后再扣 AP 并处理 `reg_anim_clear` 取消退款，与 `objectUseItemOn` 返回值协议耦合 | 包装专用执行回调：记录使用前数量与 HP -> 调 `objectUseItemOn` -> 确认实际消耗成功再扣 `medApCost`，失败/取消 0 AP |
| FUT-6 | 🟡 | RPU 自愈只平移 vanilla 行 `description` 不补插 RPU 新增任务行（`pipboy.cc:3041-3058`、`quest_tracker.cc:257-384`），导致 GVAR 728（DenOrphanage）、158（GeckoEconomyDisk）等 `rpu_only` 任务在 vanilla `quests.txt` + RPU `quests.msg` 混用环境下不进四态追踪器 | 补插需要准确的原版 `quests.txt` 顺序与五元组 `(location, description, gvar, displayThreshold, completedThreshold)`；从 `quest_guidance.ini` 补建可行但需核实 RPU `quests.txt` 原始行阈值以免接取/完成判定漂移 | 从 RPU 上游 `quests.txt` 提取权威新增行五元组表，在确认探针且目标 GVAR 行缺失时按 `location` 有序插入并 `qsort` 重建缓存；补 `quest_tracker_test` 幂等与阈值断言 |
| FUT-7 | 🟡 | 引导评估器 `Hidden`（阶段条件空洞如 `BrokenHillsJailbreak` GVAR 303=4 且 GVAR 443<2）时 `questGuidanceGetPipboyCardInfo` 回退 `stages.front()` 伪造阶段 1 且 200ms 内 `hintTier` 被 `syncActiveStages` 剪枝归零（`quest_guidance_logic.cc:2651-2694`、`quest_guidance.cc:1746-1804`） | 阶段条件空洞需要改任务数据（`stage1_cond` 补 `gvar(303)==4|8` 分支）并重新跑生成器更新打包 ini，本轮先在数据层精确核实条件语义再改，避免误改任务阶段映射 | 核对 HF 1.6.2D/RPU 303 号 GVAR 取值含义后补齐 `BrokenHillsJailbreak` 的 `stage1_cond` 分片并重生成 bundled ini（`--verify-bundled` 校验）；代码层对 `qr.state != ActiveStage` 且无有效 `stageNum` 返回不可用而非伪造 Stage 1 |
| FUT-8 | 🟢 | `BrokenHillsJailbreak` 之外其余 156 项任务阶段覆盖可加入 CI 数据校验（在任务主 GVAR 字面量域扫描 `isActive && !cc && !fc && 无阶段匹配`）；`QuestGuidanceDb::parse` 不拒同名重复段（`quest_guidance_logic.cc:2312-2315`） | 低优先级防御；`parse` 重复段拒绝属于易做加固，若本轮 C++ 测试批次容量允许会顺带落地（见更新记录），否则归此 | `parse` 用 `unordered_set` 拒重复段名返回 false；Python 数据校验加阶段空洞扫描 |
| FUT-9 | 🟡 | JNI 导入 `Entry`「未知大小（0）」与真实 0 字节文件不区分（`GameImport.java:148`、`FolderSource` `COLUMN_SIZE=null` 填 0），磁盘空间预检 `bytesToWrite` 偏低且 `GameSaves.apply` 无可用空间预检 | 改动 `Entry` 数据模型与 `GameImport`/`GameFiles`/`GameSaves` 多处调用契约；本轮已用「实际接收字节 == 已知声明大小」闭环挡住半文件提交 | 增加 `boolean hasSize`（`size=-1` 表未知）并在 `StagingSink` 累计总实际写入字节对可用空间与 16GiB 上限做实时预算检查；`GameSaves.apply` 同样加预算 |
| FUT-10 | 🟢 | `COMPMaxPath`（`platform_compat.h:18`）固定 260 字节，`lsgWriteGameFiles`（`loadsave.cc:2171-2186`）在 `_patches` 长度 `>= 229` 时 `strcat`/`strcpy` 拼接 `\proto\critters` 越出 `_gmpath[260]` 写入相邻 BSS 全局 | 单纯把 `strcat` 换 `snprintf` 可在超长时返回错误（安全），完全支持深路径还需扩 `COMPAT_MAX_PATH` 并同步放宽 `platform_compat.cc` 内部 `nativePath` 260 字节缓冲（否则上层放大下层仍截断）。本轮做 `lsgWriteGameFiles` 无界拼接消除（改定长 `snprintf` 并严格检查截断、超长失败返回 `-1` 回滚事务），消除内存越界写本身 | 后续将引擎路径缓冲统一到 1024 并全链路核对 `platform_compat`；在 `save_catalog_test` 加深路径长度测试 |
| FUT-11 | 🟡 | `FolderSource` 之外的 `ArchiveSource` OOM 清理与 `import_archive` JNI 堆峰值（本轮已把条目上限降至 10 万） | 10 万条目下 Java 对象开销已降到几十 MB 安全区；全局 `Throwable` 重构风险高于收益 | 保持现有 `ArchiveSource` 构造 catch `Throwable` 关闭 descriptor 的小加固（若代码简洁可顺带，非必需） |
| FUT-12 | 🟢 | `mui_retro_ui` / Pip-Boy 四态与地区桶控件 ID 按行号 `i` 命名（`mui_pipboy.cc:926-973`）导致重排后焦点落到新行号任务；`sortActiveItems` 置顶区不按 `pinnedKeys_` 顺序 | 改 ID 为 `questKey` 需同步核对 MUI 焦点清理与现有 UI 自动测试（`dev_autotest.cc` / `mui_retro_ui_test`）对该键的引用 | 卡片控件 ID 改用稳定 `item.questKey`，切页/切桶同步清 `gActiveId`/焦点 ID；补 MUI 集成测试 |
| FUT-13 | 🟢 | 字体分页图集 LRU 以 `gFrame` 帧号为时间戳，同帧并列恒淘汰 0 号页造成缓存抖动（`mui_draw.cc:587-595`） | 正确性无问题（淘汰同步清 UV map），仅极端字形量下同帧抖动性能优化；改 tick 需微调 `Page` 结构与 touch 点 | 加 `uint64_t lastUsedTick` + 单调递增 `gLruTick` 在命中/绘制 touch 时更新，淘汰取最小 tick |

---

## 五、验证策略与 TDD 红/绿证据记录

### 5.1 验证分层（严格遵守本机不编译纪律）

| 层 | 本地验证（允许） | GitHub Actions 验证（构建/编译） |
|---|---|---|
| Python 工具与 `tools/tests/` | `python3 -B -m unittest discover -s tools/tests -p 'test_*.py' -v`（先红后绿，记录本地失败/通过输出） | `ci.yml` `tools-check` job 每次 push/PR 执行 |
| 任务库生成与数据一致性 | `python3 -B tools/build_quest_guidance_db.py --verify-bundled`（只读校验，不写产物） | `tools-check` 同步执行（如需） |
| Worker JS | `node tools/feedback_relay_worker/worker_test.mjs`（纯脚本无构建） | `ci.yml` `tools-check` 执行 |
| Web Python 与脚本序列化 | `python3 engine/tests/script_serialization_test.py`、`(cd engine && python3 -B -m unittest discover -s os/web -p 'test_*.py')` | `ci.yml` `cpp-tests`；`android-release.yml` 补脚本序列化 |
| C++ 纯逻辑与新增纯模块单测（29+ 项） | 不本机编译 | PR 阶段先推「接口骨架/现状 + 失败测试」在 `cpp-tests`（ASan+UBSan，Debug）跑出**红灯**并记录 run；随后推实现修复 commit 跑出**绿灯**；新增 `object_destroy_watch_test`、`window_word_wrap_test`、`jni_utf8_test` 加入 `ce_unit_tests` |
| Java JUnit 与 3 个 `*TestMain` | 不本机跑 `javac`/Gradle | PR 阶段在 `android-jvm-tests` 跑出新增测试**红灯**，修复后跑**绿灯** |
| 全量引擎 C++ NDK 编译与链接 | 不本机跑 NDK/CMake 构建 | `ci.yml` 新增 `android-native-compile` job 对每次 PR/push 跑 `./gradlew assembleDebug -PabiFilters=arm64-v8a` |

### 5.2 分支与提交纪律

- 分支：`fix/code-review-v1.4.0` -> 提交 PR 触发 CI（`ci.yml` 含 `pull_request` 触发器）验证红灯与绿灯 -> 全绿后合并进 `main`（不 force-push，不改已发布 tag）。
- 提交规范（`ub-mode`）：小而有序的显式路径 `git add <具体文件>`（绝不 `git add .` / `-A`，绝不提交 `handoffs/`、签名材料或本机路径），每条 commit 说明 **why / what changed / how verified**；提交前跑 `git diff --check` 与密钥/路径扫描。
- `handoffs/` 交接套件严格只存本地，由 `.gitignore` 排除，不进入任何 commit 或远端。

### 5.3 实测红/绿验证结果（真实记录）

#### 本地红灯与绿灯（Python / Node，无编译）

- **Python 红灯**：新增 `tools/tests/test_tools_hardening.py`（13 项）后，未改实现前运行 `python3 -B -m unittest discover -s tools/tests -p 'test_*.py'` 输出 `Ran 13 tests ... FAILED (failures=8, errors=3)`（11 项失败/错误全部命中预期原因：Host 检查返回 200 而非 403、绝对路径 filename 导出返回 200 而非 400、`exportId` 同秒碰撞、`index=0` 未拒绝、`finish` 异常直接 TCP 断连 `RemoteDisconnected` 且状态文件被删、`strict` 参数不存在、重复键未抛 `ValueError`、`verify_ce_dat_asset_parity` 缺失等）。
- **Worker 红灯**：`node tools/feedback_relay_worker/worker_test.mjs` 在实现前输出 2 项失败（`OPTIONS` 预检返回 204 且 `ACAO: *`；GAS 返回 200 HTML 时 Worker 返回 `200 {"ok":true,...,"backend":"gas"}`）。
- **Python / Node 绿灯**：修复后 13/13 Python 测试 `OK`、Worker 测试 `All worker tests passed`；`build_quest_guidance_db.py --verify-bundled` 输出 PASS（157 项任务 0 警告，157/157 三语提示齐全且 0 缺字，说明 strict 校验与原子写未改变任何合法产物字节）。

#### GitHub Actions CI 红灯（TDD 先证失败）

- **红灯 PR**：`https://github.com/dororo42/fallout2-handheld-NS/pull/1`（Draft PR，base `dororo42/fallout2-handheld-NS:main`）。
- **红灯 CI run**：`52920540116`（提交 `0ade36d`，含测试与保持现状语义的模块接口骨架）。
  - `Tools & Version Hygiene`：**通过**（证明 CI 上的 Python/Node/bundled 测试正常）。
  - `Android ARM64 Native Engine Build`（新增门禁）：**通过**（证明骨架与 `object.cc`/`input.cc` 接线在 NDK 下完整编译链接）。
  - `C++ & Web Unit Tests`：**失败，13/32 项 C++ 测试运行时断言失败**（零编译错误、零 Sanitizer 错误）——失败项恰为：`save_catalog_test`、`combat_tactics_logic_test`、`cheat_controller_test`、`message_dbcs_test`、`quest_tracker_test`、`lan_save_transfer_test`、`cjk_charset_test`、`game_language_test`、`p0_regressions_test`、`quest_guidance_test`、`object_destroy_watch_test`（打印 `depth 60 expected destroyed=1`）、`window_word_wrap_test`、`jni_utf8_test`；其余 19 项原测试全部通过（未破坏既有功能基线）。
  - `Android JVM Tests`：Gradle `testDebugUnitTest` 编译通过并运行，新增 3 个目标测试全部 `AssertionError` 失败：`FeedbackClientTest.endpointManifestAndFailoverCapAttemptCount`、`GameFilesTest.stagingSinkRejectsShortStreamAgainstDeclaredSize`、`GameSavesTest.journalReplayAfterMovesCompletedKeepsNewSave`（123 tests completed, 3 failed, 1 skipped；符合预期的红灯）。

#### GitHub Actions CI 绿灯（修复后全量通过）

- **最终绿灯 CI run**：`52923293721`（提交 `f2225f15a9626e2914cf0da4fd174abb3f4b9479`），全部 4 个 job **`success`**：
  | Job | Job ID | 结果 | 关键输出 |
  |---|---|---|---|
  | C++ & Web Unit Tests | `163848302633` | ✅ success | **32/32 tests passed (100%)**（ASan+UBSan Debug）；`script_serialization_test.py` PASS（2328 + 608 用例）；`os/web` Python 测试 21 项通过 |
  | Android JVM Tests | `163848303071` | ✅ success | Gradle `testDebugUnitTest` BUILD SUCCESSFUL（含全部新增 JUnit 测试）；3 个独立 `javac` `*TestMain`（含 `GameLanguageTestMain: ok` 新增 `schinese`/`tchinese` 断言）全部通过 |
  | Tools & Version Hygiene | `163848303031` | ✅ success | VERSION 一致与语法检查、`tools/tests` unittest、bundled 任务库离线校验、Node Worker 测试全部通过 |
  | Android ARM64 Native Engine Build | `163848303148` | ✅ success | `./gradlew assembleDebug -PabiFilters=arm64-v8a`（NDK 27.3.13750724 + CMake 3.22.1）完整编译链接全部引擎 C++ 源码与 `libfallout2-import.so` |

- 新增测试目标全部通过：`object_destroy_watch_test`、`window_word_wrap_test`、`jni_utf8_test`（连同原有 29 项共 **32 项** C++ 测试，全部带 `-UNDEBUG`，且 3 个文件共 225 处 `assert` 已改为副作用保留的 `CHECK`）。

## 六、执行日志（`ub-mode` Keep a Log）

1. **克隆与环境**：默认本机 `127.0.0.1:10800` 代理隧道超时，按用户建议改用局域网代理 `http://192.168.2.153:16492` 成功克隆并写入该仓库本地 git 配置；核对 `AGENTS.md` 与 `engine/AGENTS.md` 以及用户全局纪律（编译构建只在 GitHub Actions，不在本机手工编译；不发布版本时不递增版本号、不打 tag）。
2. **审查与独立复核**：7 领域并行子代理初审约 75 项发现；主线程逐条核对源码/调用链，并用 Python 模拟 `windowWordWrap` 指针推进（证实 `\n`、无空格长词、GBK 中文三种输入都死循环空串分配）、模拟存档日志重放与覆盖槽位重叠、按 Python `gbk`/`big5` 标准表核对编码，据此**推翻**了 `ApplyLoadout` 标志污染误报（`item.cc:495` 已清 `OBJECT_EQUIPPED`），**校准**了 `objectGetCarriedQuantityByProtoId` 的 `ObjectData` struct/union 定级。
3. **评估成文**：先提交 `docs/CODE_REVIEW_REPORT.md`（commit `c0cbf1a`）。
4. **批次 A（Python/Worker）本地红绿**：先写测试跑出 11/13 失败 + Worker 2 失败，再实现修复至本地全绿，提交 `329230f`。
5. **CI / CMake 门禁与 TDD 红灯**：新增 `android-native-compile`（补原 CI 从不编译全引擎 native 的盲区）、`tools-check` 运行 Python/Worker/bundled 测试、`-UNDEBUG` 与 `assert`->`CHECK`；写入 C++/Java 失败测试及保持现状语义的接口骨架，提交 `1b6a19f`、`08596ac`、`0ade36d` 并推送分支、开 Draft PR 跑出红灯 `52920540116`。
6. **修复实现与有序提交**：分 4 个内聚提交实现 Java、纯逻辑、引擎生命周期/边界、UI/JNI/崩溃黑盒修复（`dc3edba`、`ed746ca`、`3b68fc8`、`d821f50`）。CI 迭代过程中每次失败均拉日志一次性定位根因后单点修复，无盲目试错：
   - `52921855028`：watch 友元声明缺失 + `ProblemDialog` 局部变量名与 lambda 形参同名（commit `1baacde` 修复）；
   - `52922246113`：整串合法 UTF-8 测试串绕过流内嗅探的测试夹具问题、30% 阈值测试期望笔误、`p0` lambda 内 CHECK 返回类型 UB、`paths.cc` 子目录 include 路径（commit `594d4d2` 修复，同时 JVM 测试已转绿）；
   - `52922709486`：全引擎 NDK 编译已转绿、31/32 C++ 通过，仅剩测试字面量 `"A\xB0\x7DB"` 触发 C++ `\x` 贪婪十六进制解析（commit `f2225f1` 改为显式字节数组并全仓扫描同类写法）；
   - `52923293721`：**全绿通过**。
7. **已知验证边界（诚实声明）**：
   - 本次未递增 `VERSION`、未打 tag、未发布 APK/Release；远端仓库未配置 `ANDROID_RELEASE_KEYSTORE_*` 签名 secrets（属预期，发布不在本次范围内）。
   - HUD 触控热区/重叠/ID 前缀、VATS 小高度布局、任务引导失败态文案展示等真机交互项已通过 CI 编译与纯逻辑/不变量测试，但按 `engine/AGENTS.md` 约定，**真机画面与手感仍需后续实机抽查确认**（候选修复状态，不冒充已完成真机验证）。
   - 第四节列出的「后续专项」（如信号内 `_Unwind_Backtrace` 改无锁 FP 遍历、每线程 altstack、LAN ZIP 后台 worker 化、爆炸 `Attack` 全活动实例销毁同步表、装备预设两入口原子合并与回滚、RPU 新增任务行五元组补插、`COMPAT_MAX_PATH` 260 全局扩容等）已给出明确方案，建议作为下一专项推进。
