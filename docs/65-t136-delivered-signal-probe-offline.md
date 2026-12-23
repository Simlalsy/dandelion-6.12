# T136 已交付信号来源探针：最终离线候选在合成 QEMU 验证，尚未上真机

**记录日期：** 2026-12-22（UTC+8）。**性质：** T136 仅是**离线只读信号诊断内核候选**，未刷机、未获新真机授权或试验，**不修 FBE、未解锁、不是桌面**。手机仍保留 #118 纯 RAM 显示基线（SHA-256 `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`）与原 recovery，电量 93%；已消耗 marker 永不复用。本页仅提炼安全摘要：镜像、`vmlinux`、测试配置、原始串口、提取件、设备数据及私有草稿均不提交。

## English abstract

T136 is an offline-only diagnostic kernel candidate that observes non-secret metadata when the kernel has selected a user-mode signal handler for the executable whose current basename is exactly `keystore2`. It does not alter signal semantics, keys, policy, COW, timing or uplink. The final #136 build passed a synthetic pure-RAM QEMU TCG matrix: an executable `/keystore2` logged SIGABRT, a synchronous invalid-load SIGSEGV, and SIGUSR2 even after its task name changed, while `/init` disguised as `keystore2` and a default-handler SIGTERM produced no record. Those PIDs and signals are synthetic; this proves the handler-delivery metadata path works offline, not that real Android keystore2 triggered it or that the original fatal signal was found. No phone test, FBE repair or desktop occurred. Independent source/disassembly review found no must-fix blocker but is not hardware authorization.

## 1. 目的：补 T117 只看得到最终退出的缺口

- T117 只捕获 `keystore2` 最终主动 `exit_group(1)`；[T134 运行时候选复盘](64-t134-runtime-candidate-and-keystore-exit.md)在**高置信 Bliss 候选**上把五帧映射到 linker debuggerd 伪线程打开 `/dev/null` 失败后的后备退出。原发致命信号编号、发送者/来源线程与 `open` 的 errno 均未被记录。
- T136 结合该高置信候选解释，想在信号实际进入 `keystore2` **用户态 handler 交付路径**时记录编号、`si_code`、`si_pid` 等来源元数据，为追溯原发故障提供线索；它不是已经找到原发信号，也不把候选解释升级为现机确定事实。

## 2. 实现：唯一观测点、按真实 exe 匹配、有限非秘密输出

- **基线与范围。** T136 从最终 T135 源码冻结树独立克隆，最终只修改 `kernel/signal.c`，为相对最终 T135 的 WIP 增量。`get_signal` 只在用户 handler 已选定、`ksig->ka` 已复制并正常返回的路径，在释放 `sighand->siglock` **之后**、写 `ksig->sig = signr` **之前**调用一次 `t136_delivered`。曾尝试的 fatal 第二钩点已主动彻底删除；该早期路径的 `ksig->info` 未必初始化，最终只观测用户 handler 路径。
- **安全匹配与释放。** helper 运行于释放信号锁后的进程上下文，通过 `get_mm_exe_file(current->mm)` 取带引用的实际可执行文件，用 `take_dentry_name_snapshot` 对 dentry basename 做精确 `keystore2` 匹配，随后配对 `release_dentry_name_snapshot` 与 `fput`；命中与否均释放，不按可改名的 task `comm` 判断。随后扣独立原子预算 **192**，用 `pr_notice` 输出，不持 `siglock`、不在原子/RCU 临界区输出。
- **输出字段。** 只有 boot-local 事件 `id`、`tgid`、`tid`、信号编号 `signo`、`si_code`、发送者 `si_pid`（`sender`）及 handler 字面量类别。正常唯一调用点只可能是 `handler=user`；`dfl`/`ign` 分类在此路径不可达，不应出现在运行记录。固定格式不打印用户地址、寄存器、密钥、信号载荷、内核指针或原始 comm/路径。
- **不改变语义。** 探针只读所选信号与任务元数据，不改返回值、信号编号、handler、原策略/SELinux、密钥、COW/只读保护、MMC guard、回程计时或 tty/纯 RAM 上行；也不读改真实密钥或 Android 数据。

