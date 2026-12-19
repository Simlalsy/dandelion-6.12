# 第 8 轮及后续：从 T31 仪器修正到 T45 真机 EL0 的实验编年档案

> **Bilingual archival abstract / 双语档案摘要**
>
> **中文：** 本文最初是 T31/T32 的仪器 bug 分析，随后按时间顺序追加了 T33–T45 的构建、离线负对照、真机取证、恢复、原始日志哈希和更正。**最终结果（2026-12-19 23:46 UTC+8）：T44 在真机完成全部 initcall，T45 由 Linux 6.12 在 MT6762G 上进入 EL0 并运行自有静态 init，留下三条 `T45USER` 标记、EL0 系统调用栈和 1644 条持久 trace。** 这仅是内核核心＋最小内存态用户态的证据，不是 Android 框架或桌面已启动。请把本文当历史实验档案；面向贡献者的当前摘要、机制综述、限制、复现步骤见 [`README.md`](../README.md) 与 [`17-bringup-report.md`](17-bringup-report.md)，文首旧句“T32 已构建、尚未刷入”仅描述当时。
>
> **English:** This document began as the T31/T32 instrumentation-bug analysis; later sections were appended chronologically with builds, offline controls, hardware captures, restoration, raw hashes, and corrections through **T39–T45**. **Final result (2026-12-19 23:46 UTC+8): T44 completed all kernel initcalls on hardware; T45 entered EL0 on MT6762G and ran our own static init, producing three `T45USER` markers, an EL0 syscall backtrace, and a persistent trace of 1644 resolved entries.** This proves the core kernel plus a minimal memory-only userspace, not an Android framework or launcher. Treat this file as the historical laboratory notebook. For the contributor-facing summary, mechanisms, caveats, and reproduction, read the bilingual [`17-bringup-report.md`](17-bringup-report.md) and [`README.md`](../README.md); the old “T32 built but not flashed” statement below describes only that early moment.

日期：2026-12-19 晚（下文第 1–19 节为早期 T32 阶段记录；第 20 节起为后续真机推进）。**以下旧结论“T32 已构建、尚未刷入；不宣称 6.12 已在手机上启动”仅为档案原文；最终 T45 真机结果见第 25 节与双语报告。**

## 1. 确证的仪器 bug：进度梯改坏了 FDT 指针

T31 的 R0 写内存代码插在 `arch/arm64/kernel/head.S` 的 `primary_entry` 最前面，但用了 `x0`、`x1`、`x2`、`x3` 做地址、数据和循环计数。

这不是可以随便用的临时寄存器：

- arm64 启动协议由引导者把 **FDT 物理地址放在 `x0`**。
- 上游 `preserve_boot_args` 的第一条有效指令是 `mov x21, x0`，然后把 `x0..x3` 存进 `boot_args`。
- 旧进度梯在调用它之前把 `x0` 改成了 SRAM 地址 `0x0010e800`（写 MRDUMP cblock 的那段），`x1/x2/x3` 也全部被改写。
- 因此即便 CPU 执行到了 `primary_entry`，内核保存的 FDT 也是错的。后续在 `__primary_switched` 使用 `x21` 时必然偏离正常启动路径，**所有真正的 initcall 梯级 R1..R7 都不可能按预期到达**。

这解释了为什么 T31 只能被设计为验证“第一条指令是否执行”，不能用来判断内核死在哪一级。旧 T31 的 `/sys/fs/pstore` 与 expdb 没读到 `R0HEAD` 仍然只能说明“没有取得新证据”，不能反推内核没执行。

另外核对了 `early_initcall`：在这个内核里它是独立的 pre-SMP 级别，先于 `pure/core/postcore/arch/subsys/device`，所以 `ladder_base` 在 R1 初始化、供后面梯级使用是成立的；早先怀疑的第二个 bug **不成立**。

## 2. T32 的修正

`out/t32-ladder-head.patch`、`out/t32-bringup_ladder.c`、`scripts/install-bringup-ladder.py` 是修正后的仪器：

- 入口写内存只用 `x9..x12`，完全不写 `x0..x3`；写完 `dsb sy`，再调用原来的 `record_mmu_state`、`preserve_boot_args`。
- `drivers/misc/bringup_ladder.c` 改用 `ioremap_cache()` 映射这段普通 DRAM，并通过 `writeq()` 写后续梯级。
- 梯级：R0=`R0HEAD`（进入 `primary_entry`），R1=`R1ERLY`（early initcall，SMP 前），R2=`R2PURE`，R3=`R3CORE`，R4=`R4POST`，R5=`R5ARCH`，R6=`R6SUBS`，R7=`R7DEVC`。未单独标记 fs/rootfs 与各级 sync 子级。

### 构建核验

工具链 Neutron clang 24；`make ARCH=arm64 LLVM=1 -j$(nproc) Image.gz dtbs` 返回 0。

| 产物 | 大小 | SHA-256 |
|---|---:|---|
| `out/Image-t32-fdtsafe.gz` | 10,888,522 | `738c8398fbe31bd87eb13d28a97cc672fd321fa295ce7b4159383d6ac2ccbf3e` |
| `out/boot-t32-612-ladder-fdt.img` | 12,441,600 | `afc109321bd88d2239ce95a3e3d208813052597a77fb5d2301ef681289cd3530` |

- `Image.gz` 解压后 30,472,200 字节，与 `Image` 逐字节相等；SHA-256 与刷入目标的校验见上。
- 配置复核：`ARM64_VA_BITS=39`、`ARM64_PA_BITS=48`、`ARM64_VA_BITS_39=y`、`ARM64_PA_BITS_48=y`；`RANDOMIZE_BASE` 未开启。
- `System.map`：`primary_entry=ffffffc0816660a0`，七个 `ladder_*` 与七个对应 `__initcall` 都进入 `vmlinux`。
- 反汇编确认入口只写 `x9..x12`，`x0` 从入口保持到 `bl preserve_boot_args` 未动；`ladder_early` 调用 `ioremap_prot` 或 RAM 的直接映射并写偏移 `+0x14`（R1 槽）。

T32 boot image 使用与 T31 完全相同的官方配件和 cmdline，只替换内核，以隔离仪器修正：

- 官方 `out/official-unpack/{dtb,ramdisk}`：dtb 126,985 字节，ramdisk 1,419,332 字节。
- header v2 / page 2048；cmdline 在官方基线上仅追加 `rdinit=/nonexistent panic=0`，让内核走到 init 后留下失败判据。
- `unpack_bootimg` 已回读核对 kernel_size、两个配件大小及完整 cmdline。

## 3. 如何读回 T32 标记

先看 pstore：上游 ramoops 的 pmsg 子区就是一个 `persistent_ram_buffer{sig,start,size,data[]}`。T32 写的是 `sig='DBGC'`、`start=0`、`size=64`、8 个 8 字节槽，和 6.12 `fs/pstore/ram_core.c` 的校验一致（有效签名是 `0 ^ PERSISTENT_RAM_SIG`，即 `DBGC`）。

已确认之前 expdb 的 pstore 镜像哈希在 C1/T30/T31 三次完全相同（SHA-256 base64 `g3Q/1QQyhN+YiuG+2Bv3gf85Igq2WK9Q+izHZBXPLvM=`），仍是 C1 的旧记录，**T30/T31 都未产生新转储**。因此 T32 的重点是：重启进入 recovery 后立即看 `/sys/fs/pstore/pmsg-ramoops-0`；若能 boot 的 r48 recovery 自身挂载 ramoops，它应在重写该区前把旧的 64 字节保存出来。

**读回只走 pstore 前端。** 18:31 后设备再次上线为同一个 r48 recovery，实跑核实：

- r48 内核的 `/sys/module/pstore/parameters/backend` 为 `ramoops`，`/dev/pmsg0` 存在；`/sys/module/ramoops/parameters` 给出 `mem_address=0x47c90000`、`mem_size=0xe0000`、`console_size=0x40000`、`pmsg_size=0x10000`、`record_size=4096`、`ftrace_size=4096`。
- `/proc/iomem` 显示直接映射的 System RAM 在该处被挖空：`40000000-47c7ffff` 与 `47dd0000-6fffffff`，而 `47c90000-47d6ffff` 是独立的 `persistent_ram` 资源。`/proc/vmallocinfo` 证实 r48 的 active 映射是 `persistent_ram_new… ioremap`：console 物理 `0x47d1f000` 长 266240，pmsg 物理 **`0x47d60000` 长 69632**。因此 T32 的头地址选对了，但该区不在这台 vendor 内核的线性映射中。
- 实跑校准了 kprobe：`tracefs` 可挂载，`__arm64_sys_write` 可探，能读 `@memstart_addr`、`@jiffies` 等；实测 `memstart_addr=0xfffffff540000000`。vendor VA39 的 `PAGE_OFFSET=0xffffffc000000000`。对普通 System RAM（如物理 `0x40000000`、`0x40080000`）按 `VA=((PA-memstart_addr)|PAGE_OFFSET)` 读取得到非零真实数据，证明取数接口与公式有效。
- 但同一公式算出的 pmsg/console 线性别名（如 `0xffffffcb07d60000`）读到全零；结合 iomem 空洞，这是 **fault/未映射返回 0，不是该区真实内容**。因此先前“pstore 为空就用 kprobe 读线性别名”的备用方案**作废，不能据此判断标记不存在**。
- `/sys/fs/pstore` 在当前 r48 启动时为空是符合预期的：本次启动开始前该区没有可恢复的旧记录。为验证 pstore 写入面，向当前运行的 `/dev/pmsg0` 写了一条无害的 `R48_PMSG_PROBE_20261219`（返回 0），它只属于当前 r48 启动缓冲，未重启、未刷写。下一次加载 ramoops 时旧记录应出现在 `/sys/fs/pstore/pmsg-ramoops-0`；是否真正出现留待 T32 实测。

修正后的读取工具：

- `scripts/read-bringup-ladder.sh pstore`：只读列出 `/sys/fs/pstore` 并把每个旧记录前 128 字节 hexdump；这是支持的梯子读回方式。其 `memstart`/`peek` 模式仅是已验证的 kprobe 内存诊断，仅适用于直接映射符号/RAM，不用于读保留的 pmsg 区。
- `scripts/decode-bringup-ladder.py <pmsg-ramoops-0副本>`：pstore 旧的 pmsg 文件应是 64 字节纯槽位载荷（`R0HEAD…`），脚本也接受带 12 字节 `DBGC` 头的 76 字节原始记录。已用两种合成输入自检通过；真实 T32 文件尚未产生。
- 如 T32 重启后 pmsg 文件仍为空，只可下结论“pstore 前端没有交付旧记录”，尚不能区分 LK 没交接、6.12 没到入口、或 r48 的 ramoops 初始化/格式不匹配；需要另找其 ioremap 虚拟地址或第二个独立指示通道，不能再把裸线性地址的 0 当作空白。
- 运行期间曾临时将 `/proc/sys/kernel/kptr_restrict` 从 2 设为 0 尝试显示 vmalloc 地址，发现 r48 返回的仍是不可用哈希值后已恢复为 2；未持久修改系统设置。

## 4. 离线动态验证：QEMU Cortex-A53 对照（不是实机结果）

Ubuntu-24.04 的 WSL 中临时安装了 QEMU 8.2.2（原件在 Windows 侧，供离线校验）。命令骨架：`qemu-system-aarch64 -machine virt -cpu cortex-a53 -smp 1 -m 512M -nic none -display none -kernel <raw Image> -append "console=ttyAMA0 earlycon=pl011,0x09000000 ignore_loglevel loglevel=8 rdinit=/nonexistent panic=0"`，RAM 为 `0x40000000..0x5fffffff`，含梯子地址 `0x47d60000`；用 QMP `pmemsave` 直接转储 64 KiB 物理内存。QEMU 只用于验证通用 ARM64 入口/初始化仪器，不模拟 MT6765 外设，也不证明手机 LK 能交接。

