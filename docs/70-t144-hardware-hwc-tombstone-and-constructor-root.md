# T144 真机工程报告：双 tombstone 槽与独立日志槽取得 HWC 崩溃回溯，定位 vendor HWC 静态构造器的显示管理器硬依赖

**记录日期：** 2026-12-23（UTC+8）。**性质：** `flash-record.json` 记为 `round=T144`、2026-12-23 的独立受控真机取证轮，以及本报告对私有证据的只读独立核对。**结论：** T141–T144 每轮分别使用并永久消耗新的 `DAND141…144` 身份/marker，均由独立内核计时器回到 recovery，再由主代理核验并回滚到同一 `a5b482…07cc2` 基线；本轮 T144 是最终成功的**取证工具**，不是功能修复或新的长期授权。T144 使用最终 **T142L v6** 内核 `#142`（`Image.gz` SHA-256 `59298d47…d20525c` 的完整值见下），在同一真机同时取得 OMX 与 HWC 两套 `crash_dump` 的 tombstone protobuf 前缀、独立 DEBUG 日志槽回溯，以及主进程 libc fatal 通知行。对 HWC（pid/tid118、uid1000、`hal_graphics_composer_default`）的机器回溯给出：`linker64 call_constructors` → vendor HWC 的 `_GLOBAL__sub_I_hwc2.cpp` → `HWCMediator::HWCMediator()` → `DispDevice::getInstance()` → `DispDevice::DispDevice()` → `libc abort`。这把首因钉在 **vendor HWC 静态构造时过早初始化 `DispDevice`，对缺失/不可用的 MTK 显示管理器形成硬依赖而主动 abort**；不是 TEEI、OMX seccomp 或 vold 的次生链。**没有取得人类可读的 Abort message 纯文本，也没有单次失败调用的 errno；不得编造具体报错句。** OMX 是另一条独立的 `libminijail` 解析 seccomp 策略后 fatal 的路径，vold 仍是更晚发生、待单独处理的异常。上行再次不完整且 CRC 未验证，所有 tombstone 都只是每次 8192 B 写入的前缀/截断捕获，不是完整 tombstone；未到达可操作桌面，原 T139/T140 报告不变，原始 hex、二进制负载、镜像、ELF、marker 内容均不发布。

## English abstract

T144 is the final controlled hardware diagnostic run in the T141–T144 sequence. Every round used a fresh identity and consumed one-time marker; all returned to recovery through an independent kernel timer and were restored to the same original boot baseline. T144 runs the final T142L v6 `#142` kernel (`Image.gz` SHA-256 `59298d479a47a3019c783a734c94033a2bc052bdc220766e2ff307857d20525c`) with two rebindable tombstone slots and four independent log slots. Hardware output confirms both an OMX `crash_dump` (tgid424) and an HWC `crash_dump` (tgid435): their tombstone protobuf writes on fd9 returned 8192 bytes but only bounded prefixes survived, while independent fd3 DEBUG log records retain the crashing frames. HWC's tombstone identifies the fatal process as pid/tid118, uid1000, SELinux `hal_graphics_composer_default`, command line `/vendor/bin/hw/android.hardware.graphics.composer@2.1-service`, with native `SIGABRT` and code -1 (`SI_QUEUE`). Its first serialized thread (id178, `vndbinder:118_1`) is a normal binder-waiting thread, not the crashing thread. The real crashing trace, from the independent DEBUG log slot, is libc `abort+180` ← vendor `hwcomposer.mt6765.so` `DispDevice::DispDevice()+872` ← `DispDevice::getInstance()+76` ← `HWCMediator::HWCMediator()+260` ← `_GLOBAL__sub_I_hwc2.cpp+88` ← `linker64 call_constructors+74`, with HWC BuildId `d5bc622690253b320ec9e64c26c802f3`. This pins the first failure to vendor HWC static construction: `DispDevice` initializes too early and aborts on its hard dependency on the MTK display manager; mappings include `/dev/mtk_disp_mgr`. The plain Abort message text was not recovered, so neither its wording nor an exact failed syscall/errno is claimed. OMX independently aborts through libc ← libminijail `do_fatal_log` ← `minijail_parse_seccomp_filters_from_fd` ← vendor `SetUpMinijailList`, a 32-bit seccomp-policy parsing fatal, not the HWC root. vold fails later and triggers `reboot,vold-failed`; its true cause remains outside this proof. The T133 timer returned at 68.581914 s; rollback readback exactly matched the pre-write backup. The ASCII uplink is not authenticated: declared 196532 B against a net shortage of one 256-byte chunk, with an odd 513-character line; the 196276-byte partial is heuristic evidence only.

## 1. 从 T141 到 T144：连续受控取证与工具局限