## 3. 最终构建、静态独立审查与产物身份

- **构建。** `make -s -j12 ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=136 Image.gz` 返回 0，约 **42.9 s**，无编译器诊断；banner 为 `#136`。下表只列最终审查后构建；二进制、系统映射、完整配置和原始串口不随 Git 发布。

| 最终产物 | 字节数 | SHA-256 |
|---|---:|---|
| `Image.gz` | 11577379 | `8d3925c92cf3a7e63796e33cf776a21c38484563f553661e41bf4ffae993ea6d` |
| 解压 raw `Image` | 32311304 | `d3257b5e128890e2c6a52860a35c6b313add27cbde95ee942f84efa6037187fb` |
| `vmlinux` | 337871688 | `f3f5ad7e8b36335910f7c61d5229b2cf8bf141dec037c001ec02d1bdfc144cb8` |
| `.config`（同最终 T134/T135） | — | `ca461d6c50a2a5166c48687ca47c05d32f2d4202eb4c1acedaf6147de936f794` |
| `t136-signal-probe-wip.patch`（公开文本） | 1457 | `f30cc1bc12b1654b29991b527b5ef05cc7c188837eff1254a6b36b66de3a2400` |

- **独立审查。** 最终源码与反汇编确认 `get_signal` 仅一个探针调用点，位于解锁后；此时 `ksig->info`、`ksig->ka` 已由出队/ptrace 与 handler 选择初始化，`ksig` 是当前任务私有栈对象，解锁后只读。引用与 dentry 快照在匹配/不匹配路径均配对释放，预算递减线程安全；独立审查结论是**无必修安全或正确性阻断、静态复核通过、待另行授权真机验证**，这不是上机授权或运行时功能保证。

## 4. 实际功能证据：最终 #136 的 QEMU/TCG 合成信号矩阵

- **环境。** QEMU 8.2.2 纯软件 TCG、纯 RAM 无盘，实际启动上表最终 `#136`。自写静态合成 init 挂载 devtmpfs；父 `/init` 经 `fork`+`exec` 创建真实可执行文件 `/keystore2` 作为子进程，子进程以原始 `rt_sigaction` 安装用户态 handler 后，用 `tgkill` 向指定线程发信号。该 `/keystore2` 是合成测试 ELF，不是 Android 真 Keystore；未运行 Android/vold，未接触真实密钥或设备。
- **最终完整观测（全为合成 PID，可公开）：**

```text
T136 sig id=191 tgid=54 tid=54 signo=6 code=-6 sender=54 handler=user
T136 sig id=190 tgid=55 tid=55 signo=11 code=1 sender=0 handler=user
T136 sig id=189 tgid=56 tid=56 signo=12 code=-6 sender=56 handler=user
T136TEST matrix PASS
```

- **五组行为。** ① 合成 exe `/keystore2` 接收主动 `SIGABRT`（6）：记录 `code=-6` 的 `SI_TKILL` 风格来源编号，`handler=user`；测试确认 handler 代码实际执行并 `exit(77)`。② 同一合成 exe 真正解引用空指针，触发同步数据故障 SIGSEGV（11）：记录 `code=1` 的 `SEGV_MAPERR` 风格来源码、`sender=0`、`handler=user`；handler 同样实际执行并 `exit(77)`。这验证同步故障来源元数据，不仅是主动 `tgkill` 情形。③ 同一 exe 仍被称为 `keystore2` 的进程，任务名经 `PR_SET_NAME` 改为 `not-ks2-worker` 后接收 `SIGUSR2`（12），仍按 exe 记录 `handler=user`，handler 同样执行 `exit(77)`，说明不是依赖 comm，也覆盖非致命信号类别。④ **反例：** exe `/init` 却把 comm 伪装为 `keystore2`，接收 `SIGUSR1` 后用户 handler 正常退出，但**没有 T136 行**，证明 comm 欺骗不能使探针误记。⑤ 默认无用户 handler 的 `SIGTERM` 正常终止子进程，但按最终设计不进入该观测钩点、不产生行。
- **运行健康与验证边界。** 父进程核对 wait 状态后输出 `T136TEST matrix PASS`；QEMU 返回码 0，串口 17378 B、SHA-256 `1837e72a1764a1e6c62eb8b50d18850486b95c90e7a3f4cf0dc56e87b7383203`，无 Kernel panic/Oops/BUG/WARNING。与 T135 合成回归中 `T135K` 零条不同，本次矩阵确实走了 T136 的已交付用户 handler 路径；但只是合成虚拟环境。

