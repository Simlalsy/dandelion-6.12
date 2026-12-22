# T138 真机工程报告：#138 完整上行确认 /dev/null 修复，但 keystore2 仍收 SIGABRT，未取得 panic 文本

**记录日期：** 2026-12-22（UTC+8）。**性质：** 经记录为 `authorized_by_user=true` 的独立一轮 T138 真机诊断运行及其只读离线核对；**仅用于观测、有限修复与回程取证，不是 FBE 修复、不是解锁、不是到达桌面，也不是新的真机授权**。**结论：** 最终 `#138` 内核、新 `DAND138SIGKEY`/`T138` 身份、私有 `/dev` 节点权限修复与 `T138W` 观测探针真实上机。主机收到 **294170 B 完整 ASCII 上行**，574 条数据行全部合法并严格解出 **146768 B**；头尾声明长度与 CRC 原始寄存器 `0x577c0992` 独立复算一致，无丢行、无坏块。真机 `DEVSTAT` 证明本次私有 `/dev/null` 已为 `020666 root:root 1:3 ok=1`，`/dev/null` 的权限次生故障条件已消除；但 `T136 sig` 仍直接记录两条已交付 `SIGABRT`，init 随后报告 `keystore2` **received signal 6**，vold 仍以明文版本字节 `0x91` 报 `Version mismatch` 并使 `init_user0` 退 25。`T138W` 文本探针 **0 条**，本轮**没有取得 panic 文本**；T117 退出/栈记录 **0 条**，但不能把它与此前损坏的 T137 捕获直接比较成“消失”或已证修复。内核定时器在 27.618120 s 独立触发回程，主机侧见设备自动回 recovery；随后按记录显式回滚，回读与写前 `#118` 备份逐字节相同。原始日志全文、串口原文、镜像、ELF、ramdisk、密钥/描述符及 marker 内容均保持私有，只在本报告摘录脱敏事件行与哈希。

## English abstract

T138 is an authorized one-shot hardware run combining the final `#138` kernel (6.12.97) with a new `DAND138SIGKEY`/`T138` USB identity, a permission fix for private initramfs `/dev` nodes, and the bounded `T138W` fd2 diagnostic-text probe. The host captured 294170 ASCII bytes: two inherited `T134 LOG_BEGIN/END` headers plus 574 valid lowercase-hex lines carrying 146768 payload bytes. The declared CRC register `577c0992` equals the independently recomputed raw CRC; its bitwise complement is the standard CRC-32 `a883f66d`, and the decoded SHA-256 is `fffe3036…8cea8feb`. Five `DEVSTAT` records show the fix worked on the real device: `/dev/null` and four other privately created nodes are character devices with mode `020666`, uid/gid 0, and the expected device numbers (`/dev/null` is 1:3), with `chmod=0 stat=0 ok=1`. Nevertheless the T136 observer again recorded two user-handler deliveries of `signo=6`, `code=-1` (`SI_QUEUE`), sender field 51, on tids 259 and 243 of tgid 224; init later reported service `keystore2` (pid 51) received signal 6. `T138W` produced zero records, so this run yielded no panic text. Its absence is not proof that no panic write occurred: the probe observes only successful `ksys_write` to fd 2 by an executable whose current basename is exactly `keystore2`. No T117 exit records appeared in this complete frame; that cannot be equated with disappearance relative to T137's damaged capture. `T135K` still emitted 70 visible events: two newly allocated kernel master-key objects tagged 2 and 3, all 64 budgeted `use` records on tag 2; tag 3 use is neither observed nor excluded, and material freshness/mapping remains unproven. CTS-CE and XTS-fallback implementation selections again appear, and vold still reports `Version mismatch, expected 1 got 0x91`, status 25. The built-in 20 s kernel timer actually returned at 27.618120 s; a separately recorded `adb push`/`dd` rollback then restored the exact 64 MiB pre-write backup. The device is back on the #118 baseline; FBE is not fixed and no desktop was reached.

## 1. 工程目标与此前问题的衔接