- **每轮都是消耗性新身份，均安全归位。** 根据更新后的 `T139-HANDOFF.md` 第7节及本轮私有记录：T141 使用 `DAND141`、T142 使用 `DAND142`、T143 使用 `DAND143`、T144 使用 `DAND144`，均是全新未用身份与新的独占一次性 marker；各轮均单次握手、独立内核 timer 自动回 recovery、整 boot 读回/回滚、清理暂存。**DAND141、DAND142、DAND143、DAND144 全部已消耗，下一轮必须新身份/DAND145 或更高及新 marker。** 中间各轮均未修改 FBE/密钥/策略以放宽限制，未持久安装实验内核。
- **T141–T143 只作工具演进局限，不另列报告或夸大成果。** ① 早期 T141L 只捕 plain write，tombstone 预算按 fd1 隔离，真机首次看到 `exe=crash` 通过 `write(fd9)` 写二进制 protobuf，却只保留有限前缀；这反而证明有效 tombstone 通道是 fd9，不是 fd1。② 下一版扩大 tombstone 捕获，但公共池被较早 OMX 等记录消耗，只恢复到 tombstone 开头/最早线程，无法独立证明 HWC 崩线程。③ T143 的 v5 原型暴露出 log-only 较早占用槽、DEBUG 大小写过滤缺陷等，已弃用，不能作为根因证据。它们是本轮 v6 设计的反例与需求来源，不把中间尝试当成功或多次完整取证。
- **T144 的最终工具。** `flash-record.json` 的 `kernel_gz_sha256` 为 `59298d479a47a3019c783a734c94033a2bc052bdc220766e2ff307857d20525c`；`kernel_note` 标注 `T142L v6 final #142`：tomb 槽只绑定成功 plain write，log 槽独立，raw 上限2048 B，动态 `kmalloc(GFP_ATOMIC)` 且各路径 `kfree`，并记合成 native/AArch32 compat 与压力 QEMU PASS。这里 **T142L 是工具谱系，#142 是内核构建号，T144 是真实硬件轮身份**；真机串口输出行的探针标签仍沿用 `T141L`，不能据该旧标签把硬件轮认成 T141，也不能把不同轮原始记录拼接。
- **本轮特别边界。** 工具证明的是两套 crash_dump 被分配不同 tomb 槽并能分别绑定独立 log 槽，拿到的是有界前缀和真正崩线程回溯；不是完整 tombstone、不是已找到可替代的软件 HWC，也不是所有问题修复。T144 仍走隔离 COW fresh-data 路线；HANDOFF 第7节综述记本轮 fresh-data 再次成功，但本次提供的 T144 partial 因内核环覆盖从约12.1 s 才保留，**没有早期 formatter/T119 行**，故本报告不编造 T144 formatter 时刻；幸存后段仍直接记录加密初始化成功。

## 2. T144 身份、最终内核哈希、回滚对象与证据

- **T144 新身份与新主机握手。** `flash-record.json` 记 `round=T144`、`date_local=2026-12-23`、`purpose=prove HWC tombstone and crashing backtrace with T142L v6 rebound slots`，`authorized_by_user=true`。主机 `Invoke-T144Pair.ps1` 实际使用 `DAND144SIGKEY`/T144 标识与 `T144 READY/GO/ACCEPT`，不含旧 `DAND143SIGKEY`；新 marker 运行前不存在、独占持久创建后才有唯一 GO。已消耗 marker 文件名仅为 `t144-host` 下 T144 专用 `.consumed`，当前保留、1 B；**不复述其内容/哈希/nonce/私有跟踪全文，永不复用。** stdout：`T144: accepted; consumed.`，配对退出码0。

| 主机本地时间（UTC+8，来自自跟踪 UTC） | 事件 | 结果 |
|---|---|---|
| 00:55:59.070 | `session_start` | 等待新 DAND144 设备 |
| 00:56:10.815 | `reboot_sent_local` | 单次重启；`single_reboot=true`、`marker_existed_before=false` |
| 00:56:24.044 / .059 | 解析到新实例 COM22；端口打开 | 各一次 |
| 00:56:24.077 / .128 | `ready_valid`；`identity_rechecked` | 各一次 |
| 00:56:24.159 / .164 | `marker_committed`；`go_sent_once` | 持久消费先于唯一发送 |
| 00:56:24.181 | `accept_valid` | 一次匹配接受 |
| 00:57:26.158 / .159 | 旧 host 记 `uplink_capture bytes=393380 complete=True elapsed_ms=61966`；`uplink_end_seen=True` | 标志仅是旧解析器收尾；**非CRC/完整性证书** |

