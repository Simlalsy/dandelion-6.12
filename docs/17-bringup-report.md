# Linux 6.12 on dandelion / MT6762G: from “no execution evidence” to a verified EL0 entry

**Bilingual bring-up report · 中英双语移植技术报告**

- Status date / 状态日期: **2026-12-19 23:46 UTC+8**
- Kernel under test / 测试内核: `6.12.97-gf9211ef4472f-dirty`, build `#54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026`, Ubuntu clang/LLD 18.1.3
- Chinese first, complete English follows. / 先中文，后附完整 English。
- Archival round-by-round notebook (Chinese): [`16-t32-ladder-fdt-fix.md`](16-t32-ladder-fdt-fix.md). Safety rules: [`15-flash-safety.md`](15-flash-safety.md). Contributing: [`../CONTRIBUTING.md`](../CONTRIBUTING.md).

---

# 第一部分：中文技术报告

## 1. 执行摘要

**2026-12-19，Linux 6.12 在真实 Redmi 9A（MT6762G）手机上完成了从复位向量到用户态的关键跨越。** T45 真机启动中，内核完成全部 initcall，解包我们自写的最小 initramfs，加载静态 AArch64 ELF，在 EL0 执行用户程序；程序以原始 `svc #0` 系统调用打开 `/dev/kmsg`、写入三条自检记录、再次系统调用 `exit(0)`。PID 1 退出触发预期 panic，随后硬件看门狗复位回 r48 recovery，取证得到完整 console 与 1644 条已解析的持久 trace。

准确结论与边界：

- **已证明**：6.12 内核在真机上完成核心初始化，MMU/异常级切换工作，initramfs/ELF/用户栈与系统调用链路工作，内核可执行非内核自带、我们自行编译的用户代码。
- **尚未证明**：Android 厂商 first-stage `init` 能运行，zygote/SurfaceFlinger/桌面能启动，userdata/system 可挂载，日用外设可用。
- **不是根因修复**：`ARM_PMU`、`CPU_IDLE` 被关闭；`clk_ignore_unused`、`pd_ignore_unused`、`regulator_ignore_unused` 跳过资源清理。这些是定位阶段的降级开关，必须在后续逐项恢复或解释。
- **显示问题仍未解决**：用户观察到启动时偶有黑屏，或浅蓝底密集竖线。T42 是首个到达 `fb_logo_late_init` 的版本，时间上相关，但不足以把现象归因给它。所有进度结论来自 pstore/trace，不来自屏幕。

## 2. 平台、软件基线与边界

| 项目 | 本次工作使用的基线 |
|---|---|
| 设备 | Redmi 9A，代号 `dandelion`，零售型号 M2006C3LC（枚举名），联发科 MT6762G，6 GiB RAM；早期文档记录为 MT6765 家族 |
| 内核基线 | AOSP ACK `android16-6.12`，最终版本串 `6.12.97-gf9211ef4472f-dirty` |
| 编译器 | WSL Ubuntu-24.04 的 `/usr/bin/clang`、`ld.lld`，Ubuntu clang 18.1.3；**不是**另一种 clang 24 |
| 真机观测环境 | Skyward r48 定制 recovery，运行 `4.19.127-perf`；其 root shell 仅用于只读取证与用户确认后的 boot dd；不能把它误认为 Android 系统 |
| 目标 boot 写入 | 仅 `boot`；recovery、vbmeta 从未在本次 T39–T45 真机测试中改动 |
| 证据通道 | 6.12 的 `console-ramoops-0` 与 `pmsg-ramoops-0`，由可启动的 r48 在复位后暴露；expdb LK 日志作为交叉佐证 |

历史事故与刷机安全规则见 [`15-flash-safety.md`](15-flash-safety.md)。本文不是让读者在自己的手机上照刷的指南。每次写入都需要针对具体镜像、具体哈希、具体用户授权；取证后恢复原备份。

## 3. 为什么观测本身是第一阶段的核心问题

这块平台早期没有可用串口（未拆焊测试点），屏幕又被 LK/面板状态污染：早期把帧缓冲写入当作“内核有没有跑”的标志，后来证明不可靠。pstore 也并非一挂上就有新记录：

- LK 保留的 pstore 区域在 `0x47c90000` 起，6.12 链接参数使用 `ramoops.mem_size=0xd0000`、`ramoops.console_size=0x40000`、`pmsg_size=0`，需要持久标记时另直接写保留的 pmsg 子区 `0x47d60000`。
- r48 recovery 自己启动后也会使用 pstore；取证据前必须真正挂载 `pstore` 文件系统并查看记录时间、内核版本串、原始哈希，不能把旧 r48 记录或内存中残留的 6.12 字符串当作执行证据。
- 早期 T31 的入口探针用 `x0`–`x3` 做临时寄存器。ARM64 启动协议把 FDT 指针放在 `x0`，随后 `preserve_boot_args` 要保存它。探针在保存前改坏 `x0`，所以即使内核执行了入口，也会带错误 FDT 跑偏。T32 改为只用 `x9`–`x12`，并由 C 阶段再打点。
- T35/T36 的入口直写与显式缓存清理仍不能在 pstore 看到标记；expdb 的 LK 日志却按精确 `Image.gz` 长度记录加载、解压并 `jump to K64 0x40080000`。这区分了“LK 没跳转”和“之后的探针/通道没有留下可读证据”。
- T37 去掉入口写、T38 在 `setup_arch` 用 `early_ioremap` 打点都没有形成可靠记录。随后确认保留 pmsg 区可能从线性映射中被挖出，裸线性地址 kprobe/直写不可靠；入口非对齐访问还可能在 MMU 状态不明时触发异常。
- T39 起改用 C 中**对齐的成对 `writel`**，以独立 `early_ioremap`/`ioremap` 映射、持久格式和明确发布顺序写入。先保证仪器不改变被观测启动路径，再相信它报告的进度。

这一阶段留下的教训比某个单一地址更重要：**观测器自身必须可验证、对目标扰动最小，并且要区分新证据、旧日志、残留内存与 QEMU 模拟结果。**

## 4. 仪器设计：从阶段梯到 1644 条持久 trace

### 4.1 T39 对齐的早期阶段标记

`patches/bringup_ladder.c` 是最终 T40+ 版仪器，亦保留 T39 兼容标记。它向保留 pmsg 区写入：

- pmsg 区起始的 `DBGC` 头，`size` 声明有效范围，使 r48 的 ramoops/pstore 前端能够接受旧记录。
- `T39ALGN` 标记入口后的第一版对齐 C 仪器已开始工作。
- `setup_arch` 八个阶段标记：`S1IORM`、`S2FDT`、`S3PARM`、`S4SCS`、`S5IDMAP`、`S6EFI`、`S7MEMB`、`S8PAGE`。它们表示进入对应 early 初始化步骤之后的位置，不代表每一步内部所有子操作都已证明。
- 早期 initcall 梯级：`R1ERLY`、`R2PURE`、`R3CORE`、`R4POST`、`R5ARCH`、`R6SUBS`、`R7DEVC`、`R8LATE`。这些只是粗粒度阶段；真正定位卡点依赖 T40 的逐 initcall trace。
- 尾部持久水印 `T39MARK!`：T40 将水印起点移到区域偏移 `0x8000`，64 KiB 区剩余部分共 4096 个 8 字节槽。它帮助区分“没有执行到可缓存/可映射阶段”与“写了但被 recovery 新日志覆盖开头”。qemu 及真机都检查该数量。

写入刻意只依赖小端机上 `writel` 对两个 32 位半字写入，保持 8 字节槽对齐；每项之后 `dsb(sy)`。映射前用 `pfn_is_map_memory(PHYS_PFN(PMSG_PHYS))` 等判断避免错误复用被保留、不由普通线性映射覆盖的区。

### 4.2 T40 逐 initcall 追踪器

T39 的真机 console 已能走到 usbhid 附近，但粗梯级只告诉人们 device 级没有走完，不能知道是哪一个 initcall。`patches/bringup_ladder.c` 的 `bringup_trace(unsigned long tag)` 与 `scripts/install-t40-trace.py` 增加持久追踪：