- **T137 留下的待查项。** [T137 报告](66-t137-hardware-sigabrt-and-key-events.md)在真实硬件的未损坏完整行中直接看到两条已交付 `SIGABRT`、约 1 ms 后的 T117 `exit status=1` 和 `linker64` 五帧；该次上行本身损坏/缺 256 B，不能当完整帧，也没有取得 Rust/Keystore panic 文本。Bliss 候选解释把 T117 五帧对应到 linker 致命信号处理伪线程打开 `/dev/null` 失败后的后备退出，但那是高置信候选，不是现机逐字节或文本认证。
- **T138 的两个工程增量。** ① 在隔离派生的 initramfs/supervisor 中，只对本次 `mknodat` 自己成功创建的私有 `/dev` 节点显式 `fchmodat(...,0666)`，再用真实 `statx` 检查类型、权限、属主与设备号；不改全局 umask、SELinux、用户数据或 COW/只读边界。② 在 T136 基线上加入一个仅观测的 `T138W` 探针：只在真实 `ksys_write()` 返回后、仅对实际可执行文件当前 basename 精确为 `keystore2` 的**成功 fd2 写入**，按独立预算（最多 16 条、原始总量 2048 B、每条最多 256 B）将用户数据前段编码为内核生成的纯小写十六进制文本并输出；不输出原始格式串/控制字符，不改写返回值或写路径。这两项均在离线 QEMU 合成环境有构建/功能验证；**QEMU PASS 只证明候选实现可工作，不是真机真进程必然走到相应路径的证明。**
- **本轮的证伪目标。** 真机是否如修复设计所示得到正确权限的 `/dev/null`？在仍发生致命信号时，真实 `keystore2` 是否会沿 `write(2)`→fd2 输出可被 `T138W` 捕获的 panic 文本？原生 `T134` 帧是否可改进为长度/CRC 可独立验证的完整交付？这些目标与“修好 FBE/启动到桌面”严格分开。

## 2. 最终身份、内核与构建产物

- **T138 是新运行身份，不是把旧 T137 结果改名。** 实际真机启动 banner：`Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) ... #138 SMP PREEMPT Tue Dec 22 22:51:56 CST 2026`。最终硬件 init 的实际 ELF 字符串包含 `DAND138SIGKEY`、`T138 Signal Key Probe`、`/usb_gadget/t138`、`T138 READY `、`T138 GO `、`T138 ACCEPT `、`T138 RECOVER ` 与 `T138: DEVSTAT `，不含 `DAND137SIGKEY`/`T137 READY `；内核对信号探针的输出标签仍为继承的 `T136 sig`，对密钥探针仍为 `T135K`，上行帧头仍写 `T134 LOG_BEGIN/END`。这些是继承的代码/协议命名，不改变本轮身份与内核版本。
- **实际产物（只核对哈希，不发布二进制）。**

| 产物（私有证据） | 字节数 | SHA-256 |
|---|---:|---|
| 最终 `#138` 内核 `Image.gz` | 11,577,746 | `eaef547f033192359d01b1c1c8165ccb9d8fef4cc0e7a4110f08998be91d0fd2` |
| 最终硬件 init ELF `t138hw-init` | 79,352 | `6140705847346dee1396fdf33b37f1b402a998c14a73be5a2f1a263d4730422e` |
| 最终硬件 ramdisk `t138hw-ramdisk.cpio.gz` | 32,452 | `33852347fe6931651e801bd422d65e17378ffdd46eb87d14524c3a28dd6d3107` |
| 待写短 boot 候选 `t138-stderr-panic-boot.img`（仅前缀载荷） | 11,743,232 | `75b78aaefa6e5ecb9c35cf42945d50373d98ccd2a481db811ef59e6211523c2e` |