| 对象（私有副本或构建产物，不上传） | 字节数 | SHA-256 / 独立核对 |
|---|---:|---|
| T142L v6 最终内核 `Image.gz`（目录 `t142-logdtee/artifacts`） | 11,582,037 | `59298d479a47a3019c783a734c94033a2bc052bdc220766e2ff307857d20525c`；本报告独立重算等于 record 与构建说明 |
| 真机短候选 `t144` boot | 11,749,376 | `d857bc4bf4ea24df7d41e88afbbb86847f71c48918d7bdcb2737b985dfc9c6fc` |
| 写前备份 `pre-t144-boot.img`（#118基线） | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` |
| 写后回读 `post-write-t144-readback.img` | 67,108,864 | `6cc093a22cca2225b81f06a1cbb0fbd7fab6d39eb6fece402ecd535e6d2e03d0`；等于设备记录与预测 |
| 回滚回读 `rollback-readback.img` | 67,108,864 | `a5b482…07cc2`；与写前备份逐字节相同 |
| 原始 ASCII 上行 `uplink-ascii.txt` | 393,380 | `f67e8d470dcfa933f00858b6e1bad30af2497cd903b1aec5d3ce65b52f689b70`；不提交 |
| 启发式 partial `decoded-t144-partial.bin` | 196,276 | `d4cf7dfc2e84d4fa7ada26e0351c98a14c146c46915222c9abbb1d82c66f6f74`；非完整认证原帧 |
| `tomb-log-preview.txt`（离线解码预览） | 23,332 | `f1f5d09213fcec5d80abe994325f10244683fad431bb8e89fb42afedf97c4e10`；私有，本报告只摘脱敏字符串/符号 |
| `hwc_tombstone_decoded.txt`（HWC protobuf前缀解码） | 1,992 | `9c78e5b415434b8abd4c8e3a5e27c7eacc42ccfa4578f5f186ade69789faf8ee`；只读核对字段/SIGNAL/首线程，不复制寄存器/原始字节 |

- **仅写 boot 前缀。** `remote_prefix_blocks=5737`×2048 B＝**11,749,376 B**；尾 **55,359,488 B** 与写前备份逐字节相同。本报告实际读取三幅64 MiB镜像：写后回读前11,749,376 B哈希等于真实候选 `d857…c6fc`，整文件等于记录/预测 `6cc0…03d0`；回滚整文件与写前 `a5b482…07cc2` 逐字节相同。`recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606` 写前回滚后保护摘要一致。工具输出/原始负载是私有证据，没有提交 `.img`、ELF、ramdisk、串口全文、marker 或原始 hex。
- **QEMU与真机分开。** `kernel_note` 所记合成场景 PASS 是上机前逻辑验证；本节/第5–7节为 T144 真机输出，经本报告独立解析 hex 片段与跨记录核对。不把 QEMU 合成栈当实机回溯，也不把一次实机成功写成所有时序/负载均无遗漏。

## 3. 上行再次不完整：声明196532 B、净缺一块、partial只能作启发式

| 项目 | 独立复算 |
|---|---|
| 原始 ASCII | 393,380 B，纯可打印 ASCII＋LF；无 CR/NUL/非ASCII，769个非空记录＝2帧界＋767数据行 |
| 帧界 | 首 `T134 LOG_BEGIN 196532 dd5a6799`，末 `T134 LOG_END 196532 dd5a6799`；继承标签与声明值，不等于校验通过 |
| 数据行 | 765条×512字符＋**1条×513字符（奇数，零基数据行23）**＋1条×360字符；精确合计 **392,553 hex字符**，全部为合法小写 hex；声明需393,064，少 **511 hex字符** |
| 缺陷与净缺口 | 应有767条整行＋360字符尾行；实际765条整行＋1条畸形513＋尾行。按槽位为少一条正常512字符整行，同时异常行多1字符，净−511 hex字符。取证记录以“丢弃异常行最后1字符”的启发式恢复前512字符→256 B，因此实得 **196,276 B**，比声明少 **256 B**，等价净缺一个整块 |

- **重建核对。** 从原始ASCII仅将数据行23取前512个hex字符解码256 B、其余各行独立偶长解码拼接，独立得到与保存partial完全相同的196,276 B和SHA-256 `d4cf…6f74`：正常整行765×256＝195,840 B，尾行180 B，异常行启发式256 B，总计196,276 B。partial保留1,584条非空解码行，从 `<14>[   12.115095] init: [libfs_mgr]Running /system/bin/e2fsck on /dev/block/dm-8` 开始，早段已被内核日志环覆盖，不能用于T144 formatter时序；后至68.581914 timer行。异常数据行及启发式256 B对应partial字节约`[5888,6144)`，重叠约12.368–12.375 s的early mount/slaves文本；该范围的部分行出现坏字节/不可靠拼接，本报告不引用为事实。
- **取证失败的确切含义。** 整段hex为奇数、缺块且畸形，不能全量`bytes.fromhex`或对声明输入复算CRC；`capture-integrity.json`明确 `integrity_verified=false`，只记CRC beacons `dd5a6799`，没有独立校验通过。旧host看到`LOG_END`就`complete=True`/退出0，与T139/T140同类的传输脆弱性再次出现；不能写成“完整tombstone上行”。下面所有日志/探针引用来自hex内容合法的完整行，T144关键探针记录位于12.37 s异常区之后，独立解码可读；丢失数据块的具体位置与内容仍未知，不能把未观察到当绝未发生。
- **截断还有独立于传输的第二重限制。** 即使hex行完整，v6对native plain写入每次最多复制2048 B；原始fd9写返回8192，捕获头明确`truncated=1`。因此既不能把partial当全帧，也不能把多个前缀拼成完整tombstone或从“没看到某线程/Abort message”推断其不存在。第5–7节只使用实际解码的字段/帧。