## 4.1 同一最终 #136 的整合关键路径回归

最终 #136 内核含 T135K 密钥来源探针与 T136 信号探针，另在隔离的纯 RAM QEMU TCG 运行中复测既有 T133/T134 启动监督、合成 COW 与日志上行路径：退出码 0，banner 确为 `#136 SMP PREEMPT Tue Dec 22 20:55:57 CST 2026`。定时器 `arm_ret=0 budget_ms=5000`；`REAL_INIT_START` 后隔离替身 exit 0；八路 COW alias 写入/重开核对通过。内核在实际 6.913916 秒日志时刻到点输出 `KERNEL_RETURN`，纯 RAM 上行载荷 30453 字节，`zlib.crc32=0xf341b029`，恰为内核返回 `crc32=0cbe4fd6` 的按位取反；`Restarting system with command 'recovery'` 恰好一次，QMP 最终 shutdown，未出现 Kernel panic/Oops/BUG/WARNING。合成 COW 基盘前后 SHA-256 均为 `34775c3f769c5634a30a1a0059a0b649f3978cb5458ccb3506c51fdddc32f326`，它只是本轮临时合成盘、不是真实 userdata。因该替身既不调用 fscrypt/vold，也不运行真实 Android `keystore2`，本轮 `T135K` 与 `T136` 事件均预期为 0；它证明最终组合镜像没有破坏既有计时、回程、上行、COW 路径，而 T136 功能的非零事件证据来自上节单独的合成信号矩阵。所有运行均本地离线，未刷机或接触真实设备，额外结果未提交原始串口/镜像。

## 5. 必须保留的解释限制与后续边界

- **合成通过不等同真机 `keystore2` 触发。** 本轮只证明探针在虚拟合成环境正确记录已选用户 handler 的交付元数据，不证明真实 Android `keystore2` 已触发此路径、不等同已找到原发致命信号或解释全部退出。即使真实运行，探针至多记录“当前可执行文件 basename 为 `keystore2` 的任务，有一条信号进入所选用户 handler 的交付路径”；合成测试能看到 handler 执行 `exit(77)`，但钩点在 arch handler/信号帧建立之前，日志本身不证明后续建帧成功，也不证明 handler 进入后实际成功处理或最终因何终止。
- **exe 识别不是完整身份认证。** 只按信号交付时 `mm->exe_file` 的当前 dentry basename 精确匹配 `keystore2`，不是完整路径、inode、摘要或可信二进制认证；任意目录下同名可执行文件可匹配，硬链接别名或运行中 rename 等可能漏记，因此输出也不能单独证明是受信 Keystore 二进制。
- **覆盖范围有限。** 只观测进入正常用户 handler 返回路径的信号；默认终止/coredump、默认忽略、`SIG_IGN`、被阻塞而未交付的信号不记录，默认 `SIGTERM` 无输出属设计范围。预算 192 条耗尽后静默；缺日志不能直接推出未收到信号或进程正常，需结合其他证据。
- **仍只是计划，不是新授权或修复。** T136 未修 FBE、未解锁、未到桌面。任何真机诊断都需**新的独立授权、新一次性身份与新耐久 marker**，绝不重用旧已消耗 marker；保留冻结的原策略/enforcing、COW 与物理存储只读边界，并按实测延时为回程留足余量。私有原始设备日志不上传；本次唯一公开增量为报告与 [`patches/t136-signal-probe-wip.patch`](../patches/t136-signal-probe-wip.patch)，后者仅适用最终 T135 树，不是独立上游补丁。