- **打包核验来源。** `pack_t138.py` 与 `pack-verified.json` 实际位于构建输出 `F:\dandelion-6.12\out\t138-stderr-panic\`（而不是 `t138-device` 目录）；清单生成于上机前（文件时间 23:09:01，`hardware_tested:false`、`protocol:T138`、`serial:DAND138SIGKEY`），随后真机记录与回读给出最终结果。清单的 `tail_matches_before:false` 是脚本对 11.7 MB 短候选自身空尾段与 64 MiB 备份尾段的单侧比较；最终短候选与真实写前备份组合的预测整分区哈希为 `1bacce23…f62f0`，真机回读及本报告独立字节比较均一致（见第 4 节）。本报告未改这些构建、修复或上机脚本，也未修改先前 66 号报告。

## 3. 授权、新一次性 marker 与单次握手

- **授权与持久消费。** `flash-record.json` 记 `authorized_by_user=true`、`round=T138`。主机只使用新 T138 专用一次性 marker（`t138-host` 下，区别于已消耗的 T137 marker）：运行前不存在，独占新建并写穿落盘于 UTC 15:11:12（本地 23:11:12），**`marker_committed` 早于 `go_sent_once`**；现仍存在且属已消耗保留状态。其字节内容、哈希及私有串口脚本全文不进入本报告或 Git，永不复用。
- **主机实际枚举与握手。** 2026-12-22 本地 23:11:12，主机枚举到目标复合设备的 `USB\VID_1D6B&PID_0104&MI_00\7&16f901dd&0&0000`，解析为 **COM16**；同一次会话校验 `T138 READY <32hex nonce>`、再次核对身份/端口，随后发送唯一一次 `T138 GO <nonce>` 并收到精确匹配的 `T138 ACCEPT <nonce>`。主机 stdout 为 `T138: accepted; consumed.`，配对退出码 0；stderr 为空。

| 主机本地时间（UTC+8，自跟踪 UTC 换算/取毫秒） | 事件 | 次数/结果 |
|---|---|---:|
| 23:10:45.768 | `session_start`，主机开始等待新设备 | 1 |
| 23:10:59.574 | 单次重启触发（`reboot_sent_local`；`single_reboot=true`、`marker_existed_before=false`） | 1 |
| 23:11:12.369 / .390 | 解析到 COM16；打开端口 | 各 1 |
| 23:11:12.416 / .460 | 收到合法 `T138 READY` 挑战；同一身份复核通过 | 各 1 |
| 23:11:12.491 / .502 | 新 marker 独占持久落盘；发送一次 `T138 GO` | 各 1 |
| 23:11:12.535 | 收到匹配的 `T138 ACCEPT` | 1 |
| 23:11:33.928 / .929 | 上行捕获完成：`bytes=294170 complete=True elapsed_ms=21379`；读到结束标记 | 各 1 |

上述关键事件在 `host-trace.log` 中均恰一次；未见第二次 `GO`、`ACCEPT` 重放或 `RECOVER` 命令。主机“complete”由随后的独立解码与 CRC 复算确证，而不是仅凭结束标记。

## 4. 仅写 boot 前缀、完整回读与显式回滚

- **写入范围。** 阶段载荷只写 `boot` 分区前缀：`remote_prefix_blocks=5734`、`block_bytes=2048`，即 11,743,232 B；64 MiB（67,108,864 B）整分区剩余 55,365,632 B 保持写前备份。保护分区 `recovery` 与 `vbmeta` 在写入前、回滚后的记录摘要一致：`recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606`。
- **实际文件哈希与逐字节比较（本次只读重算）。** 真实写后回读整分区哈希等于“短阶段映像前缀＋写前备份尾段”的预测值；回读前缀与实际打包候选逐字节相等，尾段与实际写前备份逐字节相等。回滚回读文件则与写前 64 MiB 备份完全相等。

| 实际对象 | 大小（字节） | SHA-256 | 独立核验 |
|---|---:|---|---|
| 写前 64 MiB boot 备份 `pre-t138-boot.img` / #118 基线 | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | 与 #118 基线摘要一致 |
| 写后运行态回读 `post-write-t138-readback.img` | 67,108,864 | `1bacce23dfe476ef0550c16aa1edbe43a2b041c0637b915f4bbfea91006862f0` | 前缀哈希 `75b78aae…523c2e` 等于阶段映像；尾段等于备份 |
| 显式回滚后回读 `rollback-readback.img` | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` | 与写前备份逐字节相等；整分区恢复 |