## 4. T142L v6 的修复目标与真实双槽绑定

- **针对此前失败的两项结构修复。** 最终v6将 plain write 的 tombstone / DEBUG日志类写与native writev日志分开计费：**2个 tomb 槽，每槽24,576 ASCII字节预算**；**4个独立 log 槽，每槽4,096 ASCII字节**，总硬上限67,584 ASCII。tomb槽只在成功 plain write 时绑定，避免较早log-only事件占错槽；每事件raw上限2048 B，记录有kind/slot/ret/orig/captured/truncated/长度/偏移等，hex仅内核产生、不把用户数据作格式串。源码/报告将最终版称T142L v6、内核`#142`；真机raw行前缀仍为继承的`T141L`，本报告用同一事件id/时间和tgid对应，不更改原始标签来“美化”。
- **记录组织核对。** T144 partial含151条物理探针输出行，对应30个连续事件ID 162…191。多数tomb/log大事件跨多行：每128 B原始负载一片，每行再拆64 B hex块。`tomb-log-preview.txt`是离线把同一事件各片按偏移拼回有界前缀后的私有解码预览，**不是原始串口文本，也不是完整转储**；`hwc_tombstone_decoded.txt`只是其中HWC protobuf有界前缀字段解析。本报告独立解码关键事件（尤其id190、189、162与ids163–183），不重贴原始hex或二进制。

### 4.1 两个独立 tomb 槽及四日志槽的实捕

| 崩溃辅助进程（探针上下文） | tomb槽及成功plain写 | fd9写入的可见捕获 | 真正回溯所在独立log槽 |
|---|---|---|---|
| `tgid424/tid424 exe=crash`，OMX的crash_dump | slot0：ID188 `fd5 ret1 captured1`；ID187 `fd7 ret12 captured12`；ID186、185、184各一次`fd9 ret=orig=8192 captured=2048 truncated=1`；ID183 `fd9 ret=8192`但幸存片段共1408 B | 三次2048 B截断前缀＋一次幸存1408 B；另有1/12 B小写。这是4次独立的8192 B写，不得拼接成约7.5 KB完整文件 | **slot1**：ID182/181/180/179/178/177，来自`src=writev fd=3 stream=log`，解码出`DEBUG.signal…`、`backtrace:`及#00…#03 |
| `tgid435/tid435 exe=crash`，HWC的crash_dump | slot1：ID176 `fd5 ret1 captured1`；ID175 `fd7 ret12 captured12`；ID174、173、172各一次`fd9 ret=orig=8192 captured=2048 truncated=1`；ID171幸存片段共1408 B | 三次2048 B截断前缀＋一次幸存1408 B；另有1/12 B小写。每次仍是原8192 B写的最多2048 B来源，不连续拼成完整HWC tombstone | **slot3**：ID170/169/168/167/166/165/164/163，来自`src=writev fd=3 stream=log`，解码出`DEBUG.signal…`、`backtrace:`及#00…#05 |

- **双槽确已分别绑定到不同角色。** 两个完全不同的crash_dump全局tgid424/435分别使用tomb slot0/slot1，且相应日志分别进入独立slot1/slot3；前轮“先到较早OMX占公共预算、HWC只剩开头”的失败模式已被v6绕开。日志槽的独立性使HWC的真实崩线程帧与HWC protobuf中最早序列化线程分离，证据见第5节。这里只声明实际绑定的两tomb槽和两个使用到的日志槽；其余log槽未被本报告用于推断，未取得所有线程/全部映射并不代表槽不存在。
- **捕获长度不等于原始写入长度。** 如id174（HWC第一个fd9写）元数据为`ret=8192 captured=2048 truncated=1`，后三写同理；末尾两次（OMX id183、HWC id171）在partial中仅恢复1408 B前缀。`tomb-log-preview.txt`据此分别生成各次写、各槽的可读独立预览，而不是把各次write的2048 B串接伪造完整文件。名称`NONCONTIGUOUS_do_not_decode_concat`等旧轮警示同样适用：多个write、多个槽、多个tgid的片段不能串接后当单个完整protobuf或完整栈。