- 数据位于 pmsg 区偏移 `0x800`：魔数 `T40T`（值 `0x54303454`）、32 位发布计数、随后每项 32 位。最多 7600 项。
- **发布顺序**：先写入非零函数地址低 32 位，执行 `dsb`，再把计数加一并写入头部。解码器只信任计数以内的条目。旧内存中未覆盖的计数后槽位不能算新执行记录。
- 通过早先生成的 `System.map` 与 trace 对照，运行期函数地址相对链接期 System.map 统一高三十二位偏移 `0x80000`。`scripts/decode-bringup-ladder.py` 用首个被跟踪函数 `cpu_suspend_init` 自动求出 `(runtime - link)`，随后所有普通函数地址均可命名。这是运行期重定位/固定偏移的观测事实，不应硬编码到其他构建。
- `do_one_initcall` 在排除 blacklist 后、调用函数本体前记录 `fn`。此外在 `init/main.c` 的关键边界写高位 `0xE1…` 的人工里程碑标签，保证不会与内核文本地址低 32 位冲突。

里程碑标签表：

| 标签 | 含义 |
|---|---|
| `0xE10000EE` | pre-SMP early initcall 阶段结束 |
| `0xE1000000`–`0xE1000007` | pure/core/postcore/arch/subsys/fs/device/late 各级结束 |
| `0xE1E1B451` | `do_basic_setup_done` |
| `0xE1B451C5` | `kernel_init_freeable` 中 `do_basic_setup` 之后 |
| `0xE1F00D00` | `wait_for_initramfs_done` |
| `0xE1E1F00D` | `console_on_rootfs_done` |
| `0xE1E1F1E1` | `kernel_init_freeable_returned` |
| `0xE1A511C1` | `async_synchronize_full_done` |
| `0xE1E1A11A` | `about_to_run_init`，准备启动用户进程前的最后观测点 |

`scripts/analyze-initcalls.py` 可在 vmlinux 的 merged `.init.data` 中解析 arm64 PREL32 `__initcall__kmod_*` 表，用于离线研究预期顺序；真机实际顺序由上述持久 trace 给出。

## 5. T31–T45 实测时间线

| 轮次 | 变量/改动 | 真机结果或验证状态 | 得出的结论 |
|---|---|---|---|
| T31 | 最早入口进度梯 | 仪器破坏 `x0`–`x3`、FDT 参数 | 旧“无 R0 即没执行”推断无效 |
| T32–T38 | 修正寄存器、C 阶段打点、入口水印/缓存清理/纯 early_initcall 对照 | 修正后 QEMU 可运行；但入口直写类未在真机 pstore 留新标记；LK expdb 日志证明确实加载并跳转 T35/T36 | 问题缩小到观测通道与交接后的执行，而非 LK 没加载 |
| **T39** | **C 早期对齐写、合法 DBGC/水印，恢复所需 built-in 配置；#50** | **首次真机留下完整 pstore console 与 setup/梯级标记；console 到 usbhid 后约 0.88 s 停住并看门狗复位；R1..R7 有、R8LATE 无** | 6.12 真在硬件上执行；阻塞位于 device 级 initcall |
| **T40** | **加入持久逐 initcall trace；用 Ubuntu clang 18.1.3，不混用另一构建的 clang 24；#52** | **真机 trace 1509 条全部符号化，到最后 `armv8_pmu_driver_init`；console 仍至 usbhid；QEMU EL2 PASS** | 阻塞缩小到 ARM PMU 平台驱动注册 |
| **T41** | **关闭 `CONFIG_ARM_PMU`、`CONFIG_ARM_PMUV3`；#53** | **越过 PMU，完成整个 device 级；真机 1562 条 trace，最后 `cpu_latency_qos_init`；console 延至 dns_resolver** | PMU 注册是该阶段卡点；下一处是 CPU_IDLE 包围的 latency QoS misc 初始化 |
| **T42** | **再关闭 `CONFIG_CPU_IDLE`；#54，最终内核即由此而来** | **完成大部分 late 级，真机 1630 条，最后 `clk_disable_unused`；console 最后 `clk: Disabling unused clocks`，随后看门狗** | 可选 PMU/CPU_IDLE 已绕过；新阻塞在关闭未用时钟的 late sync |
| T43 | 尝试把 `clk_ignore_unused pd_ignore_unused regulator_ignore_unused` 追加到 boot v2 `extra_cmdline` | 真机无新行为；expdb LK 完整 `g_cmdline` 不含三参数，说明该 LK 只读前 512 字节主 cmdline | **负结果**：此平台不能靠修改 extra_cmdline 传内核选项 |
| **T44** | **删减非必需调试词，把三参数写进 510 字节主 cmdline；同一 #54 内核与厂商 ramdisk，保留故意 `rdinit=/nonexistent`** | **真机 1641 条 trace，完成所有 initcall 到 `console_on_rootfs_done`；console 显示 `clk: Not disabling unused clocks`、`PM: genpd: Not disabling unused power domains`；随后因无效 rdinit/root 预期 VFS panic** | 内核初始化全部完成，三个参数真生效；剩余不再是内核 initcall 阻塞 |
| **T45** | **同一 #54 内核与 ignore-unused 参数；移除 `rdinit=/nonexistent`；以自写 1935 B gzip/3504 B 静态 ELF 替换厂商 ramdisk** | **QEMU 自检 PASS；真机 console 出现三条 T45USER、panic 栈为 EL0 syscall→exit；trace 1644 条到最后 `about_to_run_init`** | **真机进入 EL0 并执行自有用户态程序；最小用户态里程碑达成** |

补充说明：

- T39–T42 的最终成功记录均为一次或多次重启后的**新 pstore 记录**，不是旧日志。例如有时第一次 `adb reboot` 会直接回 recovery、保留上一轮哈希；只有 console 版本/内容与 pmsg/trace 同时更新、且 expdb LK 日志按精确镜像大小记载加载，才计为有效实测。
- T40 的逐项 trace 记录的是进入函数之前的地址。最后一个名字表示该 initcall 已进入但未观察到下一项；它精确定位到该 initcall，不等于已证明函数内部具体哪条指令挂死。ARM PMU、CPU_IDLE、common clock 清理的内部根因仍开放。
- QEMU 是重要离线回归：T39–T45 都至少做过对应或继承配置的 QEMU EL2 自检；但 QEMU PASS 从未被当作真机证据。T45 的真机日志是本文最终结论的依据。

## 6. T44：主 cmdline 负结果与全初始化完成

Android boot v2 头里主 `cmdline` 字段为 512 字节，另有 `extra_cmdline`。T43 只修改 extra，看起来在标准 Android 规范下合理，却被该机 LK 忽略。这个结论来自 LK 自己的调试输出，不是猜测。

T44 的 `scripts/rewrite-boot-main-cmdline.py` 从 `main+extra` 取出原实际字符串，删除五个非必需调试词 `ignore_loglevel keep_bootcon printk.devkmsg=on nodebugmon noirqdebug`（保留 `loglevel=8`、`kasan=off`、`log_buf_len=4M` 等），追加三个标准参数，写回 main 并清空 extra。最终 main 510 字节。三个选项在源码中的定义：

- `drivers/clk/clk.c`：`__setup("clk_ignore_unused", …)`
- `drivers/pmdomain/core.c`：`__setup("pd_ignore_unused", …)`
- `drivers/regulator/core.c`：`__setup("regulator_ignore_unused", …)`

它们令未使用资源清理直接返回。真机 console 的 `Not disabling unused…` 证实生效；保留未用时钟/稳压器可能提高功耗，所以只是 bring-up 选择。

T44 真机关键原文与数值：

```text
[    0.000000] Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) (Ubuntu clang version 18.1.3 (1ubuntu1), Ubuntu LLD 18.1.3) #54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026
[    0.888923] clk: Not disabling unused clocks
[    0.889506] PM: genpd: Not disabling unused power domains
[    0.890860] /dev/root: Can't open blockdev
[    0.891429] VFS: Cannot open root device "/dev/ram" or unknown-block(1,0): error -6
[    0.895765] Kernel panic - not syncing: VFS: Unable to mount root fs on unknown-block(1,0)
```

trace 共 1641 条全部解析，最后八项依次为 `regulator_init_complete → ladder_late → of_platform_sync_state_init → level_done:late → do_basic_setup_done → kernel_init_freeable_after_do_basic_setup → wait_for_initramfs_done → console_on_rootfs_done`。panic 调用链落在 `prepare_namespace → mount_root → mount_root_generic → mount_block_root`。此时内核已解包厂商 ramdisk，只是命令行强制指定不存在的 rdinit，所以“VFS panic”不是新内核缺陷，而是测试占位符的预期结果。