- **回滚是另行记录的显式恢复，不应写成自动回滚。** 自动部分仅是内核/设备在计时器到期后回到 recovery。随后 `flash-record.json`/`rollback-record.json` 记录本地 23:13:20：移交的主机回滚流程 `adb push` 精确写前备份到临时 `/tmp/t138-restore-boot.img`，再 `dd bs=4096 conv=fsync` 写回 `/dev/block/by-name/boot`，主机回滚回读 67,108,864 B；字段 `exact_backup_match=true`、`staging_removed_on_phone=true`，设备状态 `ro.bootmode=recovery`、`ro.product.device=dandelion`、电量 93。本报告仅只读核对移交文件与记录，没有自行 ADB、复位或刷写。

## 5. 上行完整性独立复算：完整、无丢包、CRC 通过

| 检查项 | 本次结果 |
|---|---|
| 私有 ASCII 捕获 | **294,170 B**，纯 ASCII、仅 LF 分行；576 个非空记录（末尾 LF），无 NUL 字节 |
| 帧界 | 首行 `T134 LOG_BEGIN 146768 577c0992`，末行 `T134 LOG_END 146768 577c0992`；标签是继承命名 |
| 十六进制数据行 | **574 条**：573 条×512 字符（各 256 B）＋1 条×160 字符（80 B 尾块）；**共 293,536 个十六进制字符**，全部为小写合法 hex、无奇数行、无错误字符 |
| 独立解码 | 573×256＋80 = **146,768 B**，与 BEGIN/END 声明及主机字节计数完全相符；无丢行/截断/字符修复，`nul_bytes=0` |
| CRC-32 | 内核 `crc32_le(~0, payload, len)` 的原始寄存器复算为 **`0x577c0992`**，等于首尾声明；按位取反 `~0x577c0992 = 0xa883f66d`，等于独立 `zlib.crc32` 标准最终值；全帧通过 |
| 解码载荷 SHA-256 | **`fffe3036adb34ee6fcf859849beb9d8f0b34e48cc50e3b808fdad1484cea8feb`**；对应 146,768 B 解码日志（1,658 条非空行；其中 `vold` 行含一个原生非 ASCII 字节 `0x91`，不影响原始 ASCII 传输/解码） |

因此 T138 真机证据是**长度、字符集、块边界、CRC 与摘要均可独立认证的完整一帧**，与 T137 的损坏捕获性质不同。原始 294170 B 仅私有保留，本报告只摘录脱敏行与摘要。完整帧解决的是“传输/取证是否完整”；它不等于完整 printk 环形缓冲、全部用户态日志或完整系统行为，也不使缺失探针路径自动出现记录。

## 6. 真机运行观测与解释边界

### 6.1 `/dev/null` 权限修复在真机成立（仅消除次生故障条件）

以下五条均是本次真实启动的内核上行原文（优先级、时间与字段保持原样）：

```text
<13>[    6.298227] T138: DEVSTAT null=/dev/null chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:3 ok=1
<13>[    6.299371] T138: DEVSTAT random=/dev/random chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:8 ok=1
<13>[    6.300551] T138: DEVSTAT urandom=/dev/urandom chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:9 ok=1
<13>[    6.301753] T138: DEVSTAT kmsg=/dev/kmsg chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:11 ok=1
<13>[    6.304746] T138: DEVSTAT ptmx=/dev/ptmx chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=5:2 ok=1
```