## 5. HWC确证：进程身份、静态构造器调用链、根因位置与文本边界

### 5.1 Tombstone protobuf有界前缀确认对象是vendor HWC pid118

`hwc_tombstone_decoded.txt`是对实际捕获前缀的离线字段解析。顶层字段重放含`SIGNAL [(1,6),(2,'SIGABRT'),(3,18446744073709551615),(4,'SI_QUEUE')]`、`ENTRY [(1,178),(2,1672)]`；结合记录的Android tombstone字段映射：**pid118、tid118、uid1000**，SELinux `u:r:hal_graphics_composer_default:s0`，命令行 `/vendor/bin/hw/android.hardware.graphics.composer@2.1-service`；signal编号6/名称SIGABRT，无符号32位wire `-1`解析为`SI_QUEUE`。这些身份与同轮 init 服务 `vendor.hwcomposer-2-1 (pid118)`、T144 id190的fatal通知文本tid/pid118以及后面同角色调用栈相互独立吻合，不是仅靠进程名猜。

- **不要误读最早序列化线程。** 解码前缀仅包含首个`ENTRY(1,178,1672)`，解析出的名字`vndbinder:118_1`。其寄存器/PC属于正常等待Binder ioctl的线程状态，**不是崩溃线程，更不是abort栈**。只捕各次写前2048 B还会错过后续线程/映射/模块表尾部，不能拿首线程伪造成“崩线程”、不能把缺少其他线程当只有一线程。本报告不摘寄存器值或原始protobuf字节。
- **映射提供的关键证据。** 实际tombstone前缀的字符串/映射部分同时含 `/vendor/lib64/hw/hwcomposer.mt6765.so` 及 **`/dev/mtk_disp_mgr`**，并有该vendor库的BuildId等；后者说明HWC进程地址空间中出现了MTK显示管理器设备映射/路径。它支持DispDevice初始化与该设备的直接依赖，但仅凭路径字符串不能宣称open成功、某errno或已取得驱动返回；精确失败点由下面的真实控制流定位。

### 5.2 真正崩线程的原始DEBUG回溯（HWC crash_dump tgid435，独立log slot3）

`tomb-log-preview.txt`对硬件hex负载离线解码后，tgid435的fd3记录是`crash_dump`给crash日志缓冲写的ASCII文本，不是从错误首线程推测。先捕获`DEBUG.signal 6 (SIGABRT), code -1 (SI_QUEUE), fault addr --------`、`DEBUG.backtrace:`，随后逐帧原文（只摘符号/PC/BuildId，省略liblog二进制前缀）：

| 帧 | PC | 模块与符号 | 机器证据含义 |
|---:|---|---|---|
| #00 | `0x000000000008cd24` | `/apex/com.android.runtime/lib64/bionic/libc.so` · `abort+180` · BuildId `666f45c8b144d6061009bf877ee6b932` | 主动abort最终进入libc；不是内核直接SIGSYS或仅名称推测 |
| #01 | `0x00000000000a6b10` | `/vendor/lib64/hw/hwcomposer.mt6765.so` · `DispDevice::DispDevice()+872` · BuildId `d5bc622690253b320ec9e64c26c802f3` | 直接调用者位于vendor HWC的DispDevice构造器；构造器初始化阶段已失败 |
| #02 | `0x00000000000a673c` | 同HWC库 · `DispDevice::getInstance()+76` · 同BuildId | 从单例取得/首次构造进入，说明早初始化路径 |
| #03 | `0x00000000000513b4` | 同HWC库 · `HWCMediator::HWCMediator()+260` · 同BuildId | HWC核心中介者自身构造期间调用 |
| #04 | `0x00000000000617e8` | 同HWC库 · `_GLOBAL__sub_I_hwc2.cpp+88` · 同BuildId | C++全局静态初始化thunk，发生于`hwc2.cpp`翻译单元全局构造阶段 |
| #05 | `0x00000000000528cc` | `/apex/com.android.runtime/bin/linker64` · `call_constructors+74`（符号为`__dl__ZN6soinfo17call_constructorsEv+74`） | 链接器加载库后调用静态构造器；证实源头是so加载期而非后来SurfaceFlinger/HAL事务、OOM随机杀或seccomp |

对应记录为tgid435、slot3、kindlog、exe=crash、`src=writev fd=3`；ID170…163。每帧保留BuildId时部分尾部较长，最后#05所在记录原始长176 B，当前幸存负载128 B（有界/截断前已包含足以确认模块与`call_constructors+74`的符号），不宣称所有帧逐字节全量或完整tombstone。PC/符号/调用方向与早先静态分析指向的vendor符号一致，形成本项目的硬件确认。