1. **原 T32 设备候选直接启动**：PL011 输出真实的 `Linux version 6.12.97 … #27 …`，走到 `start_kernel → console_init`。随后真机专用 `mtkrc_init` 对 QEMU 普通 RAM 做 `ioremap` 触发 WARN，继而在 `sp_clear` 出现同步外部 abort；这是无条件访问手机固定地址的观测驱动与 virt 平台不兼容，不是入口或配置失败。至少证明修正后的 `x0/FDT` 在 T32 上能被正常解析。
2. **只为 QEMU 构建的验证变体**：与 T32 同源码，只把 `CONFIG_MTK_RAM_CONSOLE_EARLY` 与 `CONFIG_MTK_SPLASHLOG` 关掉，其他不变。原 `mtkrc`/`splashlog` 是直接进 `.initcon` 的手机专用 console，`initcall_blacklist` 对它们无效，所以用重编隔离。其 raw Image 在 `E:\9a\work\qemu-t32-virt-Image`，SHA-256 `1c3867a7…cb9241`，**不是给手机的刷机镜像**。
3. **T32 变体读取结果**（轮询到 R7 后转储）：`out/qemu-t32-selftest-result.txt`、`out/qemu-t32-selftest-ladder.bin`、`out/qemu-t32-selftest-serial.log`。物理内存前 12 字节是 `DBGC, start=0, size=64`，数据槽完整为 `R0HEAD / R1ERLY / R2PURE / R3CORE / R4POST / R5ARCH / R6SUBS / R7DEVC`。因此修正后的 `head.S`、写回映射、early/pure/core/postcore/arch/subsys/device 各级写槽均在真实 ARMv8.0-A（QEMU 模拟 cortex-a53）上工作。
4. **旧 T31 负对照**：把原来的 `out/Image-612ladder.gz` 在同一 QEMU 直接运行，串口 0 字节；QMP 转储只见 `DBGC,start=0,size=64` 和 `R0HEAD`，R1..R7 全空，CPU 停在异常路径。这动态证实旧仪器确实写到了入口，但随即因破坏启动参数而无法继续。保存于 `out/qemu-t31-selftest-result.txt`、`out/qemu-t31-selftest-ladder.bin`、`out/qemu-t31-selftest-serial.log`（空）。

验证后已恢复 `CONFIG_MTK_RAM_CONSOLE_EARLY=y`、`CONFIG_MTK_SPLASHLOG=y` 并重新编译 WSL 源码树（带新时间戳的重编摘要 `b6dc59eb…`，所以与设备候选存档 `738c8398…` 不必逐字节相同）。真正的 T32 手机候选仍是最初校验通过的 `out/boot-t32-612-ladder-fdt.img`，待实机验证。

## 5. 设备与安全边界

- 17:53–17:58 的只读实测：在线设备唯一匹配 `E:\9a\work\skyward-dandelion-recovery-r48.img`（SHA-256 `4d39e59f…`）；运行属性含 `ro.skyward.builder=Simlalsy` / `ro.skyward.original_author=kirklin` / `ro.skyward.port=dandelion`，用户也明确说明当前是非原厂内核、系统、recovery，不能凭 uname/MIUI 字段认作原厂。当时 boot 分区哈希 `28fe4c9c…`、vbmeta `0038b749…` 与本地已知旧镜像不同，尚未映射到具体版本。
- r48 recovery 的 `uid=0`、`u:r:su:s0` 是 recovery 自身可用的 root；它不能证明 Android 系统的 root 状态。`/data/adb` 为空只说明当时的可见线索，不作系统 root 最终结论。
- 18:31 起设备重新上线为同一 r48 recovery（root shell、boot `28fe4c9c…`、recovery `4d39e59f…`、vbmeta `0038b749…`）。已把 boot 完整只读备份为 `out/boot-pre-t32-28fe4c9c.img`：`67,108,864` 字节，SHA-256 `28fe4c9cceaaaaedd79d381988c9f060f030bd0c2fde19875565228feac99611`，与设备分区逐字节哈希一致。adb `exec-out dd` 的 82 字节 stderr 统计尾巴只在本地备份文件中裁掉，未写设备。
- 后续实机动作与结果见第 6 节。T32 在 Ubuntu-24.04 WSL 中构建（默认 Ubuntu-22.04 的 VHDX 缺失，勿误判源码丢失）；只写 boot 的分区边界仍必须遵守。

## 6. T32 首次实机刷入与取证（2026-12-19 18:49–19:12，待本文件更新时点）

用户明确授权“只向 boot 分区写入 `out/boot-t32-612-ladder-fdt.img`，读回校验后重启取证；不改 recovery 或其它分区”。执行结果：

1. 写入前重新核对设备 boot `28fe4c9c…`、recovery `4d39e59f…`、vbmeta `0038b749…`；本地备份和 T32 摘要一致；把 T32 推到 `/cache/boot-t32-612-ladder-fdt.img` 后远端 SHA-256 也为 `afc10932…`。
2. `E:\9a\work\flash-t32-boot.sh` → `/cache/flash-t32-boot.sh`：仅用 `dd bs=2048 count=6075` 写 `/dev/block/by-name/boot` 共 12,441,600 字节，`sync` 后读回同长度，SHA-256 为 `afc109321bd88d2239ce95a3e3d208813052597a77fb5d2301ef681289cd3530`，日志 `out/t32-flash-and-readback-20261219.txt`。写后 boot 全分区哈希变为 `9dd6b6f3…`（新内核前缀 + 原尾部），recovery 与 vbmeta 哈希保持原值。
3. `adb reboot` 后约 120 秒未枚举到 adb；随后 USB 重新出现，adb 以 r48 recovery 上线。运行内核仍是 r48 4.19，`ro.boot.mode=recovery`、`ro.boot.bootreason=reboot_longkey`。启动原因字段记录为长按按键进入 recovery，不能当作 LK 自动 failover 或内核异常转储的证据。
4. r48 重进后 `/sys/fs/pstore` 仍为空。**该空结果不能证明 T32 没执行**，因为上一轮向 r48 `/dev/pmsg0` 写入的 `R48_PMSG_PROBE_20261219` 此次也未被暴露为 pstore 文件；同时当前 r48 的 pmsg ring 从头增长到约 20–26 KB，旧的 64 字节槽位已被当前启动的 tombstone/USB 日志覆盖。
5. 设备仍在线于 r48 recovery，boot 目前仍为 T32 派生哈希 `9dd6b6f3…`，recovery 仍为 `4d39e59f…`。原始 boot 备份保持 `28fe4c9c…`，可用于只写 boot 的恢复；截至此记录尚未恢复，也没有刷写 T33。

**T32 实机结论：证据不确定。** 已证明镜像正确写入 boot；尚无 pstore 输出可判定 LK 是否把执行权交给 6.12、或内核是否到达任一梯级。不能把 r48 的 `reboot_longkey` 和空 pstore 当成失败定论。此前 6.12 候选在 T1–T22 的循环重启记录仍不能与本次直接归因；入口修复后的 T32 尚未获得有效硬件观测。

## 7. 从 r48 映射取数的实际能力与边界（18:54–18:59 验证）

- r48 vendor ramoops 的静态上下文可用 kprobe 读：符号 `oops_cxt` 偏移 `+0x18` 为 `mprz` 指针（本次启动实例 `0xffffffdbf7975180`）；读该 `persistent_ram_zone` 的前几个 qword 得 paddr `0x47d60000`、size `0x10000`、`vaddr=0xffffff80081d0000`、`buffer=同上`、`buffer_size=0xfff4`。
- 之后按这个**实际 ioremap vaddr**（不是由 memstart 推的线性地址）做 kprobe fetch，能读到活动 pmsg 的 `DBGC` 头及当前日志。分块读得 `out/r48-mprz-ioremap-dump-20261219.bin`（20,720 字节），内容是 r48 本次启动的 `tombstoned`、USB/adb、avc 等日志，未找到 `R48_PMSG_PROBE` 或任何 T32 梯级标签。读时 ring 的 start/size 还在增长（跨页读期间头部从 20,706 变 21,476），因此该文件只是活动 ring 的近似转储，不能用于精确长度解析；它证实 r48 的当前 ring 覆盖了旧槽位。
- 在 `mprz` 对象偏移 `+0x68` 读到 `0xffffffdbf7975380`，`+0x70` 读到 `0x40`（64）；对照 vendor `persistent_ram_zone` 布局，这对应 `old_log` 与 `old_log_size=64`。再读该指针地址得到的首 64 字节是 `tones: No such file or directory…tombstoned` 一类已释放/复用的 slab 数据，**不是可靠的旧快照**。vendor pstore 启动扫描会将旧记录交付给文件系统，文件随后可被清理/释放，因此该指针及 size 不能单独证明旧内容为 T32。相关观察保存于 `out/r48-mprz-struct-20261219.txt`、`out/r48-mprz-old-log-20261219.txt/.bin`。此项尚待进一步静态确认，未用其作结论。
- 结论：消息中真实 ioremap 地址的取数已验证，但需要在 r48 消费/覆盖前保存旧记录，或使标记在 r48 写入前缀后仍留在尾部。

## 8. T33 尾部持久水印：离线验证完成（实机结果见第 10 节）

为绕开 r48 启动即重置 pmsg 且 old_log 快照指针内容疑似已释放/复用的问题，在 T32 基础上改 `drivers/misc/bringup_ladder.c`，构建并做了 QEMU 动态验证：

- 保留 T32 的 FDT-safe 入口、`DBGC` 头、八级 `R0HEAD…R7DEVC` 写槽；在 `ladder_early` 映射后、声明 R1 后，将 pmsg 区偏移 80 至 65535 按 8 字节槽填充标记 `D333MARK`（`LADDER_MARK=0x4b52414d33333344`），`dsb sy` 后把缓冲区的 `size` 写为 `0xfff4`（65524），与 r48 实测 `buffer_size` 一致。偏移 0..79 的签名、start、size 与 8 个槽保持不变；最后一个写入槽是偏移 65528，覆盖 `65528..65535`。
- 设备候选 `out/Image-t33-watermark.gz`：10,888,510 字节，SHA-256 `ad34860fa190f10477dbfe590080cecc86813cb3864c00285a3af438ab501c5e`。打包为 `out/boot-t33-watermark.img`：12,441,600 字节（6075×2048），SHA-256 `ee5b4b9676dcb9fbbb5029243f3b23a2b82580ec0926643430e281952296c9ba`。使用与 T32 相同的已验证工具 `E:\9a\ADB\mkbootimg.exe`、原厂 ramdisk/DTB、地址偏移、header v2 与 cmdline（仅追加 `rdinit=/nonexistent panic=0`）；读回核验 2048 偏移起的压缩内核 10,888,510 字节与 `Image-t33-watermark.gz` 逐字节一致，T33 与 T32 的 header 关键字段一致。源码副本 `out/t33-bringup_ladder.c`。T32 存档未改动。
- **QEMU 动态结果（不是硬件结果）**：与 T32 同样，只为 QEMU 临时关闭 `MTK_RAM_CONSOLE_EARLY` 与 `MTK_SPLASHLOG`，编出临时 raw Image `E:\9a\work\qemu-t33-virt-Image`（SHA-256 `f74d0d2b1024dfd025da6e0ef29c49b0f0a6b87d92d227fb930cb4aca3b842e3`；不是手机刷机镜像）。在 QEMU 8.2.2 virt/cortex-a53/smp1/512M、TCG 下用相同 `console=ttyAMA0 … rdinit=/nonexistent panic=0` 运行，PL011 输出构建 `#31 … Sat Dec 19 19:17:11 CST 2026`，轮询到 R7 后以相对路径 `pmemsave 1205207040 65536 qemu-t33-selftest-ladder.bin` 精确转储 64 KiB。报告 `out/qemu-t33-selftest-result.txt`、原始数据 `out/qemu-t33-selftest-ladder.bin` 65536 字节、串口 `out/qemu-t33-selftest-serial.log` 11,747 字节。
- 采样时物理内存原始内容：`sig=b'DBGC'`、`start=0`、`size=65524`；R0..R7 为 `R0HEAD/R1ERLY/R2PURE/R3CORE/R4POST/R5ARCH/R6SUBS/R7DEVC`；偏移 80 起到 65528 每 8 字节共 **8182/8182** 个槽全部为 `D333MARK`，首尾均验证，bad=0。该测试只证明驱动在模拟 Cortex-A53 上运行的写入行为与布局，且不经过 LK/r48/MT6765 ioremap，因此不等价于手机结果。先前误把转储长度取成 69,632 字节，越过 64 KiB 区域多出的 512 字节零被错计为坏槽；已按准确 65,536 字节重跑并更正，现报告是修正后的结果。
- 验证后从 `/root/t33.config.backup` 恢复真实配置并重编：`MTK_RAM_CONSOLE_EARLY=y`、`MTK_SPLASHLOG=y`、`ARM64_VA_BITS_39=y`、`PSTORE_PMSG=y`、`PSTORE_RAM=y`；带新时间戳的重编摘要 `156cffe8…` 与已存档设备候选 `ad34860f…` 不必逐字节相同。设备候选始终是 `ad34860f…` / boot `ee5b4b96…`。截至记录 T33 **未刷入任何手机分区**；手机仍为 r48 recovery，boot 仍为 T32 派生哈希 `9dd6b6f3…`。
- 下一轮设计预期（待实机验证）：如果 LK 交接且 T33 到达 `early_initcall`，即使 r48 重置并重写 pmsg 前缀，未使用尾部应保留大量 `D333MARK`，可从 `oops_cxt->mprz->vaddr` 的 kprobe 映射扫描尾标；若支持 pstorefs，则旧的 65524 字节记录也应包含前缀梯级与水印。若未见尾标，只能说明 T33 的 `ladder_early` 未成功执行（LK 未交接、更早崩溃、ioremap 失败或整区被清等），需进一步区分，不能直接断言具体原因。