- `chmod=0`、`stat=0` 是真实系统调用返回；`mode=020666` 是 `S_IFCHR(020000)|0666` 的完整八进制模式，`uid/gid=0`、`rdev` 均来自实际 `statx`。`ok=1` 仅在调用成功、掩码、类型/权限、属主和设备号同时满足时为 1。故本次 `/dev/null` 是 root:root、0666、主次设备号 1:3 的字符设备，修复目标在真机达到。
- 后续 `T61E: DEV umount=0 mount=0 null=0 zero=-1 random=0 urandom=0 kmsg=0`、`T61Q: ZERO owner=ueventd mknod=skipped`、`T61L: DEVPTY mount=0 ptmx=0 open=11` 与 QEMU 派生行为一致；`zero=-1` 是保留 ueventd 属主的预期跳过，无 `DEVSTAT zero=`，未越界篡改该节点。修复仅作用于该 init 成功 `mknodat` 的私有节点，不改全局 umask/策略，也不触碰 FBE、真实密钥或数据。
- **边界：它只消除 `/dev/null` 权限异常这一条次生故障条件。** 此前 T134/T137 的候选链包含 linker 致命处理伪线程打开 `/dev/null` 失败；本轮权限条件已修正，但 keystore2 的致命 `SIGABRT`、vold 版本错字节和 `init_user0` 失败均未因此消失。不能把节点权限正确扩大成“keystore2 已修复”“FBE 已修复”或“所有 debuggerd 流程一定成功”。

### 6.2 两条 SIGABRT 仍在，init 报告服务收到 signal 6

未损坏完整帧中的直接原文：

```text
<5>[   10.379878] T136 sig id=191 tgid=224 tid=259 signo=6 code=-1 sender=51 handler=user
<5>[   10.379926] T136 sig id=190 tgid=224 tid=243 signo=6 code=-1 sender=51 handler=user
<14>[   10.568179] init: Service 'keystore2' (pid 51) received signal 6
<11>[   10.568362] vold: keystore2 Communication with Keystore earlyBootEnded failed error: -129
```

- 两条 `T136 sig` 是最终内核的信号探针真实硬件记录：`signo=6` 为 `SIGABRT`，`code=-1` 为 `SI_QUEUE` 排队信号，发送者字段 `sender=51`，已选用户 handler 交付路径 `handler=user`；它们分别发给 `tgid=224` 下的 `tid=259`、`tid=243`，探针开机内事件 id 191、190。与 T137 的两次记录相比，字段类别相同，但 PID/TID 数值和时间不同（T137 为 tgid225/tid261、242 于 10.146 s）；这些是每次启动内核对象编号，不能据此断定相同用户进程身份或完全相同的调用者，需结合命名空间与源码离线解析，**待离线复核**。
- init 随后在 10.568179 s 明确报告 `keystore2 (pid 51) received signal 6`；同一时段 vold 报告与 Keystore 通信失败 `-129`，init 发 SIGKILL 清理 cgroup。这里不再出现 T137 的 `Service 'keystore2' (pid 51) exited with status 1`。这至少直接确认本轮服务是被信号 6 终止，而不是仅从 T136 两条交付记录猜测；它仍不是 panic 文本，也不证明两条记录中哪一条、由谁发出或具体致命代码点。
- **T117 零条。** 完整解码帧中 `T117 exit`、`T117 site` 均未出现。它可能与 `/dev/null` 修复后不再走先前候选后备退出相容，但**不能直接写成“T117 消失了/修复了 T117 退出”**：T137 原始上行是损坏的、两次独立启动条件不同、探针是否覆盖所有退出形态也未由本帧认证；只是 T138 这帧内未记录到该事件，因果与跨轮可比性**待离线复核**。
- **`sender=51`/线程角色边界不变。** `sender` 是 T136 观测到的信号发送者字段，不是发送调用栈、权限凭证或意图证明；`pid 51`（init 日志）、`tgid=224`/tids（内核探针）与退出线程的角色不可未经命名空间审计直接等同。现有数据没有说明 tid259、243 谁先触发、是否均为外部/自身排队、handler 是否负责终止或另有信号。不能将 TEEI、vold 或某些线程指名为已证发送者。

### 6.3 `T138W` 零条：未取得 panic 文本，不等于没有致命错误