T44 原始证据哈希：

- pmsg SHA-256 `8d21233813cd5314437dd12e997a7059134555969d9330e705d61f17d467c4c8`
- console SHA-256 `758cb1f986efba496b6a8d57208fbc2fdb4817cbc62addfb52601035b2b354fc`
- expdb SHA-256 `7ba5f533b21ac2c0e0ddbb8dedaea9f04c8aac61624700f334bb56988a68d3a5`

## 7. T45：安全的最小用户态自检

### 7.1 为什么不直接运行厂商 Android init

T44 的 ramdisk 已是真实 Android first-stage initramfs。离线解包确认含 `init`（3,195,144 B）与 `fstab.mt6762`、`fstab.mt6765`。检查 fstab 发现除只读系统分区外，还包含以可写方式挂载的 `userdata`（f2fs）、`metadata`、`cache` 等。直接去掉 `rdinit=/nonexistent` 让厂商 init 执行，理论上离 Android 更近，但可能触发文件系统检查、挂载、写入或数据加密状态变化，属于不可轻易回滚的真机数据风险。

因此维护者先准备了移除 rdinit 的厂商 init 候选却**没有刷入**，并与用户确认采用更保守的路线：**先用不依赖任何厂商 init、只驻留内存的最小自检程序证明 EL0/系统调用链路**。原厂商候选只在本地作为将来另行审查的待测物，不在本次提交的二进制中。

### 7.2 程序、ELF 与 initramfs

自检源码 [`../scripts/user-selftest-init.c`](../scripts/user-selftest-init.c)：

- 无 libc、无动态链接、无外部符号。自己写 `_start` 与 `sc6()`，用 `svc #0` 发原始 AArch64 系统调用。
- `getpid`(172) 应为 1，`getuid`(174) 应为 0。用 `openat`(56) 打开 `/dev/kmsg`；内核 `CONFIG_DEVTMPFS_MOUNT=y` 已自动挂 devtmpfs，正常得到 fd 3。若打开失败，有 `mknodat`(33) 或 `mount` devtmpfs 兜底；实测 `mknod_ret=0 mount_ret=0` 表明正常路径成功，兜底分支未执行。
- `write`(64) 写三条 `<6>T45USER:…` kmsg 记录；第二条报告第一次 kmsg 写入返回 **71 字节**，等于预期消息长度，证明系统调用返回值已回到用户态。
- 最后 `exit`(93)。内核作为 PID 1 运行自检程序，PID 1 退出必然 `do_exit → panic("Attempted to kill init!")`，这是故意选用的、无歧义的完成信号。没有调用任何块设备操作，没有挂载或写磁盘分区。

编译由与内核一致的 Ubuntu clang 18.1.3 完成，ELF 3,504 字节，SHA-256 `fdfa04a6e6be07aa1baaaf36724ee3993bf66fda4caedf64b7e1917a7f0b4836`；为 ELF64 AArch64 `ET_EXEC`，入口 `0x201200`，只有只读与可执行装载段，无 `PT_INTERP`、无动态段。`scripts/pack-miniuser-boot.py` 生成仅含 `dev/` 与 `init` 的 newc cpio（3,860 B），gzip(mtime=0) 压成 **1,935 字节**，再替换 boot v2 的 ramdisk 段，更新 `ramdisk_size` 与摘要，并把 DTB 按新布局重排；T44/T45 的 kernel 与 DTB 内容逐字节相等已断言。

最终 T45 候选 11,077,632 B（5409 个 2048 页），SHA-256 `ddec82f9f3cd06d4b7c9750cdc24d44854a6a3bdc9dc1c2b8afc2cd52909373d`。真机写入时先推 `/cache` 核对设备端哈希，`dd bs=2048 count=5409`，读回前缀一致；分区整体哈希写入后为 `ea04fc24…`，恢复备份后重新为原始 `70b75d62…`。

### 7.3 真机结果与完整证据

一次重启后 76.4 秒 r48 recovery 上线，pstore 文件时间、Console 构建号与 pmsg trace 均为新记录。

**Console（26,360 B；SHA-256 `b941c849265254b2a72efb107006e59672d51f4cd0116d5f3b8c2035c0317083`）关键原文：**

```text
[    0.000000] Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) (Ubuntu clang version 18.1.3 (1ubuntu1), Ubuntu LLD 18.1.3) #54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026
[    0.292372] Unpacking initramfs...
[    0.908882] T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0
[    0.909819] T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok
[    0.910630] T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1
[    0.911461] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000
[    0.912441] CPU: 2 UID: 0 PID: 1 Comm: init Tainted: G        W          6.12.97-gf9211ef4472f-dirty #54
[    0.914035] Hardware name: MT6762G (DT)
[    0.914530] Call trace:
[    0.914849]  dump_backtrace+0xec/0x108
[    0.915345]  show_stack+0x18/0x24
[    0.915776]  dump_stack_lvl+0x40/0x84
[    0.916253]  dump_stack+0x18/0x24
[    0.916685]  panic+0x124/0x358
[    0.917082]  do_exit+0x77c/0x818
[    0.917503]  do_group_exit+0x0/0x90
[    0.917955]  invoke_syscall+0x40/0xf4
[    0.918431]  el0_svc_common+0xac/0xdc
[    0.918906]  do_el0_svc+0x1c/0x28
[    0.919336]  el0_svc+0x3c/0x8c
[    0.919738]  el0t_64_sync_handler+0x48/0x140
[    0.920290]  el0t_64_sync+0x190/0x194
[    0.927685] pstore: backend (ramoops) writing error (-28)
```

解释与注意事项：

- `Comm: init`、`PID: 1`、`el0t_64_sync` 系统调用路径和成功返回的 kmsg 写入共同证明用户态执行，不是启动器伪装的屏幕文字，也不是只有内核线程执行的日志。
- `Tainted: G W` 的 warning 来自更早启动阶段已存在的警告（如 GICv3 翻译），不是自检程序异常。最后 `pstore … error (-28)` 是 panic 追加日志时 console 环形区已满的 ENOSPC；关键标记、panic、调用栈已完整写入。`Comm: init` 与 `CPU: 2` 是内核 panic 报告的进程名和执行 CPU。
- trace 原始 pmsg 65,524 B，SHA-256 `637f33143d7221725c2d6658b19c23b42239d9eaf23a284ac7ff0fbaa0c71e4d`。解码 setup 8/8、R1..R8、水印 4096；trace **1644/1644 全部可符号化**，最后八项含 `console_on_rootfs_done`、`kernel_init_freeable_returned`、`async_synchronize_full_done`、`about_to_run_init`。后三项相较 T44 新增，说明不仅到达执行用户进程的钩子，而且该转换实际成功。
- expdb 20,971,520 B，SHA-256 `4be73d14b5419d275dcd2f0489404478225f4a00ded54d909313974b7f97e570`；保留 LK 加载记录，内核 `kernel_sz=0x00a6f8fd`、boot mode 0，三个 ignore-unused 参数均有出现。expdb 还混有更早轮次日志，分析必须按时间/地址区分，不能仅靠全分区搜索旧字符串。
- 取证后已用备份恢复 boot，读回 `70b75d62…a80721`；recovery `4d39e59f…` 与 vbmeta `0038b749…` 保持原值。所有 `/cache` 临时镜像已删除。当前启动状态是原来的 r48 recovery，而非运行 Android 6.12。

## 8. 已知问题、降级与未完成项