## 9. MCP 公开线索与下一轮验证方向

用户要求使用酷安 MCP 搜索。只读调用 `search`/`get_feed`/`get_replies` 的结果与公开仓库核对如下（社区内容为线索，不等于已复验事实）：

- 动态 `75578964`（Simlalsy，2026-12-12 23:05:40，0 回复）：只写“尝试移植 6.12 内核失败 github：`https://github.com/Simlalsy/dandelion-6.12`”。正是当前移植上游；作者未公开根因或调试记录。
- 动态 `38612495`（2022-08-22，超频内核 dandelion，vendor Q/Android10 范围）与 `37559895`（2022-07-15，Alps 4.9.200 64 位、Android10 vendor）是早期不同基线，只能作设备资料，不能直接当 6.12 解法；`38612495` 评论提到作者 Simlalsy 自己承认在 MIUI Android10 以外兼容性有限。
- 动态 `75198370`（a12bbb，2026-11-21）：红米 9A MT6762G / PowerVR GE8320 的**主线 Linux 7.1** GPU 移植求助；报告 MIPS 固件启动、KCCB、POW 握手问题，仓库迁移到 `https://github.com/plmzaq2112/silex-linux-dandelion`（原 `linux-7.1-mt6765-dandelion`）。这是 mainline Linux，不是 Android ACK 6.12，也不是可直接替换的 Android GST。
- 读取 `silex-linux-dandelion` 公开 master（2026-12-16 push）：README 称 v0.2.0 2026-12-14，主线 7.1 的显示/触控/音频/背光/按键/GPU/Mesa/Wayland 等在该机工作并有 Ubuntu24.04 rootfs；说明 dandelion 的 LK 可交接现代主线内核，但成功镜像使用它自己的 ramdisk、配置与打包，不可直接推出我们的 6.12 boot 可启动。公开树中 `archive/boot-experiments/build-boot-r24.sh` 的 cmdline 为 `bootopt=64S3,32N2,64N2 kpti=off ignore_loglevel log_buf_len=4M fbcon=font:TER16x32 console=tty0 panic=0 ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000 ramoops.console_size=0x40000 ramoops.pmsg_size=0x10000`；打包调用私有 `pack_boot_mainline.py` + 原厂 `boot-7.1-dandelion-r96-android64-log.img` 模板 + `Image.gz` + busybox initramfs + `r96-gpu.dtb`。该脚本是较早 r24 历史记录，最新 r96 打包脚本未在公开树中找到（本地抓取 `E:\9a\work\mcp-clues\`，仅线索副本）。
- `kernel/configs/dandelion-7.1.config` 与当前 T32 的关键差异：主线成功配置 `ARM64_VA_BITS_48=y`、`ARM64_VA_BITS=48`、`ARM64_PA_BITS_48=y`、`RELOCATABLE=y`、`RANDOMIZE_BASE=y`、`CMDLINE=""`；当前 ACK 6.12 T32 为 `ARM64_VA_BITS_39=y`、非随机化、`_text=0xffffffc080000000` 固定映射。主线 DT 还将 pstore/ram_console 等区域列为 reserved-memory 并依赖 `ramoops.*` 参数。这些是**可对照的启动差异线索**，尚未证明是 T32 失败原因。主线打包用到 LK 已认识的模板与 `bootopt=…`；T32 已保留官方头/cmdline，差异不能误报为“我们忘了 bootopt”。
- MCP 其余关键词（MT6762G、MT6762、Helio G25、dandelion 6.12 等）大多为临时 root、旧内核或其它芯片；未检索到可验证的 MT6762G Android 6.12 公开发布。泛化动态 `72443476` 的 UART 测试点/改 LK 等建议无可核验附图且被追问，不采纳其高风险操作。
- 后续（已办）：经用户再次明确确认后，T33 仅写入 boot 并做实机取证，结果及由此发现的 pstore 挂载问题、T34/T35 修正见第 10–13 节。本节保留的是 T33 刷机前的离线验证与设计记录；实机没有看到预期尾标，不能把 QEMU 成功当作手机成功。实机恢复原 boot 仍是安全收尾，任何进一步刷写须先确认。

## 10. T33 实机刷入与真实 pstore 取证（2026-12-19 19:39–19:51）

- 用户确认“仅刷 boot 测试 T33”。写入前实测在线 r48 recovery，内核仍为 `4.19.127-perf-g7288046673d5`、uid0、`ro.boot.bootreason=reboot_longkey`；分区 boot `9dd6b6f3…`（上一轮 T32 派生镜像）、recovery `4d39e59f…`、vbmeta `0038b749…`，本地备份 `28fe4c9c…` 与 T33 候选一致。
- 推到 `/cache/boot-t33-watermark.img`，远端摘要 `ee5b4b96…c9ba`；`E:\9a\work\flash-t33-boot.sh` → `/cache/flash-t33-boot.sh` 在设备端核对源和新旧 boot 哈希后，仅 `dd bs=2048 count=6075` 写 `/dev/block/by-name/boot` 12,441,600 字节，`sync` 后读回同长度与候选完全相同，结果 `out/t33-flash-and-readback-20261219.txt`。写后完整 boot SHA-256 `6ed02bfd904eb0bfacd5cdc1495f6e2988e0a69f6d6a1e24f947d8e03b2d10b9`；recovery 仍 `4d39e59f…`、vbmeta 仍 `0038b749…`。没有写其它分区。
- `adb reboot` 后约 110.9 秒手机以 r48 recovery transport31 上线，uptime 26.36s 时实测 `uname` 仍 r48、`ro.boot.mode=recovery`、`ro.boot.bootreason=reboot_longkey`。与 T32 一样不能自动判定启动流程，更不能因这个字段单独归因。
- **纠正观测错误**：之前多次看到 `/sys/fs/pstore` 为空就推断“无旧记录”，不准确。该目录只是 sysfs 的自动挂载点，r48 此时并未挂载 pstorefs（`/proc/mounts` 无 pstore，`/proc/filesystems` 有 `nodev pstore`）。在 root r48 中执行 `mount -t pstore -o ro pstore /sys/fs/pstore`，返回0并出现实际旧记录：`console-ramoops-0` 262,132字节、`dmesg-ramoops-0` 4,044字节、`dmesg-ramoops-1` 4,062字节、`pmsg-ramoops-0` 64字节。用 `adb pull` 保存为 `out/t33-r48-*.` 同名文件，挂载列表 `out/t33-r48-pstore-mounted-list-20261219.txt`。本次只读挂载是 kernel 内存态，不是持久设置；没有擦除或写 pstore。
- **取回的旧记录内容**：`pmsg-ramoops-0` 64字节实际是 `tones: No such file or directory\0l6…tombstoned\0r` 等前一轮 r48 日志碎片，不是 `R0HEAD…`。`console-ramoops-0` 末尾是 r48 4.19 `reboot: Restarting system with command 'shell'` 的旧日志；两份 dmesg 是更早另一内核 `4.19.325-cip137-st21-Nadeko #2` 的 `pinctrl_lookup_state → ff_ctl_init_pins → ff_ctl_driver_init` 空指针 Oops，均与 T33/6.12 无关。因此这些记录不能证明 T33 到达任何梯级。
- 结构偏移核验：对 WSL 中的 vendor 4.19 构建 `out-reader/vmlinux`、`out-n24/vmlinux`、`out-verify/vmlinux` 反汇编 `persistent_ram_old` / `persistent_ram_old_size`，三个版本均为 `ldr x0,[x0,#0x68]` 与 `ldr x0,[x0,#0x70]`，故此前把 mprz+0x68 当 `old_log` 指针、+0x70 当 `old_log_size` 是正确的。
- T33 这次新 boot 的 kprobe 结构遍历：`oops_cxt.mprz=0xffffffcd77975100`，字段 paddr `0x47d60000`、size `0x10000`、`vaddr=buffer=0xffffff80081d0000`、buffer_size `0xfff4`；`old_log=0xffffffcd77975580`、`old_log_size=0x40`（64）。读取 old_log 与实际挂载 pstore 得到的64字节一致，都是旧 r48 日志碎片。它可能说明 r48 早期看到了 `size=64` 的合法头（与入口写头相符），但入口数据并未呈现 R0/R1 哨兵，**不能据此宣称 T33 的入口或驱动已执行成功**。
- 通过 `oops_cxt.mprz.vaddr` 经 kprobe 分块读取整 65,536 字节到 `out/t33-r48-mapped-dump-20261219.bin`（2026-12-19 19:49 左右，采样时 r48 ring 约21 KB）：头部 `sig='DBGC' start=21543 size=21543`；全区域搜索 `R0HEAD/R1ERLY/R2PURE/R3CORE/R4POST/R5ARCH/R6SUBS/R7DEVC` 与 `D333MARK` **全部零命中**。抽读 offset80、32768、60000、65528 都是旧字符日志而非水印，见 `out/t33-r48-active-samples-20261219.txt`。r48 当前写入总量21,543 < 65,524，未回绕，只覆盖前缀，因此尾部被保留的仍是旧 r48 数据。
- **T33 实机结论**：没有获得 `D333MARK` 或任何有效 R0..R7 硬件标记，不能证明 T33 到达了 `ladder_early`，更不能证明到达后续 initcall。最值得验证的原因之一是 T33 用 `ioremap_cache` 的普通可缓存映射写尾部，`dsb sy` 只保证顺序/可见性，不保证把 dirty cache line 写回 DRAM 到 PoC；若重启丢弃脏缓存行，写过的水印不会留在物理 RAM。也可能是驱动未到达、映射路径不同等，T34/T35 的修正针对前者并让入口直接写持久水印，需要下一次实机对照。

## 11. T34 中间试验：入口直接铺水印成功，但 `ioremap()` 不能用于普通 RAM（未刷机）

- T34 在 `primary_entry` 用纯物理写填满 pmsg 尾部：只使用 x10..x12，不碰 x0..x3，先从 base+80 每8字节写 `D333MARK` 至 base+65528，再写 `size=0xfff4` 并 `dsb sy`；保留 provisional size64、R0HEAD、MRDUMP 标志及原 `record_mmu_state` / `preserve_boot_args` 调用。反汇编已核对 x0 到两处 bl 前未被改，尾循环次数和边界正确。
- 同时曾把 C 驱动改为 `ioremap()`（Device-nGnRE）并每级 `dsb`。真实设备的中间镜像 `out/Image-t34-entry-watermark.gz`（10,888,506字节，SHA-256 `65084ec80218d8446259ce8b4a1112c4fc1f51c1a68486ee871d3f32ac94c409`）和源码 `out/t34-bringup_ladder.c` 仅作证据保存，**不可作为手机候选刷入**。
- QEMU 变体 `E:\9a\work\qemu-t34-virt-Image`（SHA-256 `3543d013…e3a0c`）运行到 `#34 … 19:54:41`；`out/qemu-t34-selftest-result.txt`、`.bin`、serial日志显示：入口写水印完全成功，header `DBGC,start=0,size=65524`，R0HEAD 正确，8182/8182 个水印槽全部保留；但 `ladder_early` 调用 `ioremap` 在 `arch/arm64/mm/ioremap.c:28` 触发 `WARN_ON(pfn_is_map_memory(...))` 并返回 NULL，导致 R1..R7 全空。源码注释写明 “Don't allow RAM to be mapped”，所以 T34 驱动方案被否定，不能把普通 System RAM 当 device memory 映射。

## 12. T35 修正与 QEMU 验证：入口水印 + 可缓存映射的显式 PoC 清理（尚未刷机）