- 在完整 146768 B 解码载荷中，`T138W id=` 与 `T138W ... copy_fault` 均 **0 条**；与此同时两条 `SIGABRT` 与 init 的 signal 6 明确存在。故可写的事实是“**本轮没有观察到 `T138W` 文本通道记录，未取得 Rust/Keystore panic 文本**”，不能写“探针不工作”（既有 `panic-write-probe` 报告记录的真实构建与 QEMU 合成验证支持探针代码可工作）或“没有发生 panic/abort”。
- **零记录的可证伪含义。** `T138W` 仅在真实 `ksys_write(fd=2,...)` 成功返回且实际 exe basename 精确为 `keystore2` 时采样；不覆盖 `writev(2)`、`pwrite(2)`、`sendfile`、其它内核/用户态 stderr 通道、fd 已关闭或重定向、自定义 panic hook，或由非 `keystore2` 可执行体的转储代理输出。故零条可能表示真实致命路径没有向 fd2 写出明文、写的是其它 fd/接口，或文本在其它层被消费；哪一个成立**待离线复核**，不得用探针零条削弱已观测的 SIGABRT/status 事实。探针也不读取密钥、策略或内存转储。
- **没有把相邻内核栈冒充 panic 文本。** 约 11.1 s 的十二条 `init: #00…#11` 用户态栈、`init: InitFatalReboot: signal 6` 与 `Reboot ending, jumping to kernel` 是 init 因后续 `vdc` 失败/无法写 `para` 而走自身的 abort/restart 记录（与 T137 同类），不是 keystore2 的 Rust panic 栈；原生日志中无 `Kernel panic`/`Oops` 字样，但确实有一次 GIC 告警及上述 init 栈，不能概括成“全日志无任何 warning/trace”。

### 6.4 TEEI、实现选择与 vold 版本不符：仍存在，因果未定

- **TEEI 状态。** 实际记录 `9.986220 TEEI_BOOT_OK`、`10.345333 TEEI load requests=22 failed=21`，期间反复出现 `load ... stage=open rc=-5 gp=... origin=3 source=reply` 及 slot22 linked rc=0 等状态。计数显示本轮 TEEI/TA 加载异常仍存在；但本帧所见的 TEEI 观测只给状态/计数，没有把某个 TEEI 返回与 SIGABRT 的发送调用链绑定，不能用时间相邻或两次运行均有异常就写“TEEI 已证导致 keystore2 abort”。该因果仍**待离线复核**。
- **另有一个真实内核告警须保留。** 约 `10.340382` 起有 `------------[ cut here ]------------`、`Unexpected interrupt (irqnr 154)`、`WARNING: CPU: 0 PID: 0 at drivers/irqchip/irq-gic-v3.c:832 gic_handle_irq+0x9c/0x110` 及对应 Call trace，结束于 `10.365555`；它与 TEEI slot22/后续计数在打印上交错。报告只确认告警存在，不把它解释为已证根因或无害噪声；与 TEEI、SIGABRT 的关系**待离线复核**。
- **fscrypt 实现选择原文。** `<6>[10.219454] fscrypt: AES-256-CBC-CTS using implementation "cts-cbc-aes-ce"`；`<6>[10.240543] fscrypt: AES-256-XTS using blk-crypto-fallback`。这证明本轮启动中 fscrypt 选择了这两条实现路径；不证明它们产生错字节、不证明某次失败读取用了 fallback、更不证明 TEEI 或密钥材料是根因。XTS 无认证，错字节归因仍需受控证据。
- **vold/FBE 失败未变。** 原始解码载荷在该处确为一个不可打印字节 `0x91`；下述代码块用 `0x91` 表示该原始字节，并不是声称日志原文字面为四个 ASCII 字符：