| 项目 | 事实 | 影响/后续 |
|---|---|---|
| ARM PMU/PMUV3 | T40 真机进入 `armv8_pmu_driver_init` 后未再前进；T41 禁用后越过 | perf/硬件计数器不可用；内部探测/注册根因待查，不能称为已修 |
| CPU_IDLE | T41 真机最后 `cpu_latency_qos_init`；T42 禁 `CPU_IDLE` 后越过 | cpuidle 与 `/dev/cpu_dma_latency` 不支持；其 misc/device 注册或唤醒路径根因待查 |
| 时钟/电源域/稳压器未用清理 | T42 在 `clk_disable_unused` 停；T44 用标准 ignore 参数绕过 | 可能耗电、资源保持开启；应在驱动/固件描述完善后重新启用验证 |
| ARM PMU 之外的驱动警告 | console 有 GICv3 `gic_irq_domain_translate` WARN、pinctrl `-EINVAL`、重复 clock ID、SPI/CPUfreq 取时钟失败等 | 目前未阻止到 EL0，但会影响真实外设与中断；属于下一步重点 |
| Android 存储/显示/音频/基带等 | 没有挂载系统/userdata，没有 Android 硬件 HAL 验证 | 不能从“到 EL0”推导“能日用”；需要逐项 bring-up |
| 启动屏幕异常 | 黑屏或浅蓝底竖线，原因未定位 | T42 首次到 `fb_logo_late_init` 仅提供相关性；需要 DRM/DSI/panel/framebuffer 专项调查 |
| 最小 init 不是 Android | T45 仅运行自写静态 ELF | 下一步可构造只读诊断 init、逐步引入安全用户态；运行厂商 init 前需审计与授权 |
| 设备/构建专一性 | 结果来自一台测试机、一个 `#54` 构建 | 其他硬件批次、解锁状态、recovery 或内核配置不保证相同 |

## 9. 复现与开发指南

### 9.1 前置条件

- 一台 **自己的** 已解锁 Redmi 9A / MT6762G 测试机，且已阅读安全红线、具备可验证 boot 备份与救砖方案。没有硬件也可用 QEMU 做离线回归。
- 外部 AOSP ACK `android16-6.12` 源码树。它体积很大，不在本仓库；本仓库 `kernel/` 提供板级关键 DTS/驱动补丁，`patches/` 提供仪器。构建树应先具备前几轮的板级支持、`.config` 与 `make prepare` 生成的工具，最好使用一次性的独立副本。
- Ubuntu-24.04 或等价 Linux 环境：Python 3、GNU make、Ubuntu clang 18.1.3、LLD 18、binutils、设备树编译器。T39–T45 的构建使用默认 `/usr/bin/clang`（18.1.3），不要把其他 clang 目录放到 PATH 前导致与 vmlinux 元数据不匹配。
- QEMU 自检额外需要：`qemu-system-aarch64`、`aarch64-linux-gnu-as`、`aarch64-linux-gnu-objcopy`、`fdtput`（device-tree-compiler）。测试脚本在 Linux Python 下运行，不应直接在 Windows 默认 Python 下跑，因为它调用这些工具。

### 9.2 构建带持久 trace 的 `#54` 风格内核

```bash
# 进入已配置、含板级补丁的 ACK 6.12 工作副本
bash /path/to/dandelion-6.12/scripts/build-t42.sh /path/to/ack-6.12-work
# 产物在工作副本：arch/arm64/boot/Image.gz、arch/arm64/boot/dts/mediatek/dandelion.dtb、System.map、.config
```

- `build-t39.sh` 安装 T39/T40 兼容仪器并只启用基础配置；`build-t40.sh` 首次装入持久 trace；`build-t41.sh` 再禁用 ARM_PMU/ARM_PMUV3；`build-t42.sh` 再禁用 CPU_IDLE。最终 T44/T45 的内核是 `build-t42.sh` 的产物，构建号 `#54` 取决于工作树与构建计数，关键是版本串、配置、编译器与 `System.map` 对应。
- 构建脚本会开启 `COMMON_CLK_MT6765 MEDIATEK_WATCHDOG PINCTRL_MT6765 MTK_PMIC_WRAP MFD_MT6397 REGULATOR_MT6357 MMC_MTK MTK_SCPSYS_PM_DOMAINS SERIAL_8250_MT6577 MTK_TIMER PSTORE PSTORE_RAM PSTORE_CONSOLE`，关闭 `MTK_RAM_CONSOLE_EARLY MTK_SPLASHLOG MTK_KMSG_DUMP` 避免固定地址 console 与 pstore 冲突。`config` 校验失败时不要忽略。
- `scripts/analyze-initcalls.py <vmlinux> <System.map>` 可检查预期 initcall；`scripts/decode-bringup-ladder.py <pmsg-or-console> --symbols <System.map>` 可离线解码真实 pstore 记录。解码器兼容 T39 原始标记与 T40 magic；只有 `T40T` 存在且计数合法时才返回 trace。

### 9.3 构建 T45 最小用户态 ELF 与 initramfs

```bash
clang --target=aarch64-linux-gnu -O2 -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -fno-unwind-tables \
  -fno-asynchronous-unwind-tables -fno-pic -fno-pie -nostdlib -static \
  -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096 \
  scripts/user-selftest-init.c -o t45-miniuser-init.elf
llvm-readelf -h -l t45-miniuser-init.elf   # 确认 ELF64 AArch64 EXEC、无 INTERP/DYNAMIC
python3 scripts/pack-miniuser-boot.py \
  <template-boot-t44-without-rdinit.img> t45-miniuser-init.elf \
  --prefix t45-miniuser --boot boot-t45-miniuser.img
```

`pack-miniuser-boot.py` 不依赖厂商 Android ramdisk 内容来运行自检，但**模板必须是已经去掉 `rdinit=/nonexistent` 且含三个 ignore-unused 参数的 T44 同内核 boot**。`scripts/rewrite-boot-main-cmdline.py` 可完成该重写；T45 正式候选正是这样生成。模板里的 cmdline/DTB/内核都进入最终镜像并参与哈希，换模板就会换产物哈希。不要把这里生成的私有哈希直接当成允许刷机的授权。

### 9.4 QEMU 真 EL2 离线回归

```bash
python3 scripts/qemu-t39.py out/boot-t45-miniuser.img out/qemu-final --memory 6G --userspace-selftest
```

- 默认模式不带 ramdisk，验证 T39–T44 的 setup/梯级/trace 直到 `console_on_rootfs_done` 后因测试参数预期 VFS panic。
- `--userspace-selftest` 读取 boot 镜像中的新 ramdisk，加载到 `0x51b00000`，在 FDT `/chosen` 写 `linux,initrd-start/end`，并只在该模式去掉 QEMU 宿主自己的 `rdinit=/nonexistent`。断言三条 T45USER、正整数 kmsg 写入返回、PID1 panic 与最后 trace `about_to_run_init`。
- QEMU 串口可能重复同一条消息，且测试宿主 stub 会报告 `Kernel image misaligned at boot`；这是模拟器加载布局提示，最终 PASS 看 `result.txt`。真机没有该 stub。QEMU成功不能替代真机，真机成功也不等于 Android 用户态。

### 9.5 真机取证最小原则（摘要）

仅在明确授权下写 boot，写前备份/哈希、设备端候选哈希、读回、核对 recovery/vbmeta 未变。写入后一次 `adb reboot` 若直接回 recovery 且 pstore 仍是上一轮旧哈希，不算执行；新一轮应有新 console/pmsg，且 LK expdb 日志含对应精确 kernel 大小与 boot mode。保存原始 pmsg、console、expdb、System.map；先恢复 boot，再分析。完整安全边界以 [`15-flash-safety.md`](15-flash-safety.md) 为准。

## 10. 本轮新增/更新文件清单与贡献切入点

| 文件 | 作用/状态 |
|---|---|
| `README.md` | 重写为中英双语项目入口，当前状态更新至 T45 真机 EL0 |
| `docs/17-bringup-report.md` | 本文件：详细双语报告与交接 |
| `CONTRIBUTING.md` | 新增双语贡献指南、安全/证据/双语规范 |
| `docs/16-t32-ladder-fdt-fix.md` | 新增中文原始实验编年档案 T31–T45（最细历史与哈希） |
| `patches/bringup_ladder.c` | T39/T40+ 对齐 early 标记、持久 trace、水印；GPL-2.0 SPDX |
| `scripts/install-bringup-ladder.py`、`scripts/install-t40-trace.py` | 向显式一次性 ACK 树安装仪器；带锚点/哈希保护，不静默覆盖未知改动 |
| `scripts/build-t39.sh` … `build-t42.sh` | 逐轮配置与构建；最终 #54 对应 t42 脚本 |
| `scripts/analyze-initcalls.py`、`scripts/decode-bringup-ladder.py` | 离线 initcall 表解析与 T39/T40 pstore trace 解码/符号化 |
| `scripts/pack-boot-v2.py`、`scripts/append-boot-cmdline.py`、`scripts/rewrite-boot-main-cmdline.py` | 仅替换 kernel 的打包、extra 追加的 T43 负结果工具、主 cmdline 重写工具。**本平台不要用 append-to-extra 期待生效** |
| `scripts/qemu-t39.py` | QEMU EL2 离线回归，含可选 initramfs 的 T45 自检模式 |
| `scripts/user-selftest-init.c`、`scripts/pack-miniuser-boot.py` | 无 libc 的 EL0 自检与 newc/gzip/boot-v2 ramdisk 重打包 |
| `scripts/read-bringup-ladder.sh` | 设备侧只读取证/诊断辅助，历史 pstore 与 kprobe 路径；不是写入工具 |
| `docs/11-current-status.md`、`docs/14-round7-observation-solved.md` | 在旧文档顶部标记时效/更正，保留历史证据链 |
| `scripts/make-defconfig.sh` | 修正为真实 Kconfig 符号 `MTK_SCPSYS_PM_DOMAINS`、`MEDIATEK_WATCHDOG` |