- T35 保留 T34 的入口直接水印代码；`drivers/misc/bringup_ladder.c` 恢复 `ioremap_cache` 得到普通可缓存映射，并在每次写槽后 `dsb(sy)` 再调用 `dcache_clean_poc((unsigned long)ladder_base, base+LADDER_SIZE)`，将整段 D-cache 行清理到 PoC；`ladder_fill_tail` 设置容量后也调用同一 helper。目标是在 C 级梯子仍采用正常 RAM 映射的前提下，把每次水印写入真正落盘到 DRAM，避免 T33 的脏缓存行丢失问题；这是依据 ARM64 `ioremap.c` 警告与 cacheflush 语义做的针对性修正，不是已证实的实机根因定论。
- 设备候选源码 `out/t35-bringup_ladder.c`、入口补丁 `out/t34-head.patch`。设备候选内核 `out/Image-t35-flush-watermark.gz`：10,888,642字节，SHA-256 `104b95861d11e5a7cec86b2d4888f160a939a96a69b69f15855363e4ab820d5e`。打包 `out/boot-t35-flush-watermark.img`：12,441,600字节（6075页），SHA-256 `5c09334e48d70d4e0f832405b1eaf3d47f05aea9767c5348242dee66c8454e12`；`ANDROID!` header v2、kernel_size10888642在偏移2048起的字节与 Image严格一致、ramdisk_size1419332，kernel_addr `0x40080000`、ramdisk `0x51b00000`、tags `0x47880000`、pagesize2048、os=0x220001ab，cmdline与T33/T32相同。**T35 只完成离线构建和验证，截至本条未向手机写入。**
- T35 的 QEMU-only 变体再次只关闭 `MTK_RAM_CONSOLE_EARLY` 与 `MTK_SPLASHLOG`，raw Image `E:\9a\work\qemu-t35-virt-Image` SHA-256 `223b3e59f78a8f46593e2430577a0eb3c38e5818ec0ab45e4bad40fddc1b9751`（非刷机镜像）。QEMU 8.2.2 virt/cortex-a53/smp1/512M TCG、相同 PL011 cmdline 运行 `#36 … Sat Dec 19 20:01:25 CST 2026`，`out/qemu-t35-selftest-result.txt`、`.bin`65536字节、serial日志13217字节。报告：无 WARN/Internal error；`DBGC,start=0,size=65524`；R0HEAD、R1ERLY、R2PURE、R3CORE、R4POST、R5ARCH、R6SUBS、R7DEVC 全部保留；8182/8182 个 `D333MARK` 槽全部正确，首偏移80、末偏移65528；0..79字节SHA-256 `e1b59099…5dab`。这证明 T35 在模拟器上兼顾入口水印与所有梯级，但仍不模拟手机缓存掉电/复位、r48 重置或 MT6765 `ioremap_cache` 实机路径；硬件结论只能靠下一次受控 boot 测试。
- 验证后从 `/root/t35.config.backup` 恢复真实配置并重编：`MTK_RAM_CONSOLE_EARLY=y`、`MTK_SPLASHLOG=y`、`ARM64_VA_BITS_39=y`、`PSTORE_PMSG=y`、`PSTORE_RAM=y`；重编 `arch/arm64/boot/Image.gz` 10,888,642字节 SHA-256 `92483534…1158`（新时间戳导致与已存档设备候选 `104b9586…` 不必逐字节相同）。设备候选始终是存档的 `out/boot-t35-flush-watermark.img`。

## 13. 下一步（需新的明确刷写确认）

手机仍在线 r48 recovery，boot 当前是 T33 实机镜像（写后完整哈希 `6ed02bfd…`），原厂原备份 `out/boot-pre-t32-28fe4c9c.img` 哈希 `28fe4c9c…` 可用；recovery/vbmeta 未动。T35 尚未刷写，任何进一步写 boot 必须先取得用户新确认。获准后流程：核对固件/哈希 → 只写 boot（bs2048 count6075）→ 读回验证候选 `5c09334e…` → 重启 → 在 r48 中挂载 pstore（如果未自动挂载）并拉取旧记录；无论 pstore 是否出现，都通过 `oops_cxt.mprz` 定位实际 ioremap vaddr 扫描 `R0HEAD…R7DEVC`、`D333MARK`。预期判读：全无水印→连入口直写都未见，需要查 LK 是否交接/写入地址/缓存；有 D333MARK但只有R0HEAD→入口执行、未到或未写完 early_initcall；有 R1 等→按最高梯级定位早期进展。结束时如需恢复，仅在同一 r48 中把校验一致的备份写回 boot。

## 14. T35 实机结果与 LK 日志反证（2026-12-19 20:09–20:18）

- 用户再次确认后，仅写 boot 刷入 T35：远端源 `5c09334e…54e12`，旧 boot `6ed02bfd…d10b9`，`dd bs=2048 count=6075` 写12,441,600字节，读回完全一致；写后完整 boot `012176128d6eec82ab5fc4286f92f6a5f9ea8c80601a3c5b8607995e285147f4`，recovery 仍 `4d39e59f…`、vbmeta 仍 `0038b749…`。日志 `out/t35-flash-and-readback-20261219.txt`。约108.5秒后 r48 recovery transport34 上线，uptime25.44s，`ro.boot.bootreason=reboot_longkey`。
- 挂载 pstore 后本次旧记录仍为 `pmsg-ramoops-0` **64字节**，内容仍是旧 r48 的 `tones: No such file or directory … tombstoned`，不是 R0HEAD/D333MARK。`console-ramoops-0`262,132、两份 dmesg 4,044/4,062 仍是旧日志。全部拉到 `out/t35-r48-*`。
- 为绕过 pstore，本次从 `/dev/block/by-name/expdb` 只读取出完整20,971,520字节分区 `out/expdb-t35-20261219.bin`（sha256 `6eade0a6aaad79025aa1c66e429315e4b57146c93a3586c730565adc1e57d743`）。kedump 条目：`SYS_RAMCONSOLE_RAW@0x1200 0x800`、`SYS_PSTORE_RAW@0x1a00 0xe0000`、`KEDUMP_CRC@0xe1a00 8`、`SYS_MINI_RDUMP@0xe1a08 0x2de400`。pstore 镜像内 pmsg 子区位于文件偏移 **0xd1a00**（pstore基址0x47c90000 + pmsg偏移0xd0000，映射到expdb 0x1a00），头部为 `DBGC, start=0, size=64`，数据仍是旧 r48 字符；全 expdb 搜索 R0HEAD 与 D333MARK 均零命中。
- 关键新证据在 LK 文本日志。`out/expdb-t35-20261219.bin` 的0x1320000附近是本轮 **T35 启动前 LK 日志**，明确有：
  - `[2740] kernel real kernel_sz=0x00a625c2` —— 0xa625c2 = **10,888,642**，与 T35 `Image-t35-flush-watermark.gz` 长度逐字节对应（T33 是 0xa6253e，旧日志在0x1220000附近有 `kernel real kernel_sz=0x00a6253e`）。
  - `[3159] [PROFILE] ::: lvl(2) decompress_kernel takes 419 ms`
  - `[3525] cmdline: ...` 以及拼接后的 `ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000 ramoops.pmsg_size=0x10000 ramoops.console_size=0x40000 … bootopt=64S3,32N2,64N2 … rdinit=/nonexistent panic=0 root=/dev/ram …`
  - `[3540] lk finished --> jump to linux kernel 64Bit`
  - `[LK]jump to K64 0x40080000`
  - `booting linux @ 0x40080000, ramdisk @ 0x51b00000 (1419332)`
- LK 还打印了 `mblock_resize-debug-R[12].start: 0x47c90000, sz: 0xe0000 name: pstore`、`R[13] 0x47d70000 minirdump`、`R[19] 0x40080000 kernel_addr_mb` 等，因此我们写的 0x47d60000 就是当次 LK 保留的 pmsg 子区，地址假设成立。另有 `avb_slot_verify … Public key used to sign data rejected`、`boot state: orange`，但 LK 仍继续 load/decompress/jump，是解锁机正常路径，不是停止原因。
- 结论修正：**T35 不是“LK 没加载/没跳转”**。LK 按精确镜像大小加载、解压并在 0x40080000 跳转到 64 位内核；然而重启后的 pstore 里既没有入口直接写的 D333MARK，也没有 R0HEAD。expdb 迷你转储只含 6.12 映像代码/只读字符串（`6.12.97-gf9211ef4472f-dirty`、`mtkrc: ram console at %pa` 等格式串），没有真实的 `Linux version 6.12` 启动日志，故不能把“映像在内存里”误当成内核已跑到 start_kernel。
- 当前最强假设：入口在 `record_mmu_state` 之前用物理地址写 pstore；若 LK 交接时 D-cache 里是脏行，复位会丢失；若 MMU/映射仍处于 LK 状态而不覆盖0x47d6，第一条 store 本身就可能异常挂死。后者意味着 T31–T35 的入口探针可能自己导致早挂，必须用下一版区分。已把当次只读 LK 分区保存为 `out/lk-current-20261219.bin`（2,097,152字节 sha256 `25769e64bb289c7f490a979fa508fd397cc958c80609e0b97a3b56e263df8ec3`），仅作分析，未写 LK。

## 15. T36 入口显式缓存清理候选（已离线验证，未刷机）

- T36 在 T35 入口尾部水印之后、MRDUMP 标志之前加入内联清理：读 `SCTLR_EL1`，仅当 C 位（bit2）为1时，用 `CTR_EL0.DminLine` 计算行宽，对0x47d60000..+0x10000执行 `dc cvac` 循环再 `dsb sy`；写 MRDUMP09 到 SRAM0x10e800 后同样按 C 位清理该行。仍只用 x9–x12 和 x10，不碰 x0–x3，不改 FDT/boot args。反汇编已核对新增指令与分支。
- 产物：`out/t36-head.S`、`out/t36-head.patch`、`out/Image-t36-entry-clean.gz`（10,888,685字节 sha256 `b9f20e8e26efe50841551ee7540194fa62f82d23793c946bb3cc27b802db9ee0`）、`out/boot-t36-entry-clean.img`（12,441,600字节 sha256 `45033c9791655e27eca3cfdf13a855a8afcbea6b9ebba87687098a01ffe4026f`）。QEMU-only 变体 `E:\9a\work\qemu-t36-virt-Image` sha256 `1e05a54c220edf1a44cdb71a7ecf9a09028ccae91e895f177945384fd82512ad`，`out/qemu-t36-selftest-result.txt` 显示 #39 全部 R0–R7、8182/8182 D333MARK，无 WARN。仅为模拟器结果，不能证明实机缓存/映射行为。
- 若 T36 仍完全没有标记，下一版不应继续在入口写：应做 T37，移除所有 pre-MMU pstore 写，只在 `early_initcall` 的已映射路径打点，以排除“探针本身早挂”的可能；或者把第一个探针移到内核建立自己的恒等映射之后。
- T36 尚未写入手机，需新的明确确认。当前 boot 仍是 T35（完整哈希 `01217612…47f4`），原 boot 备份 `28fe4c9c…` 仍未动，recovery/vbmeta 未动。

## 16. T39：移除 pre-MMU 物理探针，修正未对齐访问并恢复板级配置（未刷机）

T35/T36 的 ATF 看门狗现场把故障指到入口清空第一个槽位的指令。现场寄存器为 `x9=0x47d60000`、`x10=0x40`、`x11=0x47d6000c`、`x12=8`。在 QEMU 的 EL2 严格对齐负对照中，T36 复现为 `ESR_EL2=0x96000061`、`FAR_EL2=0x47d6000c`、`ELR_EL2=0x416e60c8`。根因是 `persistent_ram_buffer` 头部为 12 字节，第一条 8 字节槽从偏移 `+12` 开始，旧驱动对该地址执行 64 位存储。

T39 在隔离源码树 `/root/src/ack-6.12-t39` 中完成。它移除 `primary_entry` 的 pre-MMU pstore 写入，保留原始 `record_mmu_state` 和 `preserve_boot_args`，setup_arch 的 8 个阶段写入 `0x47d60000 + 0x100`，initcall 梯子使用 `ioremap` 并检查 `T39ALGN` 头，所有 64 位值拆为两个对齐的 32 位 `writel`。setup 标记从 `0x100` 开始，水印从 `0x200` 开始。`pmsg_size=0` 让 6.12 本身不接管 pmsg 区，避免启动时清除诊断数据。