```text
<5>[   11.093471] T97: de-read size=one result=one encrypted=1 first=address layer=block format=v1-4k pre=absent io=ctx-noprofile-ok
<11>[   11.095120] vold: Version mismatch, expected 1 got 0x91
<11>[   11.096059] vdc: Command: cryptfs init_user0 Failed: Status(-8, EX_SERVICE_SPECIFIC): '0: '
<14>[   11.099989] init: Service 'exec 10 (/system/bin/vdc --wait cryptfs init_user0)' (pid 92) exited with status 25 waiting took 0.041000 seconds
<11>[   11.104849] init: Exec service failed, status 25: Rebooting into recovery, reason: init_user0_failed
```

  明文版本比较期望 ASCII `1` 仍得到单个字节 `0x91`，`init_user0` 退 25 并触发 init 的失败/恢复路径。故本轮**没有修复 FBE、没有解锁、没有到达桌面**；修复的节点权限没有改变这一用户 0 加密初始化直接阻断。

## 7. T135K 70 条密钥元数据事件：统计、原文与边界

完整帧内可见 70 条 `T135K` 记录，覆盖 `10.213862–10.685215 s`；全部属于解码后完整连续载荷，无缺块。

| 类别 | 条数 | 观测字段 |
|---|---:|---|
| `key_add_call` | 2 | 均 `caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0` |
| `key_new` | 2 | 一条 `tag=2`、一条 `tag=3`；均 `caller=other spec_type=1 hwwrapped=0 size=64` |
| `key_add_rc` | 2 | 均 `caller=other rc=0` |
| `use` | 64 | 全部 `tag=2 hwwrapped=0 size=64 policy_v=0`；`caller=init` 52 条、`caller=other` 12 条 |
| **合计** | **70** | 带 `tag=` 字段的记录：`tag=2` **65 条**（1 条 `key_new`＋64 条 `use`），`tag=3` **1 条**（仅 `key_new`）；另 4 条 add 调用/返回无 tag。未观察到 `key_reuse`/`key_write` 等其它 `T135K` 行 |

关键原文（按打印顺序；其余 `use` 行仅时间戳/调用者白名单变化，字段相同）：

```text
<6>[   10.213862] T135K key_add_call caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0
<6>[   10.215001] T135K key_new tag=2 caller=other spec_type=1 hwwrapped=0 size=64
<6>[   10.216496] T135K key_add_rc caller=other rc=0
<6>[   10.219631] T135K key_add_call caller=other spec_type=1 hwwrapped=0 size=64 from_keyring=0
<6>[   10.220350] T135K use caller=other tag=2 hwwrapped=0 size=64 policy_v=0
<6>[   10.221393] T135K key_new tag=3 caller=other spec_type=1 hwwrapped=0 size=64
<6>[   10.223207] T135K key_add_rc caller=other rc=0
...
<6>[   10.685215] T135K use caller=init tag=2 hwwrapped=0 size=64 policy_v=0
```

- **两个新内核对象，非材料新鲜度证明。** `key_new tag=2/3` 只说明本轮开机内核分别新建并编号了两个 master-key 对象，随后 `rc=0` 添加成功；`tag` 是 boot-local 观测序号，不是从真实密钥派生。不能推出底层材料是新生成/轮换、两个对象材料相同或不同、对应哪把持久密钥/keyring/分区，或与 T137 对象同一。`hwwrapped=0`、`size=64`、`spec_type=1`、`from_keyring=0` 只是所记录字段/类别；材料来源与映射**待离线复核**，不得靠泄露真实 key bytes 来补证。
- **预算耗尽的 `use` 分布。** `use` 仅在 per-inode 建钥成功时记录，非每次文件读取，不直接绑定 version；独立预算 64 条。本轮64条全部指向 `tag=2`，首条 `10.220350`、末条 `10.685215`，达到预算上限后不再记录。故没有任何 `use tag=3` **不能推断 tag3 没被使用**，也不能据 `tag=2` 的64次推断业务读了多少文件或把标签直接对应到 vold/Keystore 的某个操作。时间上16条 use 早于首条 T136 信号、48条在其后；18条早于 init 报收到 signal 6、46条在其后，说明这些记录可能继续来自其它上下文，不能全部归因于存活 keystore2 的业务或因故障停止。
- **与 T137 数字的核对。** 对 T137 既有原始捕获可解码的70条用同一“记录含 `tag=` 字段”口径独立重算，同样是 `tag=2` **65**、`tag=3` **1**（64 条 use 全 tag2；两条 key_new 各 tag2/tag3；四条 add 无 tag），**不是66**；其 caller 分为 init54/other10，T138 为 init52/other12。66 号报告未写“tag2=66”，无需改写。两次运行帧完整性、时间和预算填充不同，不能仅凭分布近似/差异宣称密钥材料或故障消失。