`out/` 下的 ELF、gzip、镜像、raw pstore、console、expdb、System.map 等按 `.gitignore` 不入库；它们是维护者本机的可验证实验产物。贡献者可以复跑工具，但不要在 PR 中上传厂商固件、个人设备备份、未审查的私密日志或大二进制。

**优先贡献路线：**

1. **P0 可验证根因**：在独立分支逐项重新启用 ARM_PMU、CPU_IDLE、clock/genpd/regulator 清理；每轮只改一个变量，保留 trace 与 panic 栈，目标是把绕过变回真正支持。
2. **P1 平台驱动审计**：先从 console 已暴露的 GICv3 翻译 WARN、pinctrl、重复 clock ID、SPI/CPUfreq 时钟出发；核对 MMC/UFS 等块设备是否真正 probe，再考虑存储挂载。
3. **P2 显示专项**：黑屏/浅蓝竖线可能涉及 LK 交接、面板时序、电源、时钟或 DSI，不是靠再刷 boot 猜；需要单独记录可重复观察与驱动证据。
4. **P3 受控用户态到 Android**：先扩展无害的静态 init 做只读设备探测，再审计/改造厂商 first-stage init 与 fstab；不要在未备份、未批准时执行会写 userdata/metadata/cache 的 init。

---

# Part II: English technical report

## 1. Executive summary

**On 2026-12-19, Linux 6.12 on a physical Redmi 9A (MT6762G) crossed the critical boundary from reset to userspace.** During the T45 hardware run, the kernel completed every initcall, unpacked our own minimal initramfs, loaded a static AArch64 ELF, and executed user code at EL0. That program used raw `svc #0` syscalls to open `/dev/kmsg`, emit three self-test records, and invoke `exit(0)`. Exiting PID 1 intentionally produced a kernel panic; the existing hardware watchdog then reset the phone into r48 recovery, where the full console and a persistent trace of 1644 resolved entries were collected.

Precise scope:

- **Proven:** core kernel initialization on hardware, MMU/exception-level transitions, initramfs unpacking, ELF loading, userspace stack and syscall return path, and execution of code we compiled rather than a kernel thread or built-in init.
- **Not yet proven:** a vendor Android first-stage `init` can run, zygote/SurfaceFlinger/the launcher can start, userdata/system can be mounted, or daily-use peripherals work.
- **Not root-cause fixes:** `ARM_PMU` and `CPU_IDLE` are disabled; `clk_ignore_unused`, `pd_ignore_unused`, and `regulator_ignore_unused` skip cleanup. These are controlled bring-up workarounds that should be removed or justified one by one.
- **Display remains unresolved:** the user observed occasional black screens or a pale-blue screen with dense vertical stripes at boot. T42 was the first build to reach `fb_logo_late_init`, so there is temporal correlation, but that is not attribution. All progress claims rest on pstore/trace, never on the screen.

## 2. Hardware, software baseline, and trust boundary

| Item | Baseline used here |
|---|---|
| Device | Redmi 9A, codename `dandelion`, MT6762G, 6 GiB RAM; earlier project notes describe it as the MT6765 family |
| Kernel baseline | AOSP ACK `android16-6.12`; final banner `6.12.97-gf9211ef4472f-dirty` |
| Compiler | `/usr/bin/clang` and `ld.lld` from Ubuntu-24.04, Ubuntu clang 18.1.3. This is not the alternative clang 24 toolchain used in some earlier experiments |
| Hardware observation environment | Skyward r48 custom recovery running vendor `4.19.127-perf`; root there is used only for read-only collection and user-approved `boot` writes, not as evidence that Android is rooted |
| Boot writes scoped here | `boot` only. T39–T45 hardware testing did not modify recovery or vbmeta |
| Evidence channels | 6.12 `console-ramoops-0` and `pmsg-ramoops-0`, exposed by the bootable r48 side after reset; LK logs in expdb provide corroboration |

Read the real flashing incident and safety rules in [`15-flash-safety.md`](15-flash-safety.md). This report is not permission to flash another device. Every write requires a specific image, specific hashes, explicit authorization, readback verification, and restoration of the backup.

## 3. Why observability was the first problem

Early in the project this device had no practical serial console, and the screen was untrustworthy because LK/the panel could leave stale pixels or boot artifacts. Writing patterns to a framebuffer could not answer whether the kernel executed. pstore was equally subtle:

- LK reserves a persistent region starting at `0x47c90000`. The diagnostic kernel uses `ramoops.mem_size=0xd0000`, `ramoops.console_size=0x40000`, and `pmsg_size=0`; persistent marks are written to the reserved pmsg subregion at `0x47d60000`.
- r48 itself uses pstore after reset. A collector must actually mount pstore and inspect record time, kernel banner, content, and raw hashes. Stale r48 logs or leftover kernel strings in RAM are not execution evidence.
- The earliest T31 entry probe used `x0`–`x3` as scratch registers. ARM64 passes the FDT in `x0`, and `preserve_boot_args` saves it for later boot stages. Clobbering `x0` before that point destroys a valid FDT pointer. T32 changed the probe to use only `x9`–`x12` and moved informative marks into C.
- T35/T36 direct entry writes and explicit cache maintenance still left no new readable pstore mark. expdb, however, recorded LK loading and decompressing the exact compressed image length and executing `jump to K64 0x40080000`. That distinguished “LK did not jump” from “later instrumentation did not leave readable evidence”.
- T37 removed entry writes; T38 used `early_ioremap` markers in `setup_arch`; neither gave reliable records. The reserved region may be carved out of the normal linear map, so direct linear aliases or kprobe reads were not dependable. Unusual early writes could also fault depending on MMU/cache state.
- Starting with T39, the instrument used aligned pairs of `writel` from mapped C code, explicit format headers, and ordered publication. First make the observer harmless, then trust its progress reports.

The lasting lesson is broader than one address: **an observer must itself be validated, minimize perturbation, and separate fresh evidence from stale logs, leftover RAM, and emulator behavior.**

## 4. Instrumentation: from coarse ladders to 1644 persistent trace entries

### 4.1 T39 aligned early-stage marks

[`../patches/bringup_ladder.c`](../patches/bringup_ladder.c) is the final T40+ instrument and retains T39-compatible fields. It writes:

- A `DBGC` ramoops header at the start of the pmsg region so the r48 pstore frontend accepts the saved record.
- `T39ALGN`, identifying the first aligned C instrument that worked on hardware.
- Eight `setup_arch` progress labels: `S1IORM`, `S2FDT`, `S3PARM`, `S4SCS`, `S5IDMAP`, `S6EFI`, `S7MEMB`, `S8PAGE`. Each mark means the corresponding early setup call returned; it does not prove every internal sub-step in isolation.
- Coarse initcall-level rungs `R1ERLY`, `R2PURE`, `R3CORE`, `R4POST`, `R5ARCH`, `R6SUBS`, `R7DEVC`, `R8LATE`. These alone cannot locate a stall inside a level; the per-initcall tracer in T40 does that.
- A persistent `T39MARK!` tail watermark. T40 moved it to region offset `0x8000`, yielding 4096 eight-byte slots before the end of the 64 KiB region. This distinguishes “the mapped C stage did not execute” from “the beginning was overwritten by recovery logging”.

Writes use two 32-bit little-endian `writel` operations per naturally aligned eight-byte slot with `dsb(sy)`. The driver guards against treating the reserved region as ordinary linear memory (`pfn_is_map_memory(PHYS_PFN(PMSG_PHYS))`) and uses dedicated early/permanent mappings.

### 4.2 T40 per-initcall persistent tracer