同时启用 `CONFIG_COMMON_CLK_MT6765=y`、`CONFIG_MEDIATEK_WATCHDOG=y`、`CONFIG_PINCTRL_MT6765=y`、`CONFIG_MTK_PMIC_WRAP=y`、`CONFIG_MFD_MT6397=y`、`CONFIG_REGULATOR_MT6357=y`、`CONFIG_MMC_MTK=y`、`CONFIG_MTK_SCPSYS_PM_DOMAINS=y` 和 `CONFIG_SERIAL_8250_MT6577=y`。

### 构建与离线验收

- `out/Image-t39-safe-setup.gz` 为 10,970,952 字节，SHA-256 `d46f502d20c04a8589596a3337c1b78f2c2f7964d0abae15613ba1ea6acd08cd`。
- `out/boot-t39-safe-setup.img` 为 12,523,520 字节，SHA-256 `2e09554fac924067178a146fddf720d213d75a5e1533b064e10ff653ac329584`。它是 Android boot header v2，pagesize 2048，kernel address `0x40080000`，ramdisk `0x51b00000`，DTB `0x47880000`。
- cmdline 含 `ramoops.mem_address=0x47c90000`、`ramoops.mem_size=0xd0000`、`ramoops.pmsg_size=0`、`ramoops.console_size=0x40000`、`rdinit=/nonexistent` 和 `panic=0`。
- `scripts/qemu-t39.py` 在 QEMU 8.2.2、Cortex-A53、EL2、`SCTLR_EL2=0x2` 下通过 512 MiB 和 6 GiB 两次回归。T39 得到 `S1IORM`–`S8PAGE`、`R1ERLY`–`R8LATE` 和 8128/8128 个水印槽，随后按预期因 `rdinit=/nonexistent` 触发 `VFS: Unable to mount root fs` panic。完整 boot 回归打印 `ramoops: using 0xd0000@0x47c90000`，没有恢复旧的 `pmsg_size=0x10000`。
- 旧 r48 `pmsg-ramoops-0` 遗留日志被 `scripts/decode-bringup-ladder.py` 拒绝，输出 `No valid ladder markers. Boot progress unknown.`。

### 实机边界

本轮没有写入、重启或修改手机。当前仍为 r48 recovery。boot SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`，recovery `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`，vbmeta `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`。T39 是可供下一次单独确认的 boot 候选，QEMU 结果不能替代 MT6762G 真机启动证据，任何写入仍需新的明确确认。

## 17. T39 真机结果：6.12 首次在 MT6762G 上运行到 device_initcall（2026-12-19 22:38–22:48）

- 用户确认“刷一个试试吧”后，先完整只读备份当前 boot 为 `out/boot-pre-t39-70b75d62.img`（67,108,864 字节，SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`）。只写 boot：`dd bs=2048 count=6115`，读回前缀 SHA-256 `2e09554f…` 与候选一致，整分区 SHA-256 `3bf44ed34d26f57bad8ecccef5a090369178131a01d31e7d1862f48fb881284d`；recovery、vbmeta 未动。
- 重启后 r48 recovery 自动重新上线。实际挂载 pstore 后取到本次记录：`pmsg-ramoops-0` 65,524 字节（`out/t39-pmsg-ramoops-0.bin`，SHA-256 `60b9034b0e97436259cb453e8074364f1ee46b48f8ddf98f425c7cf2ffc63134`）、`console-ramoops-0` 24,334 字节（`out/t39-console-ramoops-0.bin/.txt`）；两份 `dmesg-ramoops-*` 仍是旧记录且本次没有 panic dump。
- pmsg 解码：`T39ALGN` 头有效；setup_arch 的 8 个阶段 `S1IORM S2FDT S3PARM S4SCS S5IDMAP S6EFI S7MEMB S8PAGE` 全部到达（含 `paging_init`）；initcall 梯子到达 `R1ERLY R2PURE R3CORE R4POST R5ARCH R6SUBS R7DEVC`，**没有 `R8LATE`**；水印 8128/8128 完整。这证明 T39 的 FDT-safe 设计与对齐写入在真机 MT6762G 上有效，6.12 不再于入口早挂。
- 控制台日志是 Linux 6.12 自己在手机上留下的：`Linux version 6.12.97-gf9211ef4472f-dirty ... #50 SMP PREEMPT Sat Dec 19 22:04:06 CST 2026`；8 个 CPU 全部在 EL2 启动，GICv3（640 SPIs）、arch_timer 13 MHz、pstore/ramoops、devtmpfs、initramfs 解包、8250 `ttyS0`（IRQ 16）均正常。`ramoops: using 0xd0000@0x47c90000` 表明我们追加的 `pmsg_size=0` 生效，pmsg 区没有被 6.12 接管。最后一条消息为 `[0.881645] usbhid: USB HID core driver`，之后静默；没有 Kernel panic，约 31 秒后看门狗复位（与 `Watchdog enabled (timeout=31 sec, nowayout=0)` 一致）。结论：**挂在 device_initcall 末尾之后、late_initcall_sync（R8LATE）之前**。
- 日志同时暴露的真实问题：`mt6765-pinctrl pinctrl@1000b000: probe ... failed with error -22`（invalid resource (null)）；`Trying to register duplicate clock ID: 0`；`OF: /scp_dvfs: could not get #gpio-cells for /gpio@10005000`；SPI 取 `spi-clk` 时 `of_clk_hw_onecell_get: invalid index 65/66`，两个 mtk-spi 控制器 probe 返回 -ENOENT；`cpufreq_init` 取 clk -ENOENT（cpu0/cpu4），`cpufreq-dt` 注册失败 -19。另有 `WARNING: CPU: 1 PID: 1 at drivers/irqchip/irq-gic-v3.c:1674 gic_irq_domain_translate`，调用链 `gic_irq_domain_alloc -> mtk_sysirq_domain_alloc -> irq_domain_alloc_irqs_parent -> ... -> mtk_wdt_probe`；警告后看门狗仍成功注册。这些应作为后续驱动适配的独立修复项。
- 测试结束按安全规则将 `out/boot-pre-t39-70b75d62.img` 写回 boot，读回整分区 SHA-256 `70b75d62…` 与备份一致；recovery `4d39e59f…`、vbmeta `0038b749…` 未变；`/cache` 临时文件已清理。设备现为 r48 recovery，boot 为恢复后的原备份。
- 应“纪念一下”之请，真机全部日志打包为 `out/T39-real-device-boot-logs-20261219.zip`（24,221 字节，SHA-256 `04c0558e7e880ea7f2b7841b2c3497e4710c2a32138f2bf5dabd8fdbc11a1fbe`），包含原始 console/pmsg/dmesg、可读文本、解码结果、刷写记录和 README。

## 18. T40：把每个 initcall 写进 pmsg 的 trace（离线构建中，尚未刷机）

- 问题空间：`scripts/analyze-initcalls.py` 读取最终 `vmlinux` 的 PREL32 `__initcall__kmod_*` 描述符（最终 ELF 已把 initcall 输入段合并进 `.init.data`），解码出 1653 个表项。`usbhid` 的 initcall 排第 1481 项，`ladder_device6` 約第 1209 项，`ladder_late7s` 第 1643 项；也就是说 R7DEVC 之后还有约 160 个 device/late/late_sync initcall 可能静默执行。仅凭最后一条 console 无法区分卡在哪个。
- T40 在隔离树 `/root/src/ack-6.12-t40` 上从 T39 复制。`patches/bringup_ladder.c` 新增 `bringup_trace(unsigned long tag)`（非 `__init`，常驻 `.text`）：首次调用时 `ioremap(0x47d60000, 0x10000)`，在区域偏移 `0x800` 写魔数 `T40T`，偏移 `0x804` 写计数，偏移 `0x808` 起每项 4 字节顺序记录标签低 32 位；每项先写槽位并 `dsb(sy)`，再发布计数。最多 7600 项。水印改到区域 `0x8000..0x10000`（4096 槽），不再覆盖 trace；setup 区与 R1..R7 布局保持不变，`TAIL_OFF=0x200` 仍用于 setup 阶段清零与临时长度。
- `scripts/install-t40-trace.py` 幂等给 `init/main.c` 加 10 个调用点及声明：`do_one_initcall()` 在 blacklist 检查后调用 `bringup_trace((unsigned long)fn)`；`do_initcall_level()` 每级完成写 `0xE1000000 | level`；`do_pre_smp_initcalls()` 末尾 `0xE10000EE`；`do_basic_setup()` 末尾 `0xE1E1B451`；`kernel_init_freeable()` 中 do_basic_setup 返回后 `0xE1B451C5`、wait_for_initramfs 返回 `0xE1F00D00`、console_on_rootfs 返回 `0xE1E1F00D`；`kernel_init()` 中 kernel_init_freeable 返回 `0xE1E1F1E1`、async_synchronize_full 返回 `0xE1A511C1`、do_sysctl_args 后 `0xE1E1A11A`。这些 `0xE1……` 标签不会与内核文本低 32 位（`0x8…`）冲突。
- 工具更新：`scripts/build-t40.sh` 安装梯子与 tracer、保持 T39 已成功配置并编译；`scripts/pack-boot-v2.py` 仅替换 T39 boot v2 模板中的内核 gzip 与 `kernel_size`，保留 cmdline、ramdisk、DTB 及所有其他头字段；`scripts/decode-bringup-ladder.py` 增加 `decode_trace()` 和 `--symbols System.map`（将函数低 32 位地址映射为符号名，打印里程碑名），对 T39 旧记录向后兼容；`scripts/qemu-t39.py` 断言 T40 水印 4096、trace 条目 >1500、唯一 `about_to_run_init` 且为最后一项。`patches/bringup_ladder.c` 现为 T40 版，T39 最终源码保存在 `out/t39-final-bringup_ladder.c`，T39 树 `/root/src/ack-6.12-t39` 未覆盖。
- 判读：若最后一个记录是某个函数指针，说明挂在该 initcall（或其内部 probe）；若最后是某级/里程碑标签，则挂在该阶段之后。预期 QEMU 正常路径最终记录 `0xE1E1A11A about_to_run_init` 后因无 init 而 panic；真机上若也到达该标签，则说明所有 initcall 已完成，需转而排查 init 进程/根文件系统路径。T40 任何写入仍需用户明确确认。

## 19. T40 真机结果：initcall trace 指出 `armv8_pmu_driver_init`（2026-12-19 23:14–23:20）

### 工具链纠正与最终候选

- 首次构建误把 `/root/tc/neutron/bin` 放在 PATH 前，生成了 Neutron clang 24、`#51` 的镜像。虽然 QEMU 能跑，但真机 T39 是 Ubuntu clang 18.1.3、`#50`。为保证唯一变量是插桩，改用默认 PATH 重编整个 T40，`.config` 哈希恢复到与 T39 完全相同的 `4c4abf54…`；QEMU 串口确认最终为 `Ubuntu clang version 18.1.3 ... #52 SMP PREEMPT Sat Dec 19 23:13:19 CST 2026`。早期 clang24 产物全部被覆盖，不用于真机。
- 最终 T40：`out/Image-t40-initcall-trace.gz` 10,971,266 字节（`0x00a76882`），SHA-256 `8dbd79619958925407e6dc0019c50cb3c24086eb10595ac515126315916ad24d`；`out/boot-t40-initcall-trace.img` 12,525,568 字节（6116 页 ×2048），SHA-256 `1d510838f399c0cbf5a27151443e929ce981227ebcf504b8924f7cdf9ee71939`；`out/t40-System.map` SHA-256 `a90dd326817adeb59426a66a70eb91ab976df840a5a265a70de317c5e5aa4020`。内核 raw Image SHA-256 `93da2b13…`，vmlinux `e99cf13e…`，dandelion.dtb 仍为 `1e271101…`。
- `scripts/pack-boot-v2.py` 仅替换 T39 boot v2 模板的内核区与 `kernel_size`，保留 cmdline、ramdisk、DTB。QEMU 最终回归 `out/qemu-t40-el2-boot-6g-clang18/` PASS：EL2、`SCTLR_EL2=0x2`、ESR=0；8 setup、8 梯级、4096 水印；trace 1648 条全部可符号化；在 `prepare_namespace()` 按测试 cmdline 预期 panic，最后可见里程碑 `console_on_rootfs_done`。

### 符号化与重定位

- QEMU trace 的原始指针相对链接地址统一偏 `+0x80000`（第一条 `cpu_suspend_init` 运行时 `0x81728da0`，System.map `0x816a8da0`）。原因是 `initcall_from_entry()` 以运行期重定位后的描述符地址加 PREL32 偏移得到函数指针；内核运行时虚拟地址相对链接地址有偏移。解码器 `detect_reloc()` 用第一条 `cpu_suspend_init` 与 System.map 自动求差，再对函数标签减去偏移后查符号；里程碑 `0xE1……` 原样保留。QEMU 中 1648/1648 全部解析。