## 8. 自动回程时间线、恢复与剩余问题

| 时钟/来源 | 事件 |
|---|---|
| 内核单调秒 6.293361–6.295112 | `T133: KERNEL_RETURN armed timeout_ms=20000`；`KERNEL_TIMER arm_ret=0 budget_ms=20000`；`ARMED child=135 ... grace_ms=1000`；`REAL_INIT_START pid=1`；随后6.298227起五条 `T138: DEVSTAT` |
| 9.986220–10.685215 | `TEEI_BOOT_OK`；fscrypt CTS-CE与XTS fallback选择；70条T135K；TEEI加载计数与GIC WARNING；两条T136已交付SIGABRT于10.379878/.926 |
| 10.568179–10.568362 | init 报 keystore2 received signal6；vold earlyBootEnded通信失败 -129 |
| 11.093471–11.104849 | vold version mismatch got `0x91`；init_user0 status25、init_user0_failed；随后约11.1–11.2 s 为 init 的自身 abort/重启记录，内核日志仍有后半段，非设备停在此处 |
| **内核 27.618120 s** | 最后一条 `<0>[27.618120] T133: KERNEL_RETURN timeout_ms=20000`；距布防约 **21.325 s**，比名义20 s晚约1.325 s。是内核定时器回程，不依赖 init 用户态重启尝试成功 |
| 主机本地23:11:33.928 | 读到完整上行结束；`complete=True/end_seen=True`。与主机23:11:12.502发GO相差约21.426 s，量级与内核计时一致（墙钟与内核秒分开记账） |
| 回程后设备记录 | `automatic_recovery.adb_seen_in_recovery_after_run=true`、`bootmode=recovery`、`battery=93`；说明自动回程确实到 recovery，但不到 Android 用户空间/桌面 |
| 本地23:13:20（显式回滚记录） | 经记录的 `adb push`精确备份→`/tmp/t138-restore-boot.img`→`dd bs=4096 conv=fsync`写回boot；回读 SHA-256 `a5b482…07cc2` 与写前备份完全相同，暂存件移除，recovery/vbmeta不变 |

- **口径总结。** T138 的工程价值是三项“可确证”：完整认证的真机上行为后续归因提供可靠数据底座；私有节点权限修复在真机确认有效；在真实致命信号仍发生时得到可靠时序。它**不是**原发 SIGABRT/FBE 已修复的证明，也不提供 panic 文本。`T138W` 0条、T117记录0条都不能写成全局不存在对应事件；尤其 T117 与此前损坏的 T137 capture 不可作简单“有/无”的因果对照。剩余工作应从这些边界出发：离线核对探针/命名空间与候选调用链，解释 DEVSTAT 正常后 T117 未出现和 fatal signal6 的实际终止形态；若要捕获 panic 文本，另行授权评估真实的其它 stderr 写路径或只读崩溃转储元数据，而非声称现有 `ksys_write/fd2` 探针覆盖所有 panic；若要判定 tag3 使用/密钥材料来源，需要独立、非泄密的受控诊断与材料映射证据。任何后续真机步骤仍须新授权、新一次性身份、新耐久 marker，旧 marker（包括本轮 T138）永久保留、绝不重用；继续保持原策略/enforcing、COW、物理存储只读边界，并为实测约27.6 s回程留足余量。本报告只提交 Markdown 文本，不提交任何 raw/log/image/ELF/ramdisk/marker。