T39 console could reach near usbhid, but the coarse rung only said the device level was unfinished. `bringup_trace(unsigned long tag)` and [`../scripts/install-t40-trace.py`](../scripts/install-t40-trace.py) add:

- A region at pmsg offset `0x800`: magic `T40T` (`0x54303454`), a 32-bit published count, then 32-bit entries, up to 7600.
- **Ordered publication:** write the nonzero low 32 bits of the function address, execute `dsb`, increment and store the count. A decoder trusts only entries below the count. Stale nonzero memory beyond the count is not evidence of this boot.
- Runtime function addresses were uniformly `0x80000` above the linked `System.map` addresses for this build. The decoder derives `(runtime - link)` from the first traced function, `cpu_suspend_init`, instead of assuming the offset applies to unrelated builds.
- `do_one_initcall` records `fn` after the blacklist check and before entering the callback. `init/main.c` also records synthetic milestone tags in the `0xE1…` range, chosen not to collide with low 32 bits of kernel text addresses.

| Synthetic tag | Meaning |
|---|---|
| `0xE10000EE` | end of pre-SMP early initcall phase |
| `0xE1000000`–`0xE1000007` | end of pure/core/postcore/arch/subsys/fs/device/late |
| `0xE1E1B451` | `do_basic_setup_done` |
| `0xE1B451C5` | after `do_basic_setup` inside `kernel_init_freeable` |
| `0xE1F00D00` | `wait_for_initramfs_done` |
| `0xE1E1F00D` | `console_on_rootfs_done` |
| `0xE1E1F1E1` | `kernel_init_freeable_returned` |
| `0xE1A511C1` | `async_synchronize_full_done` |
| `0xE1E1A11A` | `about_to_run_init`, the last milestone before launching userspace |

[`../scripts/analyze-initcalls.py`](../scripts/analyze-initcalls.py) parses arm64 PREL32 `__initcall__kmod_*` entries from merged `.init.data` in `vmlinux` to study expected link order offline; the hardware trace above records what actually ran.

## 5. Hardware timeline T31–T45

| Round | Variable/change | Hardware result or validation | Conclusion |
|---|---|---|---|
| T31 | Earliest entry ladder | Instrument clobbered `x0`–`x3` and the FDT argument | Earlier “no R0 means no execution” inference was invalid |
| T32–T38 | Register-safe fix, C-stage markers, entry watermark/cache-clean controls, T37 marker-free entry, T38 mapped early markers | Fixed emulator images ran, but direct entry writes still left no fresh hardware pstore mark; LK expdb proved exact T35/T36 image load and jump | Focus shifted to observer safety/readability after handoff, not LK loading |
| **T39** | **Aligned C marks, valid DBGC/watermark, required built-in drivers; build #50** | **First complete hardware pstore console and stage records; console reached usbhid and stalled near 0.88 s before watchdog reset; R1..R7 present, R8LATE absent** | 6.12 truly executes on hardware; a device-level initcall is blocking |
| **T40** | **Persistent per-initcall trace; rebuilt with Ubuntu clang 18.1.3, not the other clang 24 build; #52** | **1509 hardware trace entries resolved; last `armv8_pmu_driver_init`; console still ended at usbhid; QEMU EL2 PASS** | Stall narrowed to ARM PMU platform driver registration |
| **T41** | **Disable `CONFIG_ARM_PMU`, `CONFIG_ARM_PMUV3`; #53** | **Passed PMU and completed the device level; 1562 hardware entries, last `cpu_latency_qos_init`; console reached dns_resolver** | PMU registration was that blocker; next is the CPU_IDLE-guarded latency QoS misc initialization |
| **T42** | **Also disable `CONFIG_CPU_IDLE`; #54, ancestor of the final kernel** | **Most late init completed; 1630 hardware entries, last `clk_disable_unused`; console ended at `clk: Disabling unused clocks` before watchdog** | Optional PMU/CPU_IDLE bypassed; next stall in late unused-clock cleanup |
| T43 | Append `clk_ignore_unused pd_ignore_unused regulator_ignore_unused` to boot v2 `extra_cmdline` | No hardware behavior change; LK's full `g_cmdline` in expdb lacked all three options; this LK reads only the 512-byte main field | **Negative result:** extra_cmdline is not a usable channel on this platform |
| **T44** | **Drop nonessential debug tokens and place the three flags in the 510-byte main cmdline; same #54 kernel and vendor ramdisk, still forcing `rdinit=/nonexistent`** | **1641 hardware entries through all levels and `console_on_rootfs_done`; console printed `clk: Not disabling unused clocks` and `PM: genpd: Not disabling unused power domains`; expected VFS panic from the deliberately invalid rdinit/root** | Kernel init completed; flags demonstrably effective; no initcall stall remained |
| **T45** | **Same #54 kernel and flags; remove `rdinit=/nonexistent`; replace vendor ramdisk with a custom 1935-byte gzip containing a 3504-byte static ELF** | **QEMU self-test PASS; three T45USER records on hardware; panic stack shows EL0 syscall→exit; 1644 entries ending `about_to_run_init`** | **Hardware entered EL0 and ran our userspace program; minimum userspace milestone achieved** |

Notes:

- A successful T39–T42 observation required a fresh pstore record after one or more reboots. A first `adb reboot` sometimes returned directly to recovery with the previous hash. A run counted only when the console banner/content and pmsg trace were new and LK expdb recorded loading an image of the exact size.
- A tracer function name means the callback was entered; absence of the next entry puts the stall in that initcall, not yet at a specific instruction inside it. Root causes inside ARM PMU, CPU_IDLE, and clock cleanup remain open.
- QEMU was valuable offline regression throughout, including T45's explicit initramfs self-test. QEMU PASS was never treated as hardware evidence; the final claim rests on the T45 phone capture.

## 6. T44: main-cmdline lesson and completion of initialization

An Android boot v2 header has a 512-byte main `cmdline` plus `extra_cmdline`. T43 changing only the extra field was reasonable under the generic format description, but this LK ignored it. The LK debug output itself showed the effective argument list.

T44's [`../scripts/rewrite-boot-main-cmdline.py`](../scripts/rewrite-boot-main-cmdline.py) combines the actual main+extra text, removes five nonessential debug tokens (`ignore_loglevel keep_bootcon printk.devkmsg=on nodebugmon noirqdebug`, retaining `loglevel=8`, `kasan=off`, `log_buf_len=4M`, etc.), appends the three standard options, writes 510 bytes into the main field, and clears extra. Their source definitions are:

- `drivers/clk/clk.c`: `__setup("clk_ignore_unused", …)`
- `drivers/pmdomain/core.c`: `__setup("pd_ignore_unused", …)`
- `drivers/regulator/core.c`: `__setup("regulator_ignore_unused", …)`

Each causes cleanup of unused resources to return early. Hardware `Not disabling unused…` messages confirmed effect. Keeping unused clocks/regulators enabled can increase power draw; these are bring-up flags, not finished power management.

T44 hardware console highlights:

```text
[    0.000000] Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) (Ubuntu clang version 18.1.3 (1ubuntu1), Ubuntu LLD 18.1.3) #54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026
[    0.888923] clk: Not disabling unused clocks
[    0.889506] PM: genpd: Not disabling unused power domains
[    0.890860] /dev/root: Can't open blockdev
[    0.891429] VFS: Cannot open root device "/dev/ram" or unknown-block(1,0): error -6
[    0.895765] Kernel panic - not syncing: VFS: Unable to mount root fs on unknown-block(1,0)
```

All 1641 entries resolved. The last eight were `regulator_init_complete → ladder_late → of_platform_sync_state_init → level_done:late → do_basic_setup_done → kernel_init_freeable_after_do_basic_setup → wait_for_initramfs_done → console_on_rootfs_done`. The panic stack ran through `prepare_namespace → mount_root → mount_root_generic → mount_block_root`. The kernel had unpacked the vendor ramdisk; the forced nonexistent `rdinit` was a deliberate diagnostic placeholder, so this VFS panic was expected rather than a new regression.

T44 raw evidence hashes:

- pmsg SHA-256 `8d21233813cd5314437dd12e997a7059134555969d9330e705d61f17d467c4c8`
- console SHA-256 `758cb1f986efba496b6a8d57208fbc2fdb4817cbc62addfb52601035b2b354fc`
- expdb SHA-256 `7ba5f533b21ac2c0e0ddbb8dedaea9f04c8aac61624700f334bb56988a68d3a5`