### 两次重启与决定性证据

- 用户确认“刷入 T40 测试”后，23:14 推送并设备端核对 `1d510838…`，`dd bs=2048 count=6116` 只写 boot，读回前缀与候选完全一致，整 boot 分区 SHA-256 `4e2a4c2993558de27069ddad5e864b5bbbb792dffb7f4a2c1495776ece293646`，recovery `4d39e59f…`、vbmeta `0038b749…` 未变；记录 `out/t40-flash-and-readback-20261219.txt`。
- 第一次 `adb reboot` 后 64.2 秒恢复 r48。取回 pmsg 哈希仍为 T39 的 `60b9034b…`（8128 旧水印、无 trace），console 仍是 T39 `#50` 的 24,334 字节旧记录。`out/expdb-t40-20261219.bin` SHA-256 `d8955e97…` 中没有 T40 大小；最新 LK 日志为 `BOOT_REASON: 31 → lk boot mode = 2 → recovery`，加载 recovery 内核 `0xd4368d`。因此这一次并没有验证 T40，是重启原因使 LK 直接进了 recovery。旧证据另存 `out/t40-pmsg-ramoops-0.bin`、`out/t40-console-ramoops-0.bin`、`out/t40-dmesg-ramoops-0/-1.bin`、`out/expdb-t40-20261219.bin`。
- 保存上述证据后再次 `adb reboot`；73.2 秒后 r48 上线，uptime 7.36s，挂载 pstore 后得到全新 pmsg：`out/t40-pmsg-after-reboot2.bin` 65,524 字节，SHA-256 `2de6ee13d2d3851e416d503bad75e0bbd7905a09092625090883f739f4e24f5e`。解码：`T39ALGN` 头、setup 8/8、梯级 `R1ERLY R2PURE R3CORE R4POST R5ARCH R6SUBS R7DEVC`（无 `R8LATE`）、水印 4096/4096、trace **1509 条**全部解析成功（运行期偏移 `+0x80000`）。完整可读记录保存在 `out/t40-real-trace-decoded.txt`。
- 里程碑：`early_initcall_level_done`、`level_done:pure/core/postcore/arch/subsys/fs` 均到达；`device` 级未完成，之后里程碑均未到达。最后 10 条函数依次为 `extcon_class_init → usb_extcon_driver_init → extcon_cros_ec_driver_init → brcmstb_dpfe_driver_init → brcmstb_memc_driver_init → mtk_smi_init → tegra186_emc_driver_init → exynos_adc_driver_init → meson_sar_adc_driver_init → armv8_pmu_driver_init`。第 1508 条（最后）`armv8_pmu_driver_init` 被进入但没有下一条，说明挂起发生在它内部（含它同步触发的 probe），不是先前猜测的时钟清理/regulator。
- 对应 console：`out/t40-console-after-reboot2.bin` 24,333 字节，SHA-256 `3d0949205f342b9bab97b95d70f474b174fafb67e8366e25ed24db626de3f1d3`，第二行确认为 T40 `#52 ... Sat Dec 19 23:13:19 CST 2026`。日志包含 ttyS0 与 ttyS1，最后两行 `usbcore: registered new interface driver usbhid` / `usbhid: USB HID core driver`（0.880641），无 panic；同样的 `mtk_wdt_probe` 触发 `gic_irq_domain_translate` WARNING（0.751414）后看门狗仍注册（31s），与约 31s 后复位一致。
- 对应 expdb：`out/expdb-t40-after-reboot2.bin` 20,971,520 字节，SHA-256 `09f3d44027578bae532e3d9ed68ac06bf56d492fa68853c9cae132e3a8171875`；在文件偏移 `0x1234465` 出现 `kernel real kernel_sz=0x00a76882`，恰为最终 T40 的 10,971,266 字节；`0x123d9c6 lk boot mode = 0`。LK 确实加载并跳转了 T40，随后 T40 写出的 pmsg/console 是直接硬件证据。

### 根因候选与下一步

- 源码路径：`drivers/perf/arm_pmuv3.c:1467 armv8_pmu_driver_init()` 在 `acpi_disabled` 时 `platform_driver_register(&armv8_pmu_driver)`（1472），其 probe 为 `armv8_pmu_device_probe()`（1453）→ `drivers/perf/arm_pmu_platform.c:188 arm_pmu_device_probe()`：`armpmu_alloc()` → `pmu_parse_irqs()`（DT `arch/arm64/boot/dts/mediatek/mt6765.dtsi:330` 节点 `pmu`，`compatible="arm,armv8-pmuv3"`，`interrupts=<GIC_PPI 7 IRQ_TYPE_LEVEL_LOW>`）→ `armv8_pmuv3_pmu_init()` → `armv8_pmu_init()`（`drivers/perf/arm_pmuv3.c:1317`）→ `armv8pmu_probe_pmu()`（1255）用 `smp_call_function_any()` 在目标 CPU 上跑 `__armv8pmu_probe_pmu()`（1210：read_pmuver、armv8pmu_pmcr_read、read_pmceid0/1）；随后 `armpmu_request_irqs()`（platform.c:230，percpu NMI/IRQ 申请）、`armpmu_register()`（234）→ `perf_pmu_register()`；成功返回后 armv8_pmu_driver_init 还会调 `lockup_detector_retry_init()`（1477）。目前 trace 只能确定到进入 `armv8_pmu_driver_init`，尚未细分到上述哪一子步；PMU 是可选性能监控功能，不参与基本启动。
- T41 计划：在 `/root/src/ack-6.12-t41` 上保留 T40 的梯子和 trace，仅 `CONFIG_ARM_PMU=n`（`CONFIG_ARM_PMUV3` 随之不启用），用来确认能否越过该驱动并观察下一个阻塞；`scripts/build-t41.sh`。任何 T41 真机写入仍需新的明确授权。
- 安全状态：取证后已将 `out/boot-pre-t39-70b75d62.img` 写回 boot，读回 SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` 与备份一致；recovery `4d39e59f…`、vbmeta `0038b749…` 未变；`/cache/boot-t40.img` 与恢复临时文件已删除。设备现为 r48 recovery，T40 真机记录已保存在 `out/`。

## 20. T41 真机结果：关闭 ARM PMU 后越过 `armv8_pmu_driver_init`，下一个卡点为 `cpu_latency_qos_init`（2026-12-19 23:21–23:24）

- 用户再次明确授权仅写 boot 测试 T41。`scripts/build-t41.sh` / `/root/src/ack-6.12-t41`：在 T40 完全相同的梯子、trace 与配置上仅 `CONFIG_ARM_PMU=n`；`System.map` 中不再有 `armv8_pmu_driver_init`。工具链仍为默认 Ubuntu clang 18.1.3（QEMU 串口确认 `#53 SMP PREEMPT Sat Dec 19 23:21:07 CST 2026`），`.config` SHA-256 `dfee895b…`。离线 QEMU 完整 boot PASS：`out/qemu-t41-el2-boot-6g/`，`out/qemu-t41-selftest-result.txt`；1646 条 trace 全部可符号化，最后可见里程碑 `console_on_rootfs_done`，预期 VFS panic。
- 产物：`out/Image-t41-no-armpmu.gz` 10,954,752 字节（`0x00a72800`），SHA-256 `c116fdf6ac4cccab6063a0862313dc9ee77c5304c87d28e2c223587ddf61ca35`；`out/boot-t41-no-armpmu.img` 12,507,136 字节（6107×2048），SHA-256 `05ec3900465aca428d8c06095a50b59d4b8b613b6c38c07372f92c1a6093f8e7`；`out/t41-System.map` SHA-256 `ba122a44f8515da83b1bad159b594f4701152ad632020406ddfb303356828fc2`。
- 写入前核对 boot 为恢复后的 `70b75d62…`、recovery `4d39e59f…`、vbmeta `0038b749…`。推送到 `/cache/boot-t41.img` 并设备端核对候选哈希；`dd bs=2048 count=6107` 仅写 boot，读回前缀与候选完全一致，整 boot 分区 SHA-256 `e592384b096f7529dafa4816df1de2e56e251d6ee5945cd0a48fc18565c0e62f`；日志 `out/t41-flash-and-readback-2026119.txt`（实际文件名 `out/t41-flash-and-readback-20261219.txt`）。
- 重启（76.3 秒后 r48 上线）即取得全新记录，无需二次重启：`out/t41-pmsg-attempt1.bin` 65,524 字节，SHA-256 `af1c4fa53c2c0e2d7c368e75ff82b2b8fe1f263623d860ca25760ab5ed599479`；setup 8/8、梯级 R1..R7（无 R8LATE）、水印 4096/4096、trace **1562 条全部解析成功**（偏移 `+0x80000`）。完整可读 trace `out/t41-real-trace-decoded.txt`。注意计数之后的槽位残留 T39 时代 `T39MARK!` 水印（T40/T41 只顺序覆盖已用 trace 槽位，不预先清零），计数发布值才是有效边界，后续槽位不是丢失记录。
- **关键进展**：trace 中出现 `1546 level_done:device`（`0xe1000006`），证明整个 device_initcall 级别完成，T40 的 `armv8_pmu_driver_init` 卡点被关闭 ARM PMU 成功绕过。之后进入 late_initcall：`kernel_do_mounts_initrd_sysctls_init → xen_late_init → kernel_panic_sysctls_init → kernel_panic_sysfs_init → kernel_exit_sysctls_init → kernel_exit_sysfs_init → param_sysfs_builtin_init → reboot_ksysfs_init → sched_core_sysctl_init → sched_fair_sysctl_init → sched_rt_sysctl_init → sched_pelt_sysctl_init → sched_dl_sysctl_init → sched_energy_aware_sysctl_init → cpu_latency_qos_init`（索引 1547–1561）。最后一项 `cpu_latency_qos_init`（运行期 `0x8174efcc`）之后没有下一条；T41 QEMU 顺序表显示下一项应为索引 1562 `pm_debugfs_init`，故排除更后面的 pm/printk 等。结论：关闭 ARM_PMU 有效，下一个阻塞在 `cpu_latency_qos_init` 内部。
- `cpu_latency_qos_init` 位于 `kernel/power/qos.c:419`（受 `CONFIG_CPU_IDLE` 包围），仅调用 `misc_register(&cpu_latency_qos_miscdev)` 注册 `/dev/cpu_dma_latency`（动态 minor 的杂项字符设备）。`misc_register`（`drivers/char/misc.c:209`）依次取 `misc_mtx` → 分配 minor → `device_create_with_groups()`；后者会注册 sysfs/class 设备并触发 devtmpfs 节点创建。目前只能确定卡在该 initcall；可能是 misc/device_add/devtmpfs 等待、锁或真实挂死，尚不能断言具体子步骤，也尚不能断言是否只是 PMU 之外的第二个独立问题。
- 对应交叉证据：`out/t41-console-attempt1.bin` 24,486 字节、329 行，SHA-256 `c49c24ec5f1061e111f2d3126dc44781b729d9f9631da3169971bbfec269bcb2`，第二行确认 `#53 ... Sat Dec 19 23:21:07 CST 2026`；比 T39/T40 多了 `NET: Registered PF_PACKET protocol family`、`9pnet: Installing 9P2000 support`、`Key type dns_resolver registered`（0.914721），最后一行即 dns_resolver，无 panic；同样有 mtk_wdt 的 gic warning 与 31s watchdog enabled。`out/expdb-t41-attempt1.bin` SHA-256 `4f69a87df466dde8f48af519d3c2237e5c0188d1b86a46e8cefc79f704ec4009`，偏移 `0x13454d5` 出现 `kernel real kernel_sz=0x00a72800`（恰为 T41 大小）且 `lk boot mode = 0`，确认真机加载执行的是 T41。
- 安全恢复：取证后已将 `out/boot-pre-t39-70b75d62.img` 写回 boot，读回 `70b75d62…` 与备份一致；recovery `4d39e59f…`、vbmeta `0038b749…` 未变；`/cache/boot-t41.img`、恢复临时文件已删除。设备现为 r48 recovery。
- T42 计划（已离线启动构建）：在 `/root/src/ack-6.12-t42` 上保留 T41 配置（ARM_PMU 仍关）并额外 `CONFIG_CPU_IDLE=n`（已确认 `# CONFIG_CPU_IDLE is not set`），以移除 `cpu_latency_qos_init` 及 CPU idle 驱动，验证能否进入更后面的 late_initcall/用户态路径；`scripts/build-t42.sh`。CPU idle 对基本启动非必需，但若之后又出现其他 `device_add`/misc 注册卡顿，需要回头排查共同底层原因。T42 真机写入仍需新的明确授权。