### 5.3 可由回溯钉死的结论，以及不能伪造的Abort纯文本

- **硬件支持的根因位置。** HWC进程启动加载其vendor共享库时，链接器`call_constructors`调用HWCso全局静态构造thunk；`HWCMediator`构造它时调用`DispDevice::getInstance()`，后者在静态构造上下文里急于构造`DispDevice`，构造器内遇到MTK显示管理器初始化硬依赖不满足，沿调用链最终到libc `abort`，产生SIGABRT/SI_QUEUE。这不是“先有keystore旧数据错→HWC退出”的T137/T138链，也不是OMX seccomp库问题，不是TEEI计数能解释；它是 **vendor HWC本身在进程静态构造阶段的结构性早期初始化失败**。对当前这个Bliss vendor二进制/环境，缺MTK显示服务/设备依赖与静态构造顺序决定它无法像普通服务那样就绪。
- **实际证明的是机器控制流与模块。** PC、符号+偏移、BuildId、帧顺序、DEBUG输出及同轮pid对应均直接来自硬件捕获；不能把它降格成“只是QEMU预测”，也不能升级成拥有源代码逐行执行、某参数准确值或完整错误串。未取得`Abort message: …`纯文本、断言宏文本、源码行号、精确errno或哪一条open/ioctl先返回什么；因此不引用或创造“具体缺失节点报错句”。`DispDevice`对MTK显示管理器的硬依赖由符号/mappings及调用链共同强支持，细粒度错误码待后续可读文本/反汇编验证。

### 5.4 同轮HWC主进程libc fatal行与init收割时间

- T144 partial中id190，内核捕获时间 **20.790483 s**：`slot=-1 kind=log exe=hwc src=writev fd=5 stream=log ret=118 captured=118 len=118 truncated=0`，hex独立解码去头后得到与T140同类但本轮独立pid的原始消息：

```text
Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 118 (android.hardwar), pid 118 (android.hardwar).
```

  探针上下文为tgid303/tid303，payload明确目标是HWC tid118/pid118；与tombstone/符号栈一致但不能把303当HWC目标。该通知在20.790483 s已出现，而init到 **22.946166 s** 才报`Service 'vendor.hwcomposer-2-1' (pid 118) received signal 6`，相差约2.156 s；期间crash_dump另以tgid435写tomb/DEBUG，时间上完全能与init最后收割分离。T140的OMX/HWC `Fatal signal`原文是前一轮独立证据，不是本轮复制；本报告以T144三个harness/槽/pid和指令回溯完成闭环。

## 6. OMX是独立的32位libminijail seccomp解析致命路径

- **独立于HWC的进程/时间。** T144主进程libc通知id189在 **21.355685 s**，`exe=omx`，探针上下文tgid394/tid394，`writev fd5`长度118/118 B，全量文本：

```text
Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 208 (android.hardwar), pid 208 (android.hardwar).
```

  init随后于 **21.914725 s** 报告`Service 'vendor.media.omx' (pid 208) received signal 6`并清理SIGKILL，比HWC init报告22.946166 s早约1.03 s。HWC主进程libc fatal行时间20.790483 s在OMX通知之前已出现，所以仅凭init收割先后不能断言哪个先开始出错；可以确证的是两者有独立进程、独立崩溃回溯与独立库路径，OMX绝不是HWC vendor abort的调用者/首因。
- **原始负载的线程号校勘。** 此前摘要曾把id189的payload写成`tid209`，主线已据原始负载校正HANDOFF与flash-record；本报告独立按原始hex解码为 **`tid 208 … pid 208`**，且init同轮服务pid208一致。报告以实际字节为准，不沿用旧笔误。
- **OMX crash_dump tgid424，独立log slot1的原始回溯。** `tomb-log-preview.txt`解码、本报告对原始hex片段复核的可打印帧：

| 帧 | PC | 模块/符号/BuildId | 含义 |
|---:|---|---|---|
| #00 | `0x000639fa` | `/apex/com.android.runtime/lib/bionic/libc.so` · `abort+138` · BuildId `10d8f635ba6fb14dcf5a2a9df3d5a91e` | libc abort，处于32位OMX域（runtime `lib`而非`lib64`） |
| #01 | `0x00015ba7` | `/apex/com.android.vndk.v33/lib/libminijail.so` · `do_fatal_log+98` · BuildId `9abc52262762989666edd7bdb125296f` | libminijail自身按致命策略记录后走abort |
| #02 | `0x000103b9` | 同libminijail.so · `minijail_parse_seccomp_filters_from_fd+168` · 同BuildId | 失败位置在从文件描述符解析/编译seccomp过滤器 |
| #03 | `0x00002677` | `/vendor/lib/libavservices_minijail.so` · `android::SetUpMinijailList(...)+442` | vendor OMX媒体服务封装在安装minijail seccomp策略列表时进入该解析路径 |

  记录带`DEBUG.signal 6 (SIGABRT), code -1 (SI_QUEUE)`、`DEBUG.backtrace:`，上下文`exe=crash tgid424 tid424 src=writev fd3`，帧的BuildId/模块均来自真实负载。结论：**OMX在建立libminijail/seccomp沙箱时走到libminijail的致命错误分支，由用户态abort抛SIGABRT；不是先被HWC静态构造错误带崩，也不是内核直接发送SIGSYS导致此回溯。** 但纯文本Abort message/具体哪项seccomp规则或policy内容仍未被本次证据取得，不捏造“非法指令在第几条”或策略文本；降级/修复OMX或vold也不会消除HWC首因，不能把两者混成一个崩溃。