## 7. T45: a safe minimal userspace self-test

### 7.1 Why not immediately run vendor Android init

T44's ramdisk is a real Android first-stage initramfs. Offline inspection found an `init` of 3,195,144 bytes plus `fstab.mt6762` and `fstab.mt6765`. The fstab includes writable mounts for `userdata` (f2fs), `metadata`, and `cache`, in addition to read-only system mounts. Simply removing `rdinit=/nonexistent` and letting vendor init run might move toward Android, but could trigger fsck, mounting, writes, or encryption-state changes. That is a data risk not trivially undone by restoring boot.

A no-rdinit vendor-init candidate was therefore prepared but **not flashed**. With explicit user approval the project first chose the conservative path: **prove EL0 and syscall return with a self-contained memory-only program that does not use any vendor init**. The pending vendor-init candidate exists only locally for future separate review; it is not among the binaries described by this commit.

### 7.2 Program, ELF, and initramfs

Source [`../scripts/user-selftest-init.c`](../scripts/user-selftest-init.c):

- No libc, no dynamic linking, no external symbols. A custom `_start` and `sc6()` issue raw AArch64 syscalls through `svc #0`.
- `getpid`(172) returns 1 and `getuid`(174) returns 0. `openat`(56) opens `/dev/kmsg`; `CONFIG_DEVTMPFS_MOUNT=y` mounts devtmpfs automatically, yielding fd 3. Fallback paths can `mknodat`(33) or mount devtmpfs, but measured `mknod_ret=0 mount_ret=0` show the normal path succeeded without those fallbacks.
- `write`(64) emits three `<6>T45USER:…` kmsg records. The second reports the first write returned **71 bytes**, the exact expected length: a positive syscall return reached user mode.
- Finally `exit`(93). As PID 1 this necessarily enters `do_exit → panic("Attempted to kill init!")`, an unambiguous chosen completion signal. No block-device operation or filesystem/partition write is attempted by the program.

Ubuntu clang 18.1.3 produced a 3,504-byte static ELF, SHA-256 `fdfa04a6e6be07aa1baaaf36724ee3993bf66fda4caedf64b7e1917a7f0b4836`: ELF64 AArch64 `ET_EXEC`, entry `0x201200`, only read-only and executable load segments, no `PT_INTERP`, no dynamic segment. [`../scripts/pack-miniuser-boot.py`](../scripts/pack-miniuser-boot.py) creates a newc cpio containing only `dev/` and `init` (3,860 bytes), compresses with gzip mtime=0 to **1,935 bytes**, replaces boot v2's ramdisk segment, updates `ramdisk_size`/header digest, and relocates the DTB to the new computed offset. It asserts kernel and DTB payloads are byte-identical to the template.

The final T45 candidate is 11,077,632 bytes (5409 pages of 2048), SHA-256 `ddec82f9f3cd06d4b7c9750cdc24d44854a6a3bdc9dc1c2b8afc2cd52909373d`. On hardware the candidate was pushed to `/cache`, device-side hash checked, `dd bs=2048 count=5409` readback prefix matched, and partition hashes verified. The post-write whole-boot hash was `ea04fc24…`; restoring the original backup returned `70b75d62…`.

### 7.3 Hardware result and primary evidence

After one reboot r48 recovery returned in 76.4 seconds. pstore file time, console banner, and pmsg trace were all fresh.

**Console (26,360 bytes; SHA-256 `b941c849265254b2a72efb107006e59672d51f4cd0116d5f3b8c2035c0317083`), key excerpt:**

```text
[    0.000000] Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) (Ubuntu clang version 18.1.3 (1ubuntu1), Ubuntu LLD 18.1.3) #54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026
[    0.292372] Unpacking initramfs...
[    0.908882] T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0
[    0.909819] T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok
[    0.910630] T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1
[    0.911461] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000
[    0.912441] CPU: 2 UID: 0 PID: 1 Comm: init Tainted: G        W          6.12.97-gf9211ef4472f-dirty #54
[    0.914035] Hardware name: MT6762G (DT)
[    0.914530] Call trace:
[    0.914849]  dump_backtrace+0xec/0x108
[    0.915345]  show_stack+0x18/0x24
[    0.915776]  dump_stack_lvl+0x40/0x84
[    0.916253]  dump_stack+0x18/0x24
[    0.916685]  panic+0x124/0x358
[    0.917082]  do_exit+0x77c/0x818
[    0.917503]  do_group_exit+0x0/0x90
[    0.917955]  invoke_syscall+0x40/0xf4
[    0.918431]  el0_svc_common+0xac/0xdc
[    0.918906]  do_el0_svc+0x1c/0x28
[    0.919336]  el0_svc+0x3c/0x8c
[    0.919738]  el0t_64_sync_handler+0x48/0x140
[    0.920290]  el0t_64_sync+0x190/0x194
[    0.927685] pstore: backend (ramoops) writing error (-28)
```

Interpretation and caveats:

- `Comm: init`, `PID: 1`, the EL0 syscall path, and the successful positive-length kmsg write jointly prove userspace execution. This is not a bootloader splash, a kernel thread, or a string copied into the image.
- `Tainted: G W` predates the self-test: the boot already had warnings such as GICv3 translation. The final `pstore … error (-28)` is ENOSPC when the already-full console ring tried to append panic text; all critical self-test markers, the panic reason, and the call trace were already captured.
- Raw pmsg is 65,524 bytes, SHA-256 `637f33143d7221725c2d6658b19c23b42239d9eaf23a284ac7ff0fbaa0c71e4d`. It decodes to setup 8/8, R1..R8, watermark 4096, and **1644/1644 symbolizable trace entries**. The last eight include `console_on_rootfs_done`, `kernel_init_freeable_returned`, `async_synchronize_full_done`, and `about_to_run_init`. The latter three are new relative to T44 and show the kernel passed the launch boundary rather than merely reaching its hook.
- Raw expdb is 20,971,520 bytes, SHA-256 `4be73d14b5419d275dcd2f0489404478225f4a00ded54d909313974b7f97e570`. It retains LK load records for `kernel_sz=0x00a6f8fd`, boot mode 0, and occurrences of the three flags. It also contains earlier rounds; analyze by timestamp/offset, not by searching for any stale string in the whole partition.
- After capture the original backup was restored and read back as `70b75d62…a80721`; recovery `4d39e59f…` and vbmeta `0038b749…` stayed unchanged, and temporary `/cache` images were removed. The device is back in its original r48 recovery boot state, not running Android on 6.12.

## 8. Known defects, workarounds, and unfinished work

| Area | Fact | Consequence / follow-up |
|---|---|---|
| ARM PMU/PMUV3 | T40 entered `armv8_pmu_driver_init` and did not advance; disabling in T41 passed it | perf/hardware counters unavailable; internal probe/registration cause still unknown, not fixed |
| CPU_IDLE | T41 ended at `cpu_latency_qos_init`; disabling `CPU_IDLE` in T42 passed it | cpuidle and `/dev/cpu_dma_latency` unavailable; misc/device registration or wake path needs root-cause work |
| Unused clock/PD/regulator cleanup | T42 stopped in `clk_disable_unused`; T44 used standard ignore boot flags | May keep hardware powered and raise energy use; restore cleanup after driver/DT correctness is improved |
| Other boot warnings | GICv3 `gic_irq_domain_translate` WARN, pinctrl `-EINVAL`, duplicate clock ID, SPI/CPUfreq clock lookup failures, etc. | Did not prevent reaching EL0, but real peripherals/interrupts need repair |
| Android storage/display/audio/modem | No system/userdata mounts or Android HAL validation yet | EL0 is not a daily-usable Android system; bring up each subsystem with evidence |
| Startup display artifacts | Black screen or pale-blue vertical stripes, cause unknown | Correlation with T42 `fb_logo_late_init` is not proof; dedicated DRM/DSI/panel/framebuffer investigation needed |
| Minimal init is not Android | T45 runs only our static ELF | Next build safe read-only probes or audited staged userspace; vendor init with writable fstab needs caution and approval |
| Device/build specificity | One maintainer test phone and one `#54` build | Other hardware revisions, unlock/recovery states, or configs are not guaranteed to match |

## 9. Reproducing and developing further

### 9.1 Prerequisites