## 21. T42 真机：越过 `cpu_latency_qos_init`，停在 `clk_disable_unused`（2026-12-19 23:26–23:29）

- `scripts/build-t42.sh` / `/root/src/ack-6.12-t42`：继承 T41（ARM_PMU/ARM_PMUV3=n）并 `CONFIG_CPU_IDLE=n`，保留梯子与 trace。QEMU 严格 EL2 PASS，`out/qemu-t42-el2-boot-6g/`：`#54` Ubuntu clang 18.1.3，trace 1641 条全部可符号化，至 `console_on_rootfs_done` 后预期 VFS panic。产物：`out/Image-t42-no-pmu-idle.gz` 10,942,717 字节，SHA-256 `27353297ddfdf29ca775ada14218442f3dd5e3bf0cae7433879db16536acfec1`；`out/boot-t42-no-pmu-idle.img` 12,496,896 字节（6102×2048），SHA-256 `a0db6967e0f575ffaeb80638a20283587b0fdda42e6e0a2b863965a93d119f64`；`out/t42-System.map` SHA-256 `b7a5de3673ff03dffd71c802a5a0058ca0963821816f62a4b740d735289109e6`。`.config` SHA-256 `30c799ee…`。
- 用户授权后仅写 boot：设备端候选哈希匹配，`dd bs=2048 count=6102`，读回前缀 `a0db6967…` 一致；整 boot 分区 `8ffaad3a45896f8da205e22359e45b484f5b49c521697f9103e2a24491a4cb9b`，recovery/vbmeta 未动；日志 `out/t42-flash-and-readback-20261219.txt`。
- 第一次 `adb reboot` 后 91.6 秒恢复，pstore 仍是 T41 旧记录 `af1c4fa5…`（r48 recovery）；旧证据存 `out/t42-pmsg-current.bin`、`out/t42-console-current.bin`。再次重启后 100.7 秒恢复，取得全新 pmsg `out/t42-pmsg-after-reboot2.bin` 65,524 字节，SHA-256 `1eba4fd39a8da07df43a75c418e989dae7344b85617abb14efc7047c32ab761c`；console `out/t42-console-after-reboot2.bin` 24,635 字节，SHA-256 `20cdc50c54cb9aac6dafad5000e7d95f133b2d3c4bee38bd223f0bcdd6737477`；第二行确认 `#54 ... Sat Dec 19 23:26:01 CST 2026`。完整 trace `out/t42-real-trace-decoded.txt`。
- 解码：setup 8/8、梯级含 `R8LATE`、水印 4096、trace **1630 条全部可符号化**。里程碑增加 `level_done:device`（索引1542），说明关闭 ARM_PMU 与 CPU_IDLE 后成功越过 `armv8_pmu_driver_init` 与 `cpu_latency_qos_init`。之后 `check_mmu_enabled_at_boot`、整个 late_initcall 走到 `software_resume_initcall → fb_logo_late_init → amba_stub_drv_init → clk_disable_unused`（索引1629，最后）。console 末尾从 T41 的 dns_resolver 继续到 `registered taskstats version 1`、`Loading compiled-in X.509 certificates`、`Demotion targets for Node 0: null`，最后 `[0.945615] clk: Disabling unused clocks`，无 panic；随后仍由 31s 看门狗复位。结论：新卡点在 `clk_disable_unused()`（`drivers/clk/clk.c`）中，时钟框架开始关闭未被引用的时钟时挂住；尚未到 `genpd_power_off_unused`（下一项应有 `PM: genpd: Disabling unused power domains` 日志）。
- `out/expdb-t42-after-reboot2.bin` SHA-256 `77de8f8588478ab2fcb2576b15b5a2d5149abfe0b0a70413da37cbdd37c33b78`，其中 `0x12fe8d6 kernel real kernel_sz=0x00a6f8fd`（T42 大小 10,942,717）且 `lk boot mode = 0`，确认实际加载 T42。
- 用户反馈的启动画面：手机有时黑屏，有时为照片所示的浅蓝底密集竖线，无稳定菜单文字。该现象出现在启动阶段；T42 是第一个能走到 `fb_logo_late_init` 的版本，时间上与内核开始触碰 framebuffer/显示初始化吻合，但尚不能断定浅蓝竖线由 `fb_logo_late_init` 产生还是 LK/recovery/面板初始化残留。屏幕不作为进度判据，以 pstore trace/console 为准；后续需要专门的 DRM/DSI/panel/framebuffer 显示 bring-up 来给确定结论。
- T42 取证后已恢复 boot `70b75d62…`；recovery/vbmeta 未变，`/cache/boot-t42.img` 已删。

## 22. T43 的教训与 T44：标准 `ignore_unused` 参数放进主 cmdline，内核完成全部初始化（2026-12-19 23:32–23:38）

- 标准参数已确认存在于本树：`drivers/clk/clk.c:1521 __setup("clk_ignore_unused")`；`drivers/pmdomain/core.c:1273 __setup("pd_ignore_unused")`；`drivers/regulator/core.c:6413 __setup("regulator_ignore_unused")`。它们让未用时钟/电源域/稳压器的 late cleanup 直接返回，是 bring-up 常用降级开关（可能增加功耗，不是根因修复）。
- 先制作 T43 `out/boot-t43-ignore-unused.img`（SHA-256 `ac04162c…`），用 `scripts/append-boot-cmdline.py` 把三参数追加到 boot v2 的 `extra_cmdline`（偏移608..1631）。QEMU 改成按规范把 main+extra 直接拼接后测试通过，但真机两次重启 pmsg 仍为 T42 的 `1eba4fd3…`。`out/expdb-t43-attempts.bin` 显示 `kernel_sz=0x00a6f8fd`、boot mode0，内核被加载两次（T42/T43 同镜像内核）但 LK 打印的完整 `g_cmdline` 中没有 `clk_ignore_unused/pd_ignore_unused/regulator_ignore_unused`，末尾仍为 `rdinit=/nonexisten root=/dev/ram ...`。结论：**该机 LK 只读取 boot v2 的前512字节 main cmdline，忽略 extra_cmdline**；此前模板把 `rdinit=/nonexistent panic=0` 拆成 main 的 `/nonexisten` + extra 的 `t panic=0`，真机上实际 rdinit 是无效的 `/nonexisten`（QEMU 早先错误地插空格拼接也未忠实反映这一点）。T43 内核行为与 T42 相同，真实 pstore 内容因内核相同可逐字节一致；T43 不能作为三参数有效性的证据。已恢复 boot。
- 新增 `scripts/rewrite-boot-main-cmdline.py`：取真实 main+extra 合并文本，删除非必需调试词、追加所需参数、断言 <=511字节，写回 main[64:576] 并清空 extra[608:1632]。T44 删去 `ignore_loglevel keep_bootcon printk.devkmsg=on nodebugmon noirqdebug`（保留 `loglevel=8 kasan=off log_buf_len=4M` 等），主 cmdline 510字节：
  `bootopt=64S3,32N2,64N2 console=ttyS0,921600n8 earlycon=mtk8250,mmio32,0x11002000 loglevel=8 androidboot.hardware=mt6765 androidboot.init_fatal_reboot_target=recovery androidboot.serialconsole=0 kpti=off cgroup_disable=pressure cgroup.memory=nokmem,nosocket kasan=off log_buf_len=4M firmware_class.path=/vendor/firmware ramoops.mem_address=0x47c90000 ramoops.mem_size=0xd0000 ramoops.pmsg_size=0 ramoops.console_size=0x40000 rdinit=/nonexistent panic=0 clk_ignore_unused pd_ignore_unused regulator_ignore_unused`
- T44 复用 T42 `Image.gz`，产物 `out/boot-t44-maincmd-ignore-unused.img` 12,496,896 字节，SHA-256 `9bf1532902e8ed084cbd935b8516b6b3b94352fd191d6e39f5b0322354c87faa`。QEMU PASS（`out/qemu-t44-el2-boot-6g/`），串口确认三参数进入 cmdline 且未被列为 unknown；trace 1641条至 `console_on_rootfs_done` 后预期 VFS panic。
- 用户授权后仅写 boot：`dd bs=2048 count=6102`，设备端/读回前缀 `9bf15329…` 一致；整 boot 分区 `aad6577e4c7e108357636aac64efb0b239515c3c4b6bd74c8e07e6712411ccd9`；recovery/vbmeta 未变；日志 `out/t44-flash-and-readback-20261219.txt`。重启 73.2 秒后 r48 上线，本次第一次即取得新记录，pstore mtime 23:31。
- **T44 真机结果（关键里程碑）**：`out/t44-pmsg-attempt1.bin` SHA-256 `8d21233813cd5314437dd12e997a7059134555969d9330e705d61f17d467c4c8`；解码 setup 8/8、R1..R8全部、水印4096、trace **1641/1641全部符号化**，完整记录 `out/t44-real-trace-decoded.txt`。最后24项依次为 `software_resume_initcall → fb_logo_late_init → amba_stub_drv_init → clk_disable_unused → imx_clk_disable_uart → genpd_power_off_unused → balloon_wait_finish → regulator_init_complete → ladder_late → of_platform_sync_state_init → level_done:late(0xe1000007) → do_basic_setup_done(0xe1e1b451) → kernel_init_freeable_after_do_basic_setup(0xe1b451c5) → wait_for_initramfs_done(0xe1f00d00) → console_on_rootfs_done(0xe1e1f00d)`。**所有 initcall 级别（early/pure/core/postcore/arch/subsys/fs/device/late）全部完成，do_basic_setup 返回，initramfs 解包/等待完成，console_on_rootfs 已执行。** 未出现 `kernel_init_freeable_returned`、`async_synchronize_full_done`、`about_to_run_init`，原因是接下来在 kernel_init_freeable 内进入 prepare_namespace 并 panic，而不是卡住。
- 对应 console `out/t44-console-attempt1.bin` 26,165 字节、365行，SHA-256 `758cb1f986efba496b6a8d57208fbc2fdb4817cbc62addfb52601035b2b354fc`，`#54 ... #?` 行确认 T44 内核。关键末尾：`[0.888923] clk: Not disabling unused clocks`、`[0.889506] PM: genpd: Not disabling unused power domains`（证明参数真实生效；regulator 同理由参数跳过）、`[0.890860] /dev/root: Can't open blockdev`、`[0.891429] VFS: Cannot open root device "/dev/ram" or unknown-block(1,0): error -6`、`[0.895765] Kernel panic - not syncing: VFS: Unable to mount root fs on unknown-block(1,0)`，调用栈 `panic → mount_root_generic → mount_block_root → mount_root → prepare_namespace → kernel_init_freeable → kernel_init → ret_from_fork`，随后 `SMP: stopping secondary CPUs`、`Kernel Offset: disabled`。panic 原因是测试 cmdline 故意设置 `rdinit=/nonexistent`，内核回退挂载 root=/dev/ram 失败；没有新的挂起/缺页异常。此前 T39-T43 的 warning `gic_irq_domain_translate`、pinctrl -EINVAL、SPI/cpufreq 缺时钟等仍是待修质量问题，但已不阻止内核初始化完成。
- `out/expdb-t44-attempt1.bin` SHA-256 `7ba5f533b21ac2c0e0ddbb8dedaea9f04c8aac61624700f334bb56988a68d3a5`，`0x1234e51 kernel_sz=0x00a6f8fd`、boot mode0，且全分区 `clk_ignore_unused/pd_ignore_unused/regulator_ignore_unused` 各出现2次，证明 LK 真正传递。
- 取证后恢复 boot `70b75d62…`，recovery/vbmeta 未变，临时文件清理。**结论更新：T42/T43 的“内核初始化卡在 clk_disable_unused”已由 T44 实际启动证据越过；当前 6.12 内核已能在 MT6762G 真机完成全部 initcall 并走到根文件系统挂载阶段。** 之前对剩余工期“到达用户态还需数天”的估计因此可以下调：内核侧这一里程碑已提前实现，主要未知转为用户态/平台驱动兼容。

## 23. 下一步 T45：让内核执行 ramdisk 里真实的 Android `/init`（离线候选已生成，未刷机）