## 7. vold仍是更晚的后续异常；T144其余状态与独立回程

- **HWC之后的vold轮次。** T144 init在HWC报告22.946166 s后立即向HWC发SIGKILL，并开始清SurfaceFlinger pid139、zygote pid102等；之后 `Service 'vold' (pid 37) received signal 6` 出现在 **23.207161 s**，23.210537 `init: Service with 'reboot_on_failure' option failed, shutting down system.`，23.217824 `Got shutdown_command 'reboot,vold-failed'`。另有短暂幸存的早期vold探针id191@13.413273为已知generateKey -67文本，不能解释晚期。故vold是更晚触发系统关机原因的异常，不是HWC首因；其独立根因/是否被清理链次生尚未完成。
- **T144原始探针还捕获到一条vold角色libc fatal通知。** 独立hex解码id162：内核时间 **23.046336 s**，`tgid=180 tid=180 slot=-1 kind=log exe=vold src=writev fd=11 stream=log ret/captured=108 truncated=0`，文本为 `libc` 的 `Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 37 (binder:37_2), pid 37 (binder:37_2).`。这比init报告vold pid37 signal6早约0.161 s，是vold主进程确有SIGABRT通知的直接补充；但探针上下文180不是目标pid37，且没有vold真正崩线程栈、Abort message或触发源，所以仍不能把vold定性为独立首因或单纯次生，也不把它作为HWC证据。HANDOFF将vold列为后续未解问题；本报告不夸大该通知为根因已闭合。
- **加密/服务背景仍为正证据。** 本次partial从12.1 s起，幸存可见 `TEEI load requests=22 failed=21`@13.549356 s 仍是原缺口；`T97 de-read ... encrypted=1 ... pre=ready io=none`@14.413055 s、`init_user0` pid88@ **14.544540 s exited with status 0**，T135K新key/复用及Keymaster成功返回仍延续；不能因TEEI计数仍在就把本轮崩溃归TEEI。keystore2（pid52）在 **23.397340 s** 关机清理时才收到init SIGTERM，之前未见其早崩，说明重启后fresh RAM数据域与加密user0初始化路径再次可用；仍未解锁、未修复持久FBE、未到桌面。T144幸存文本未显示`Version mismatch`，但partial非全帧，阴性不单独作证明。
- **回程与恢复。** 用户态关机后仍有较晚的vdc abort_fuse清理失败（约23.797404 DEAD_OBJECT、23.801657 exit25），它们是关机次生现象。独立T133内核计时器最终 `<0>[   68.581914] T133: KERNEL_RETURN timeout_ms=60000`，与声明名义60 s一致；`automatic_recovery`记 `adb_seen_in_recovery_after_run=true`、`ro.bootmode=recovery`、电量93。随后主代理独立ADB核验并另行执行回滚，整文件与本轮写前备份逐字节一致、哈希 `a5b482…07cc2`，暂存移除、DAND144 marker已消耗保留；保护分区摘要一致。**自动的是内核回recovery，不是内核恢复boot；回滚是另行记录的恢复。** 所有T141–T144回到基线/新marker不可复用，原T139/T140报告未修改、未发布其raw。

## 8. 结论边界、工程下一步与授权门