- Your **own** unlocked Redmi 9A / MT6762G test device, after reading the safety rules and with a verifiable boot backup and recovery plan. Hardware is not required for QEMU regression.
- A separate AOSP ACK `android16-6.12` tree. It is large and not contained here; [`../kernel/`](../kernel) carries board DTS/driver materials and [`../patches/`](../patches) the instrument. The build tree must already include the earlier board support, `.config`, and prepared build helpers. Prefer a disposable copy.
- Ubuntu-24.04 or equivalent with Python 3, GNU make, Ubuntu clang 18.1.3, LLD 18, binutils, and dtc. The final builds intentionally used default `/usr/bin/clang`; putting a different toolchain first may mismatch compiler metadata in `vmlinux`.
- QEMU self-test additionally needs `qemu-system-aarch64`, `aarch64-linux-gnu-as`, `aarch64-linux-gnu-objcopy`, and `fdtput` from device-tree-compiler. Run the Python harness under Linux/WSL, not bare Windows Python, because it invokes those host tools.

### 9.2 Build a persistent-trace kernel equivalent to the #54 configuration

```bash
# inside a disposable, already configured ACK 6.12 work tree with board patches
bash /path/to/dandelion-6.12/scripts/build-t42.sh /path/to/ack-6.12-work
# outputs in work tree: arch/arm64/boot/Image.gz, dts/mediatek/dandelion.dtb, System.map, .config
```

- `build-t39.sh` installs T39/T40-compatible instrumentation and enables the basic config set. `build-t40.sh` installs the persistent trace for the first time. `build-t41.sh` adds `ARM_PMU`/`ARM_PMUV3` disable. `build-t42.sh` also disables `CPU_IDLE`; its `#54` output is the kernel reused by T44/T45. Build numbering depends on tree state and build count: correlate by banner, config, compiler, and `System.map`, not number alone.
- Scripts enable built-in `COMMON_CLK_MT6765 MEDIATEK_WATCHDOG PINCTRL_MT6765 MTK_PMIC_WRAP MFD_MT6397 REGULATOR_MT6357 MMC_MTK MTK_SCPSYS_PM_DOMAINS SERIAL_8250_MT6577 MTK_TIMER PSTORE PSTORE_RAM PSTORE_CONSOLE` and disable `MTK_RAM_CONSOLE_EARLY MTK_SPLASHLOG MTK_KMSG_DUMP` to avoid fixed-address consoles overlapping pstore. Do not ignore config verification failures.
- `scripts/analyze-initcalls.py <vmlinux> <System.map>` studies the expected order. `scripts/decode-bringup-ladder.py <pmsg-or-console> --symbols <System.map>` decodes captured records. Trace decoding requires `T39ALGN`, `T40T`, and a valid published count; T39 records return no per-initcall list.

### 9.3 Build the T45 minimal ELF and initramfs offline

```bash
clang --target=aarch64-linux-gnu -O2 -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -fno-unwind-tables \
  -fno-asynchronous-unwind-tables -fno-pic -fno-pie -nostdlib -static \
  -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096 \
  scripts/user-selftest-init.c -o t45-miniuser-init.elf
llvm-readelf -h -l t45-miniuser-init.elf   # expect ELF64 AArch64 EXEC, no INTERP/DYNAMIC
python3 scripts/pack-miniuser-boot.py \
  <t44-derived-boot-without-rdinit.img> t45-miniuser-init.elf \
  --prefix t45-miniuser --boot boot-t45-miniuser.img
```

`pack-miniuser-boot.py` replaces the ramdisk regardless of vendor content, but the **template must already use the same kernel, the three ignore-unused flags, and no `rdinit=/nonexistent`**. `scripts/rewrite-boot-main-cmdline.py` performs that cmdline rewrite; the reported T45 candidate came from this combination. Kernel, cmdline, ramdisk, and DTB all affect the final hash. A locally reproduced image is not flashing authorization.

### 9.4 QEMU EL2 offline regression

```bash
python3 scripts/qemu-t39.py out/boot-t45-miniuser.img out/qemu-final --memory 6G --userspace-selftest
```

- Default mode has no custom initramfs and expects the traditional diagnostic run through setup/ladder/trace to `console_on_rootfs_done`, followed by the intentional VFS panic.
- `--userspace-selftest` reads the new ramdisk from boot, loads it at `0x51b00000`, publishes `linux,initrd-start/end` in FDT `/chosen`, and only in this mode removes the emulator harness's own `rdinit=/nonexistent`. It asserts the three T45USER lines, a positive kmsg write return, PID1 panic, and trace ending `about_to_run_init`.
- QEMU may duplicate serial lines and its loader stub reports kernel image misalignment; the final `result.txt` PASS is authoritative for the emulator harness. That stub is absent on hardware. Emulator success cannot replace hardware validation, and neither proves Android userspace works.

### 9.5 Hardware evidence principles in brief

Only an explicitly approved boot write; verified backup and hashes; device-side candidate hash; readback; confirm recovery/vbmeta unchanged. A reboot that returns directly with the previous pstore hash is not a run. A new hardware round needs fresh console/pmsg plus LK expdb evidence of loading the exact image size with boot mode 0. Preserve raw pmsg, console, expdb, and System.map; restore boot before analysis. [`15-flash-safety.md`](15-flash-safety.md) is authoritative.

## 10. New or updated files and ways to contribute

| File | Purpose/status |
|---|---|
| `README.md` | Rewritten bilingual project landing and status through T45 hardware EL0 |
| `docs/17-bringup-report.md` | This detailed bilingual report and handoff |
| `CONTRIBUTING.md` | New bilingual contributor guide: safety, evidence, style, workflow |
| `docs/16-t32-ladder-fdt-fix.md` | New Chinese archival laboratory notebook, T31–T45, most detailed raw history and hashes |
| `patches/bringup_ladder.c` | Aligned early marks, persistent trace, watermarks; GPL-2.0 SPDX |
| `scripts/install-bringup-ladder.py`, `scripts/install-t40-trace.py` | Install instrumentation into an explicit disposable ACK tree with anchor/hash guards against silent overwrite |
| `scripts/build-t39.sh` … `build-t42.sh` | Round-by-round config/build helpers; t42 yields the final #54-style kernel |
| `scripts/analyze-initcalls.py`, `scripts/decode-bringup-ladder.py` | Offline initcall table and T39/T40 pstore decode/symbolization |
| `scripts/pack-boot-v2.py`, `scripts/append-boot-cmdline.py`, `scripts/rewrite-boot-main-cmdline.py` | Kernel-only repack, historical T43 negative-result extra append tool, main-cmdline rewriter. **Do not expect append-to-extra to work on this LK** |
| `scripts/qemu-t39.py` | QEMU EL2 harness with optional custom-initramfs T45 self-test mode |
| `scripts/user-selftest-init.c`, `scripts/pack-miniuser-boot.py` | Libc-free EL0 self-test and newc/gzip/boot-v2 ramdisk repacker |
| `scripts/read-bringup-ladder.sh` | Device-side read-only capture/diagnostic helper; historical pstore/kprobe paths, not a write tool |
| `docs/11-current-status.md`, `docs/14-round7-observation-solved.md` | Freshness/correction banners on older notes while preserving history |
| `scripts/make-defconfig.sh` | Correct real Kconfig symbols `MTK_SCPSYS_PM_DOMAINS`, `MEDIATEK_WATCHDOG` |

ELF, gzip, boot images, raw pstore/console/expdb, and `System.map` under local `out/` are ignored by `.gitignore`. They are maintainer-side evidence artifacts, not committed downloads. Re-run the documented tools on your own build, but do not upload vendor firmware, personal backups, unredacted private logs, or large binaries in PRs.

**Suggested priorities:**

1. **P0, falsifiable root causes:** re-enable ARM_PMU, CPU_IDLE, and clock/genpd/regulator cleanup one variable at a time on branches, with trace and panic stacks. Replace workarounds with real support.
2. **P1, platform drivers:** audit the GICv3 translation WARN, pinctrl, duplicate clock ID, SPI/CPUfreq missing clocks; establish whether storage hosts actually probe before attempting mounts.
3. **P2, display:** black/blank or striped boot is a separate investigation across LK handoff, panel timing, power, clocks, and DSI. Do not guess by repeatedly flashing boot.
4. **P3, controlled userspace toward Android:** extend harmless static diagnostic init for read-only device inspection, then audit/adapt vendor first-stage init and fstab. Never execute a userspace that may write userdata/metadata/cache without informed authorization and backups.