- 检查 T44 模板 ramdisk：gzip 解压后3,220,224字节 newc cpio，11个条目：`debug_ramdisk/ dev/ fstab.mt6762(11868B) fstab.mt6765(11868B) init(3,195,144B) metadata/ mnt/ proc/ second_stage_resources/ sys/ TRAILER!!!`。这是 Android first-stage initramfs，`/init` 是实际可执行文件。之前为隔离内核诊断显式设置 `rdinit=/nonexistent` 阻止了它运行；现在内核侧已跑通，可以移除这个测试占位。
- `scripts/rewrite-boot-main-cmdline.py` 已在离线生成原始 T45 real-init 候选，SHA-256 `c29388a689f5e3f1473fa7527bc099fb112dcea383275eef9bf87eb3e3738f7f`，12,496,896 字节：与 T44 相同内核、厂商 ramdisk、dtb及三个 ignore-unused 参数，仅从主 cmdline 删除 `rdinit=/nonexistent`（main 490字节，extra为空）。LK 仍会在末尾追加自己的 `root=/dev/ram` 等参数。**该厂商 init 候选尚未刷写；为免与用户选择的安全路线混淆，文件后来改名为 `out/boot-t46-stock-init-pending.img`，编号 T46、等待另行授权。** 进一步检查显示厂商 ramdisk 的 fstab 含 userdata/metadata/cache 等可写挂载项，直接执行存在修改机器数据风险，因此没有直接刷它。

## 24. T45 安全最小用户态自检：自定义 AArch64 initramfs（离线 QEMU PASS，尚未刷机）

- 用户明确选择“先做安全的最小用户态自检”。目标：T44 同一内核，仅把厂商 Android ramdisk 换成我们自己编译的极小静态 ELF；程序由内核作为 PID 1 执行，在 EL0 用原始 syscall 把三条证据写入 `/dev/kmsg` 后 `exit(0)`，让内核打印 `Attempted to kill init! exitcode=0x00000000` 并由既有看门狗复位。不执行挂载磁盘/分区逻辑、不写任何闪存、不加载厂商 init。
- `scripts/user-selftest-init.c`：无 libc/无外部依赖；`sc6()` 用 aarch64 `svc #0` 原始调用。`getpid`(172) 得1、`getuid`(174) 得0、`openat`(56) 打开 `/dev/kmsg` O_WRONLY|O_CLOEXEC，返回 fd3（说明内核已自动挂 devtmpfs）；若失败则 mknodat(33)/mount devtmpfs 兜底；`write`(64) 写 `<6>T45USER:...` 到 kmsg；`exit`(93) 退出。标记：`T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0`、`T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok`、`T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1`。程序内部未调用 mount（`mount_ret=0`仅表示兜底分支未执行），无任何块设备文件/系统调用。
- 工具链为 WSL Ubuntu-24.04 `/usr/bin/clang`/ld.lld 18.1.3（与内核同版本）。编译命令核心：`--target=aarch64-linux-gnu -O2 -std=gnu11 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-pic -fno-pie -nostdlib -static -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Werror`。PowerShell 调 clang 时 `-Wl,...` 参数必须各自加引号，否则逗号被 PS 解析；`-no-pie` 驱动参数在 clang18 会报 unused，不要加。产物 `out/t45-miniuser-init.elf`：3,504字节，SHA-256 `fdfa04a6e6be07aa1baaaf36724ee3993bf66fda4caedf64b7e1917a7f0b4836`；readelf确认 ELF64 AArch64 EXEC，入口0x201200，仅 R / RX 两个 LOAD 与GNU_STACK，无 INTERP、无DYNAMIC。
- `scripts/pack-miniuser-boot.py`：验证ELF后生成newc cpio，仅两条目 `dev`目录与 `init`(ELF)，trailer；`out/t45-miniuser.cpio`3860字节 SHA-256 `328fe5a1e8a028d20174154e1f85c7549a8c832d96ce554d26fd592ea757fb0c`；gzip(mtime=0) `out/t45-miniuser.cpio.gz` **1,935字节** SHA-256 `980c2499a099c45abae54c8e42c33940a5f6edaf09c3f98d37acbc43af16aee7`。脚本解析boot v2各段、只替换ramdisk，更新ramdisk_size、重算id=SHA1(kernel+ramdisk+second) 20字节+12零填充；按新ramdisk长度重排后续DTB，保留kernel_addr0x40080000/ramdisk_addr0x51b00000等与dtb内容。之前修过一个脚本bug：struct `<8I` 要求32字节而SHA1仅20字节，改为 `<32s` 零填充。
- **模板教训**：第一次打包误用仍在main含 `rdinit=/nonexistent` 的T44镜像，导致QEMU显示initramfs解包成功却仍VFS panic。最终必须用已移除该占位符的同内核镜像作模板。最终 `out/boot-t45-miniuser.img` **11,077,632字节（5409页）**，SHA-256 `ddec82f9f3cd06d4b7c9750cdc24d44854a6a3bdc9dc1c2b8afc2cd52909373d`。内部布局：kernel@2048 10,942,717B不变；新ramdisk@10946560仅1935B（padding到2048）；dtb@10948608（原12367872）126,985B；kernel/DTB逐字节保留已断言。主cmdline无rdinit，tail `...rdinit? none... panic=0 clk_ignore_unused pd_ignore_unused regulator_ignore_unused`（无rdinit=/nonexistent），仍保留ignore-unused三参数。原厂商ramdisk保留在 `out/boot-t46-stock-init-pending.img` 供以后T46授权测试。
- `scripts/qemu-t39.py` 增 `--userspace-selftest`：加载boot ramdisk到0x51b00000并在FDT `/chosen`写 linux,initrd-start/end；仅此模式从QEMU宿主模板ARGS去掉硬编码 rdinit=/nonexistent（前两次失败正是此项与错误T44模板叠加，均未上真机）。自检模式断言T45USER三标记、kmsg写入ret>0、`Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`，且trace最后为 `about_to_run_init`（0xe1e1a11a），比T44多出 kernel_init_freeable_returned(0xe1e1f1e1)、async_synchronize_full_done(0xe1a511c1)、about_to_run_init(0xe1e1a11a)。
- **离线验证最终证据** `out/qemu-t45-miniuser-el2-final/`：`result.txt` 最后 PASS；`serial.log` 有 `T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0`、`KMSG-WRITE ret=71 syscall-svc0-userspace-ok`、`SELFTEST-OK no-storage-touched exiting-pid1`，随后预期 PID1 panic；`pmsg.bin` SHA-256 `37895c8566451fabb50ca2e3e0837b5068fa366f1f9f804da04c0b69bf097549`，setup8/R1..R8/水印4096/trace **1644条**全解析，last=0xe1e1a11a about_to_run_init。QEMU有自身的`[Firmware Bug]: Kernel image misaligned at boot`是测试stub加载布局提示，历史上每次都有，真机无此问题。控制台可能因QEMU重复输出同条日志；不影响断言。
- 真机当前仍在线 r48 recovery，boot已恢复 `70b75d62…`，T45-mini **尚未写入手机**。下一步需用户明确授权仅写boot为 `out/boot-t45-miniuser.img`（预计dd bs=2048 count=5409）；取证时从r48挂载pstore读 `console-ramoops-0` 寻找 `T45USER` 三标记、`Unpacked initramfs`、panic `Attempted to kill init! exitcode=0x00000000`，同时可拉pmsg验证trace到 `about_to_run_init`。成功后严格证明6.12在真实MT6762G上进入EL0并运行用户程序；然后再决定是否/如何做受控的Android init移植（可考虑先审计/改装安全initramfs，而非直接执行会碰分区的厂商init）。

## 25. T45 真机成功：MT6762G 上 Linux 6.12 实际进入 EL0 并执行用户态程序（2026-12-19 23:43–23:45）

- 用户确认“仅写 boot 测试 T45”后，核对设备为 r48 recovery、boot=`70b75d62…`、候选哈希 `ddec82f9…`。仅推 `/cache/boot-t45-mini.img` 并核对设备端哈希，`dd bs=2048 count=5409` 写 11,077,632 字节，sync；读回前缀 `ddec82f9…` 与候选一致。写后整 boot 分区 SHA-256 `ea04fc24d69ee278f9fe92a9f9517e534469c064f4096032580a81478953d2e7`；recovery `4d39e59f…`、vbmeta `0038b749…` 未变。记录 `out/t45-miniuser-flash-and-readback-20261219.txt`。没有执行厂商 `/init`，没有挂载或写 userdata/metadata/cache/system 等分区。
- 一次 `adb reboot` 后 **76.4 秒** r48 recovery 重新上线（r48本身 uptime约11秒），pstore mtime 23:38，取得全新真机记录。**真机 pmsg** `out/t45-pmsg-attempt1.bin` 65,524字节，SHA-256 `637f33143d7221725c2d6658b19c23b42239d9eaf23a284ac7ff0fbaa0c71e4d`；解码 setup 8/8、R1..R8、水印4096、trace **1644条全部可符号化**（重定位偏移+0x80000），完整 `out/t45-real-trace-decoded.txt`。最后8项：`level_done:late(0xe1000007)`、`do_basic_setup_done(0xe1e1b451)`、`kernel_init_freeable_after_do_basic_setup(0xe1b451c5)`、`wait_for_initramfs_done(0xe1f00d00)`、`console_on_rootfs_done(0xe1e1f00d)`、`kernel_init_freeable_returned(0xe1e1f1e1)`、`async_synchronize_full_done(0xe1a511c1)`、`about_to_run_init(0xe1e1a11a)`。相较T44，新增后三项，说明内核已成功返回初始化函数并走到启动用户进程的最后钩子。
- **真机 console** `out/t45-console-attempt1.bin` 26,360字节，SHA-256 `b941c849265254b2a72efb107006e59672d51f4cd0116d5f3b8c2035c0317083`。第二行确认 `Linux version 6.12.97-gf9211ef4472f-dirty ... #54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026`；关键实际输出（每标记恰好1次）：
  - `[0.292372] Unpacking initramfs...`
  - `[0.908882] T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0`
  - `[0.909819] T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok`（首次向/dev/kmsg写71字节成功返回）
  - `[0.910630] T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1`
  - `[0.911461] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`
  - `[0.912441] CPU: 2 UID: 0 PID: 1 Comm: init Tainted: G W 6.12.97-gf9211ef4472f-dirty #54`；`Hardware name: MT6762G (DT)`。
  - panic栈：`dump_backtrace → show_stack → dump_stack_lvl → dump_stack → panic → do_exit → do_group_exit → invoke_syscall → el0_svc_common → do_el0_svc → el0_svc → el0t_64_sync_handler → el0t_64_sync`。CPU2从EL0执行svc系统调用返回用户态后再次syscall exit，PID1退出触发内核panic。这是真机实际EL0用户态执行的直接硬件证据，不是仅凭ELF/QEMU推断。
  - `[0.927685] pstore: backend (ramoops) writing error (-28)`是在panic时console日志已满导致尾部追加写失败；关键标记、panic和调用栈都已完整保存。之前日志中`Tainted [W]`来自启动期既有的GIC/时钟等warning，不是自检程序造成的异常。
- `out/expdb-t45-attempt1.bin` 20,971,520字节，SHA-256 `4be73d14b5419d275dcd2f0489404478225f4a00ded54d909313974b7f97e570`；`0x1346e67 kernel real kernel_sz=0x00a6f8fd`、`0x13503be lk boot mode = 0`，三个ignore-unused参数各出现3次；历史T44记录仍在，LK确有加载跳转且pstore新证据吻合。
- 取证后在同一次r48 recovery中把校验过的 `out/boot-pre-t39-70b75d62.img` 写回boot，读回 `70b75d62…`；recovery/vbmeta仍原值，临时cache镜像已清理。**真机当前回到原备份启动状态。**
- 意义：项目从“无证据、启动早挂/看门狗”推进到“6.12完成全部内核初始化并进入EL0执行我们自己编译的静态用户程序，完成raw syscall写内核日志后正常exit”。这验证了内核核心、MMU、异常级别切换、initramfs解包、ELF加载、系统调用与看门狗恢复链路。**边界要说清楚：T45是驻留内存的最小诊断init，不是Android init/zygote/UI；尚未运行任何厂商用户态或挂载Android分区，屏幕显示与Android驱动兼容仍基本未动。** 下一步应逐步把诊断init演化成受控用户态：先只读探测设备/驱动状态、再决定如何替换或审计厂商first-stage init，避免直接运行含可写userdata/metadata/cache的fstab造成不可逆改动。