1. **已钉死的是首因控制流位置，不是全部源码细节。** HWC在静态构造的`DispDevice`初始化路径主动abort，指向vendor `hwcomposer.mt6765.so`对MTK显示管理器的硬依赖；原始PC、符号、BuildId、线程身份是本轮核心证据。继续声称“某具体errno/节点打开失败/ABORT宏原文”需要额外Abort message或反汇编，当前明确未取，不猜。OMX是独立libminijail seccomp解析fatal，OMX/vold后修不会使vendor HWC的静态初始化自动跳过坏依赖。
2. **从根因到可操作桌面仍有工程距离。** 现已证明单纯继续保留vendor HWC等待它“晚些启动”不能绕过其静态构造早abort；必须处理这条硬依赖。HANDOFF第7节列出的候选方向是：为当前Android图形栈做mainline ABI的composer/软件CPU渲染或allocator替代；或推进MTK DRM/DSI真实面板上电、正确FDT/驱动路径使显示管理器真正可用。它们是后续工程/授权工作，不是本报告已实现或保证成功；OMX seccomp策略或vold降级可独立做，但单独不足以点亮桌面。
3. **观测还需提高上限。** 本轮虽证实v6两tomb槽/独立log槽有效，每次仍需完整前缀/预算更大且可靠传输；T144只取得有界protobuf、首非崩线程及真实栈关键帧，Abort纯文本/更多线程未完整。下一步若重取纯文本，需在独立tomb槽/更高raw上限与完整可验证上行下保留未截断tombstone，且不能牺牲有界/无泄露原则。旧串口帧再坏已连续三轮（T139/T140/T144）限制取证，不能凭host退出0继续误认完整。
4. **重新上机必须新授权。** DAND141–144、已消耗marker、nonce、本轮与中间轮原始私有负载不可复用。任何T145+硬件尝试需用户新的明确授权、新协议/身份与全新一次性独占marker，继续保留只读origin、写前备份/回读、独立timer自动回recovery与精确回滚，不因有一轮硬件回溯就跳过自动回程证明。本报告是脱敏技术记录，不授予修改手机/FBE/策略的权限。

## 9. 验收表

| 断言 | 证据 | 结论 |
|---|---|---|
| T141–T144新身份逐轮消耗且均自动回recovery/回滚基线 | HANDOFF第7节；T144独立T133/trace/回滚镜像 | **成立**；T144新DAND144，返回battery93、回读逐字节等于`a5b482…07cc2`；marker内容不公开、不复用 |
| T144实跑的是T142L v6最终内核实证 | kernel_gz哈希独立等于实际Image.gz，`kernel_note #142`；raw探针标签为继承`T141L` | **成立**；工具谱系/构建号/轮次身份不混淆；QEMU PASS仅离线背景 |
| v6两tomb槽与独立log槽真机修复成功 | partial完整探针头部与解码；tgid424→tomb0/log1，tgid435→tomb1/log3 | **成立**；两crash_dump不同槽分别保留前缀与真实回溯；每次原生写前缀有界，不是完整tombstone |
| HWC身份为vendor pid/tid118、uid1000、hal_graphics_composer_default | 实际protobuf前缀字段/首个非崩线程、命令/SELinux、主进程libc行、init | **成立**；首个序列化vndbinder线程178不是崩线程 |
| HWC真实崩线程栈指向静态构造DispDevice早初始化 | fd3 DEBUG log slot3原始#00–#05、PC、符号、BuildId；映射含vendor HWC与`/dev/mtk_disp_mgr` | **成立**：libc abort←DispDevice ctor←getInstance←HWCMediator ctor←global static init←linker call_constructors；首因在vendor HWC硬依赖，不是TEEI/OMX/vold/仅gralloc |
| 已取得具体Abort message纯文本/errno/完整tombstone | 文本未取；每write最多2048 B前缀；#05截断等 | **未成立**；不编造报错句/源码细节/所有线程，完整栈证据限DEBUG已捕帧 |
| OMX是独立32位libminijail seccomp解析fatal | 主进程libc通知id189及tgid424 fd3真实帧#00–#03 | **成立**：各自独立故障；原始解码为tid208/pid208（旧摘要tid209笔误已由主线校正）；具体policy错误未取 |
| vold是HWC同首因或已完全定位 | vold更晚23.207161收割；另id162vold libc通知无栈 | **未证**；vold单独后续/可能次生，触发vold-failed但根因未闭合 |
| 已修复FBE/降级全部阻断/到桌面 | 只有隔离取证；HANDOFF仍标未到桌面 | **未成立**；fresh初始化正证据不等于可用Android桌面 |
| 上行完整可验证CRC | raw393380B，392553/393064 hex，奇513、净缺256B，partial启发式，旧host退出0 | **不成立**；所有证据仅partial中合法解码正记录，原CRC未验，不将缺行当阴性 |

**最终结论：** T144把HWC崩溃从“init收到signal6/用户态通知”的证据层推进到**真实崩线程的机器回溯与模块BuildId**：vendor HWC在全局静态构造阶段过早执行DispDevice初始化，因MTK显示管理器硬依赖失败而走到libc abort。OMX是独立的libminijail seccomp解析fatal，vold仍更晚且未完成归因。手机已恢复基线recovery，DAND141–144全部耗用；下一步如需硬件/工程变更须新授权、新身份、新marker，并以完整可靠的取证和针对性图形栈方案继续，不能把本轮确证的首因位置夸大成已修复或已到达桌面。
