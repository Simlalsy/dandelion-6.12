# dandelion-6.12

## T58 · 真机只读挂载五个 Android 分区 / Five read-only mounts on hardware

**2026-12-20，[T58 真机测试通过](docs/29-t58-hardware-result.md)。** Redmi 9A 上的 Linux 6.12 从真实 `super` 依次只读挂载 `system`、`vendor`、`product`、`system_ext`、`odm`，五次卸载均成功。诊断 PID 1 确认 `system/bin/init` 的 AArch64 ELF64 文件头符合预期，并读到 `init.rc` 的首字节。Android init 和 zygote 均未运行，AVB、dm-verity 和显示仍待验证。

[T58 取证变体](docs/28-t58-evidence-capture.md)沿用 T56 的 #68 内核和 T57 的检查代码。新 LK 记录中的 4,242 B ramdisk 与候选匹配。活动控制台记录了 `DONE mounted=5 init=1` 和 `HOLD`，约 2 秒后 PID 1 主动退出，触发预期的 panic。用户在场手动恢复后，已取证并还原原厂 boot，保护分区摘要核对通过。看门狗复位可能引起重复启动，后续真机测试需重新授权。

T58 mounted and unmounted all five Android logical partitions read-only on a Redmi 9A and checked the init ELF header without executing it. PID 1 exited deliberately to preserve evidence. The original boot partition was restored after manual recovery.

## T57 · 只读 Android 存储探针 / Read-only Android storage probe

**离线验收通过；真机执行证据未证实。** [T57 真机尝试](docs/27-t57-hardware-attempt.md) 只进行了一次单独授权的写入和启动。写入与回读正确，随后工具在 recovery 重新看到设备并成功取证；但取回的控制台与上次 T56 逐字节相同，没有本轮标记，因此不能宣称手机上的挂载或驻留已成功。设备已还原原厂 boot，最终哈希通过复核。T57 沿用 T56 的 #68 内核、两份设备树和启动参数。只替换诊断 ramdisk，并更新对应的长度和镜像 ID。恢复环境只读检查确认这台非 A/B 设备的 `super` 为 4.5 GiB，slot 0 的主备元数据一致，五个目标分区均为单段 ext4。slot 1 的内容不同，探针不使用它。

[布局生成器](scripts/t57_layout.py) 校验 geometry、LP 10.0 校验和、分区名、只读属性及不重叠的边界。实机快照通过，15 个异常输入被拒绝。[静态 PID 1](scripts/user-storage-init.c) 在启动时复核板型、GPT 标签、容量、主备有效元数据和全部超级块。依次对 `system`、`vendor`、`product`、`system_ext`、`odm` 建立只读、限长、自动释放的 loop 映射，用 `ro,noload,nodev,nosuid,noexec,nosymfollow,noatime` 挂载，检查文件后卸载。只读取 `system/bin/init` 的 ELF 头和若干文件的首字节。无需执行 Android 程序或访问 `userdata`、`metadata`、`cache`。该诊断不验证 AVB 或 dm-verity。

[QEMU 回归](scripts/qemu-t57.py) 使用临时的 ARM64 Image 副本切换到 virt 设备树，直接加载候选中的 ramdisk。虚拟磁盘使用已核验的 LP 布局和合成的 ext4 文件。正常组验证五次挂载和卸载、模拟的 AArch64 init 头、init.rc、五个 build.prop 以及第 2、35 秒的存活标记。损坏备份元数据、ext4 需要日志恢复和缺盘三组均零挂载，并在第 2 秒仍有存活标记。四组均通过。手机上的硬件看门狗行为需单独验证。

[T58 取证变体](docs/28-t58-evidence-capture.md)只改变了检查结束后的行为。T57 常驻 ELF 重编后 SHA-256 不变，两种模式的四组 QEMU 验收均通过。[T58 真机结果](docs/29-t58-hardware-result.md)验证了共用探针的读盘能力，T57 常驻模式的真机表现仍待确认。

<details>
<summary>离线复现与取证 / Reproduction and evidence</summary>

从仓库根目录在 Linux 下运行。准备 T56 的 ACK 源码、已验证的 T56 boot 模板及其板级 DTB。在本地 `out/t57-lp-head.bin` 保留目标设备 `super` 的前 67 个 4096 字节块（274,432 字节）。私有快照、生成头文件、镜像和原始日志均留在 `out/`。

```sh
K=/root/src/ack-6.12-t48
make -C "$K" ARCH=arm64 LLVM=1 headers
python3 -B scripts/t57_layout.py out/t57-lp-head.bin out/t57-layout.h
clang --target=aarch64-linux-gnu -Os -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables \
  -fno-pic -fno-pie -nostdlib -static -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none \
  -Wl,-z,max-page-size=4096 -isystem "$K/usr/include" -Iout \
  scripts/user-storage-init.c -o out/t57-init.elf
python3 -B scripts/pack-miniuser-boot.py out/boot-t56-scpsys-infracfg-diag.img out/t57-init.elf \
  --prefix out/t57-system-ro --boot out/boot-t57-system-ro.img
python3 -B scripts/qemu-t57.py out/boot-t57-system-ro.img out/t57-lp-head.bin
```

本次候选 11,091,968 字节，SHA-256 `df5be93ab3d65d577e7efec8b0e9546bfbe007684e4b9716057402b8fdd71aad`。gzip ramdisk 4,217 字节。逐字节核对内核、命令行、载入地址、厂商 DTB、尾部和 newc 内的 init。生成结果依赖本机 LP 布局和工具链。

真机操作遵循[刷机安全记录](docs/15-flash-safety.md)。本候选没有 ADB、显示界面或自动回滚。完成检查或拒绝访问后，PID 1 都会休眠驻留。操作者需在场用音量上和电源键手动返回 recovery，取证后用当次完整备份还原 boot 并复核三分区。抓到 expdb 后运行 `python3 -B scripts/t57-console.py out/expdb-after-t57.bin`。该工具只读取 6.12 活动控制台环。缺少本次 T57 专属标记时，不能从内核版本或旧 panic 推断测试结果。35 秒存活需单独确认 `ALIVE seconds=35`。

</details>

The four QEMU cases passed with the candidate ramdisk. The clean fixture reached the 35-second heartbeat after five read-only mounts and unmounts. All three rejection cases kept PID 1 alive without mounting any partition. Android init was inspected as data only. On hardware, a single authorized run restored the original boot and recovered valid evidence of the write, but the captured console was byte-identical to T56 and contained no T57 markers. Whether T57 executed or resident logs were discarded remains unproven. See the [hardware attempt report](docs/27-t57-hardware-attempt.md).

> **2026-12-20 最新真机结果 — T56 驱动层成功：** 单独授权的 T56（#68，仅给 MD1/CONN/MFG 补 `mediatek,infracfg`）在真机上完成整个 SCPSYS 探测：`mfg`、嵌套 `mfg_core0` 上电返回 0，输出 `scpsys provider added`，T55 的空 regmap Oops 不再出现；运行时还看到 `cam/isp/vcodec/disp` 域实际成功 `power_off done`。随后 `mtk-iommu 10205000.m4u` 成功绑定四个 SMI LARB，`smi_common`、四个时钟驱动全部 bound，平台设备统计 **63 个中 29 个 bound、`devices_deferred` 为 0 行**，诊断完成 **643 条记录**。用户报告设备仍反复重启，最后由用户**手动重启回 recovery**；并观察到类似之前的**黑屏但背光仍亮**。日志表明本轮 T56 驱动和诊断已走完：ramdisk 的 PID1 按设计退出触发 `Attempted to kill init` panic，boot 未还原前再次启动会重复同一诊断；显示域被运行时关断而无 DRM/背光控制，可能与用户观察的黑屏/背光有关，尚未证实。取证后已还原并核验原厂 boot，设备留 recovery；驱动绑定成功不等于显示或 Android 用户态已打通。详见 **[T56 真机结果](docs/26-t56-hardware-result.md)**。 / **Latest hardware result — T56 passes at driver level:** T56 (#68, adding the missing `mediatek,infracfg` references for MD1/CONN/MFG) completed the full SCPSYS probe on hardware: `mfg` and nested `mfg_core0` powered on, `scpsys provider added` appeared, and the T55 NULL-regmap Oops was gone. Runtime calls also powered off `cam/isp/vcodec/disp` successfully. `mtk-iommu 10205000.m4u` then bound all four SMI LARBs; `smi_common`, all four clock providers and SCPSYS are bound, **29 of 63 platform devices bound, `devices_deferred` has 0 lines**, and diagnostics completed **643 records**. The user reports repeated reboots ending with a **manual return to recovery**, plus the same kind of **black screen with backlight still on**. The captured log shows T56's driver/diagnostic run completed: diagnostic PID1 intentionally exited, triggering `Attempted to kill init`; until the original boot is restored, each reboot repeats that same diagnostic. Runtime power-down of unused display-related domains without a DRM/backlight driver is a plausible, unproven link to the observed black screen/backlight. After capture the original boot was restored and verified; the device remains in recovery. Driver binding is not display or Android userspace bring-up. See **[T56 hardware result](docs/26-t56-hardware-result.md)**.

> **2026-12-20 后续真机更新 — T55：** T55（#67，T54 基础上开启 `CONFIG_MTK_SCPSYS_PM_DOMAINS=y` 并仅加 `T55:` 探针）已获单独授权上机。真机日志显示 SCPSYS 依次完成 DPY、DISP、ISP、CAM、VCODEC、IFR、MFG_ASYNC 上电，随后在 `mfg` 域释放总线保护时因 `pd->infracfg == NULL` 触发 NULL 指针 Oops（`regmap_write ← scpsys_bus_protect_clear`）。设备出现多次重启，**最后由用户手动长按恢复至 recovery**，并非自动稳定回滚；取证后已还原并核验原厂 boot。根因是 ACK 6.12 旧式驱动要求每个 domain 节点提供 `mediatek,infracfg`，而 MT6765 DTS 的 MD1/CONN/MFG 三个带 INFRA 总线保护的域缺少该属性。下一离线修复 T56（#68）只补这三个 phandle 引用，32,157 字节新 DTB 已重新编入并验收；随后已获单独授权完成真机测试，见上方 T56 最新结果。详见 **[T55 真机结果](docs/24-t55-hardware-result.md)** 与 **[T56 离线候选](docs/25-t56-scpsys-infracfg-candidate.md)**。 / **Later hardware update — T55:** T55 (#67, T54 plus `CONFIG_MTK_SCPSYS_PM_DOMAINS=y` and logging-only `T55:` probes) was separately authorized and booted. Hardware logs show SCPSYS completing power-on for DPY, DISP, ISP, CAM, VCODEC, IFR and MFG_ASYNC, then hitting a NULL-pointer Oops in `mfg` bus-protection release because `pd->infracfg == NULL` (`regmap_write ← scpsys_bus_protect_clear`). The device rebooted repeatedly and was **manually returned to recovery by the user**, not automatically rolled back; after capture the original boot was restored and verified. The ACK 6.12 driver expects `mediatek,infracfg` on each protected domain, but the MD1/CONN/MFG nodes in the MT6765 DTS omit it. Offline T56 (#68) adds only those three phandle properties and embeds the rebuilt 32,157-byte DTB; it passed static verification and was later separately authorized and booted; see the latest T56 result above. See **[T55 hardware result](docs/24-t55-hardware-result.md)** and **[T56 offline candidate](docs/25-t56-scpsys-infracfg-candidate.md)**.

> **2026-12-20 更新 / Update — T46–T54：** T46 替换 boot DTB 导致重启循环；T47–T49 证明保留原厂 DTB、仅在运行时切到内嵌 mainline FDT 可行，并定位 pwrap 时钟与 PMIC IRQ 缺口。T50b（#63）真机验证 `ifr_pmic_ap` 时钟 gate 修复；T51（#64）补齐 MT6765 EINT-only 虚拟 GPIO180–190 后，真机注册 IRQ 160、绑定 `mt6357-regulator` 并枚举 33 个 regulator，eMMC 主机绑定但卡在 32 位 DMA 高地址溢出 `-28`。**T52 真机验证成功**：启动参数改为 `swiotlb=force` 后，64 MiB software IO TLB 生效，DMA 溢出消失，eMMC 以 HS200 识别为 `S0J39D 116 GiB`，出现 `mmcblk0`、43 个分区、`mmcblk0boot0/1` 与 RPMB，诊断完成 569 条记录。**T54 已另行授权并完成真机启动**（#66，82.2 秒回连，诊断完成 622 条记录）：四个 MT6765 时钟驱动 `clk-mt6765-{mm,img,vcodec,cam}` 全部绑定，已绑定平台设备 18→22；但 `smi_common` 和四个 LARB 仍因 `10006000.clock-controller:power-controller not ready`（SCPSYS genpd 未注册）deferred，M4U 仍未绑定，T53 中间候选未单独刷入。T52 与 T54 取证后均已立即恢复并核验原厂三分区哈希，设备现留 recovery。显示/DRM、面板 DTS、根文件系统挂载与 Android 用户空间仍未打通。完整记录见 **[T46–T52 报告](docs/18-runtime-fdt-t47.md)**、**[T52 真机结果](docs/21-t52-hardware-result.md)**、**[T54 真机结果](docs/22-t54-hardware-result.md)**、**[离线进度日志](docs/19-offline-progress.md)** 与 **[测试/回滚交接单](docs/20-offline-handoff.md)**。 / T46 direct DTB replacement reboot-looped; T47–T49 established the runtime mainline-FDT switch and located pwrap/PMIC IRQ gaps. T50b (#63) hardware-verified the `ifr_pmic_ap` clock gate. T51 (#64) added MT6765 EINT-only virtual GPIO180–190, registered IRQ 160, bound `mt6357-regulator` with 33 regulators and a bound eMMC host, blocked on a 32-bit high-address DMA overflow (`-28`). **T52 passed hardware verification:** `swiotlb=force` enabled a 64 MiB software IO TLB, removed the overflow, and eMMC enumerated as HS200 `S0J39D 116 GiB` with `mmcblk0`, 43 partitions, `mmcblk0boot0/1` and RPMB; diagnostics completed 569 records. **T54 was separately authorized and booted on hardware** (#66, recovery reconnect after 82.2 s, 622 diagnostic records): all four MT6765 clock drivers `clk-mt6765-{mm,img,vcodec,cam}` bound (bound platform devices 18→22), but `smi_common` and all four LARBs remain deferred on `10006000.clock-controller:power-controller not ready` because the SCPSYS genpd provider is not registered; M4U remains unbound. Intermediate T53 was not flashed separately. After both T52 and T54, the original boot was restored immediately and all three partition hashes were verified; the device is in recovery. Display/DRM, panel DTS, root filesystem mounting and Android userspace are still not brought up. See the bilingual **[T46–T52 report](docs/18-runtime-fdt-t47.md)**, **[T52 hardware result](docs/21-t52-hardware-result.md)**, **[T54 hardware result](docs/22-t54-hardware-result.md)**, **[offline progress log](docs/19-offline-progress.md)** and **[test/rollback handoff](docs/20-offline-handoff.md)**.

Bringing the Android kernel of **Redmi 9A (codename `dandelion`, MediaTek MT6762G)** from vendor Linux 4.19 to **AOSP ACK Linux 6.12**.

把 **Redmi 9A（代号 `dandelion`，联发科 MT6762G）** 的 Android 内核从厂商 Linux 4.19 移植到 **AOSP ACK Linux 6.12** 的开源移植记录、可复现实验工具与贡献者交接仓库。

**[简体中文](#简体中文) | [English](#english)**

> **Safety first / 安全第一:** Never flash an experimental kernel to `recovery`, and never write a partition without a verified backup and an explicit recovery plan. Read [`docs/15-flash-safety.md`](docs/15-flash-safety.md) before any device write. The work reported here ran only on the maintainer's specific unlocked test device; it is not a generic flashing guide.
>
> 绝不要把实验内核刷入 `recovery`；没有经过校验的备份和明确的救砖方案，不要写任何分区。任何设备写入前先读 [`docs/15-flash-safety.md`](docs/15-flash-safety.md)。本文中的真机结果只来自维护者这台已解锁的特定测试机，不是通用刷机教程。

---

## 简体中文

### 当前状态

**截至 2026-12-19 23:46（UTC+8）：Linux 6.12 已在真实 MT6762G 手机上完成全部内核初始化，进入 EL0 用户态，执行我们自己编译的程序，经 `svc` 发起系统调用、写入内核日志并退出。**

这证明了内核核心启动链路可用，但**不是 Android 已启动到桌面**：当前执行的是仅驻留内存的最小诊断 `init`，不是厂商 Android `init`、zygote、SurfaceFlinger 或任何 Android 框架。

| 项目 | 当前结论 |
|---|---|
| 真机内核 | `6.12.97-gf9211ef4472f-dirty`，构建 `#54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026`，Ubuntu clang/LLD 18.1.3 |
| 已完成并实测 | 全部 initcall 级别、`do_basic_setup` 返回、initramfs 解包、ELF 加载、EL0 系统调用、PID 1 退出、看门狗复位回 r48 recovery |
| 真机 trace | 1644/1644 条全部解析；最后一条 `about_to_run_init` |
| Android 用户态 | 尚未运行厂商 first-stage `init`，未挂载 userdata/system，未验证 Android 框架 |
| 主要待办 | 恢复/根治被绕过的可选子系统、存储/显示等平台驱动、安全的 Android 用户态 bring-up |

真机 console 的核心证据（T45，原始 pstore 记录）：

```text
[    0.292372] Unpacking initramfs...
[    0.908882] T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0
[    0.909819] T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok
[    0.910630] T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1
[    0.911461] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000
```

panic 栈包含 `invoke_syscall -> el0_svc_common -> do_el0_svc -> el0_svc -> el0t_64_sync_handler -> el0t_64_sync`，并记录 `Comm: init`、`PID: 1`、`Hardware name: MT6762G (DT)`。退出 PID 1 触发 panic 是自检程序的设计终点；由既有硬件看门狗复位，随后只读回收 pstore 证据。

### 从“完全没有证据”到这里的关键步骤

- **仪器的自我修正**：早期入口探针破坏了 ARM64 启动寄存器（尤其 `x0` 中的 FDT 指针）或未对齐访问保留区；之后改为 C 阶段对齐写、独立映射，并以持久水印区分真实记录与旧数据。
- **T39**：首次获得 6.12 在真机执行的完整 console/trace；发现启动停在 `armv8_pmu_driver_init` 附近。
- **T40**：将持久 initcall tracer 写入保留的 pmsg 区，记录到 1509 个已解析事件，精确定位到 `armv8_pmu_driver_init`。
- **T41**：关闭 `CONFIG_ARM_PMU` / `CONFIG_ARM_PMUV3` 后越过 PMU，继续完成整个 device 级，定位到 `cpu_latency_qos_init`。
- **T42**：再关闭 `CONFIG_CPU_IDLE` 后完成 late 级大部分初始化，停在 `clk_disable_unused`。
- **T43（负结果）**：把三个标准 bring-up 参数追加在 boot v2 的 `extra_cmdline`，真机发现该机 LK 只读 512 字节主 cmdline，因此完全未生效。
- **T44**：把 `clk_ignore_unused pd_ignore_unused regulator_ignore_unused` 重写进主 cmdline；真机完成所有 initcall、解包 initramfs 并到达根挂载，只因故意设置的 `rdinit=/nonexistent` 按预期 VFS panic。
- **T45**：同一 `#54` 内核、同一组参数，移除了 `rdinit=/nonexistent`，把厂商 ramdisk 换成自写的 1,935 字节 gzip 极小 initramfs；真机进入 EL0，自检成功并复位。

> 说明：关闭 ARM PMU、CPU_IDLE 以及跳过未用时钟/电源域/稳压器清理属于**定位与 bring-up 降级手段**，不等于已修复它们的根因。屏幕启动时偶发黑屏或浅蓝底密集竖线也是尚未解决的显示问题；所有进度判断以 pstore/trace 为准。

### 最终可验证证据（T45 真机）

| 证据 | 大小 | SHA-256 |
|---|---:|---|
| 真机 `pmsg-ramoops-0` 原始记录 | 65,524 B | `637f33143d7221725c2d6658b19c23b42239d9eaf23a284ac7ff0fbaa0c71e4d` |
| 真机 `console-ramoops-0` 原始记录 | 26,360 B | `b941c849265254b2a72efb107006e59672d51f4cd0116d5f3b8c2035c0317083` |
| 自检静态 AArch64 ELF | 3,504 B | `fdfa04a6e6be07aa1baaaf36724ee3993bf66fda4caedf64b7e1917a7f0b4836` |
| 自写 gzip initramfs | 1,935 B | `980c2499a099c45abae54c8e42c33940a5f6edaf09c3f98d37acbc43af16aee7` |
| T45 boot 测试候选 | 11,077,632 B | `ddec82f9f3cd06d4b7c9750cdc24d44854a6a3bdc9dc1c2b8afc2cd52909373d` |

二进制与完整真机转储位于维护者本地 `out/`，按 [`.gitignore`](.gitignore) 不入库。关键原文、调用栈、解码统计、可复现命令与完整哈希均记录在双语技术报告；取证后 boot 已恢复原备份 `70b75d62…a80721`，recovery 与 vbmeta 未改动。

### 继续阅读

- **[详细双语技术报告](docs/17-bringup-report.md)**：完整原理、T32–T45 时间线、证据表、复现实验、限制、后续路线与文件清单（中文正文 + 完整 English）。
- **[贡献者指南 CONTRIBUTING.md](CONTRIBUTING.md)**：分支/PR、证据规范、真机安全、双语文档与代码风格（中英双语）。
- [`docs/16-t32-ladder-fdt-fix.md`](docs/16-t32-ladder-fdt-fix.md)：中文原始实验编年日志，T31–T45 的逐轮记录与原始哈希；内容最细，作为历史实验档案保留。
- [`docs/15-flash-safety.md`](docs/15-flash-safety.md)：真实刷机事故、MTK BROM 恢复和硬性安全规则。
- [`docs/11-current-status.md`](docs/11-current-status.md)、[`docs/14-round7-observation-solved.md`](docs/14-round7-observation-solved.md)：早期阶段状态与后来更正，阅读时注意文首时效声明。
- [`scripts/`](scripts)、[`patches/bringup_ladder.c`](patches/bringup_ladder.c)、[`kernel/`](kernel)：仪器、配置构建、打包、解码、QEMU 回归、最小用户态程序与板级补丁。

### 许可

文档与脚本：MIT。移植自 vendor 树的驱动代码及内核补丁遵循其原始 GPL-2.0（`patches/bringup_ladder.c` 已带 SPDX 标记）。第三方参考材料不属于本仓库，需按其各自许可获取。

---

## English

### Current status

**As of 2026-12-19 23:46 (UTC+8), Linux 6.12 has completed all kernel initialization on a physical MT6762G phone, entered EL0 user mode, executed our own statically linked program, performed raw `svc` syscalls, wrote kernel log records, and exited.**

This proves the core kernel boot path works. It does **not** mean Android has reached the launcher: the running program is a tiny memory-only diagnostic `init`, not vendor Android `init`, zygote, SurfaceFlinger, or any Android framework component.

| Item | Current verified result |
|---|---|
| Kernel on hardware | `6.12.97-gf9211ef4472f-dirty`, build `#54 SMP PREEMPT Sat Dec 19 23:26:01 CST 2026`, Ubuntu clang/LLD 18.1.3 |
| Proven on hardware | Every initcall level completed; `do_basic_setup` returned; initramfs unpacked; static ELF loaded; EL0 syscalls executed; PID 1 exit produced the expected panic; hardware watchdog returned to r48 recovery |
| Hardware trace | 1644/1644 entries resolved; final entry `about_to_run_init` |
| Android userspace | Vendor first-stage `init` has not been executed; userdata/system have not been mounted; Android framework is untested |
| Main open work | Root-cause/restore bypassed optional subsystems; platform drivers such as storage and display; a safely staged Android userspace bring-up |

Key hardware evidence from the T45 pstore console record:

```text
[    0.292372] Unpacking initramfs...
[    0.908882] T45USER:0001 ENTER-EL0 pid=1 uid=0 log_fd=3 mknod_ret=0 mount_ret=0
[    0.909819] T45USER:0002 KMSG-WRITE ret=71 syscall-svc0-userspace-ok
[    0.910630] T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1
[    0.911461] Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000
```

The panic backtrace includes `invoke_syscall -> el0_svc_common -> do_el0_svc -> el0_svc -> el0t_64_sync_handler -> el0t_64_sync`, with `Comm: init`, `PID: 1`, and `Hardware name: MT6762G (DT)`. Exiting PID 1 is the intended end of the self-test; the existing hardware watchdog resets the device, after which the evidence is collected read-only from pstore.

### How we got from “no evidence at all” to here

- **Fix the instrument first.** Early entry probes clobbered ARM64 boot registers, notably the FDT pointer in `x0`, or made unaligned accesses to a reserved region. Later revisions used aligned writes from C with dedicated mappings and persistent watermarks to separate fresh records from stale RAM.
- **T39:** First complete console and trace evidence of 6.12 executing on hardware. The boot appeared to stall around `armv8_pmu_driver_init`.
- **T40:** Added a persistent initcall tracer in the reserved pmsg area. Hardware recorded 1509 resolved events and pinpointed `armv8_pmu_driver_init`.
- **T41:** Disabled `CONFIG_ARM_PMU` / `CONFIG_ARM_PMUV3`, passed the PMU, completed the whole device level, and stopped at `cpu_latency_qos_init`.
- **T42:** Also disabled `CONFIG_CPU_IDLE`. Most late initialization completed; the last event was `clk_disable_unused`.
- **T43 (negative result):** Appended three standard bring-up options to boot v2 `extra_cmdline`. Hardware proved this LK reads only the 512-byte main cmdline, so the options never reached Linux.
- **T44:** Rewrote the main cmdline to include `clk_ignore_unused pd_ignore_unused regulator_ignore_unused`. Hardware completed every initcall, unpacked initramfs, and reached root mounting. The intentional `rdinit=/nonexistent` then produced the expected VFS panic.
- **T45:** Kept the same `#54` kernel and flags, removed `rdinit=/nonexistent`, and replaced the vendor ramdisk with a custom 1,935-byte gzip initramfs containing our own static program. Hardware entered EL0, emitted the self-test markers, exited, and reset.

> Important limitation: disabling ARM PMU/CPU_IDLE and skipping unused clock, power-domain, and regulator cleanup are **diagnostic and bring-up workarounds**, not root-cause fixes. Occasional black screens or a pale-blue display with dense vertical stripes at boot are also unresolved. Progress claims in this repository rely on pstore/trace evidence, never on the screen.

### Final verifiable evidence (T45 on hardware)

| Artifact | Size | SHA-256 |
|---|---:|---|
| `pmsg-ramoops-0` raw capture | 65,524 B | `637f33143d7221725c2d6658b19c23b42239d9eaf23a284ac7ff0fbaa0c71e4d` |
| `console-ramoops-0` raw capture | 26,360 B | `b941c849265254b2a72efb107006e59672d51f4cd0116d5f3b8c2035c0317083` |
| Static AArch64 self-test ELF | 3,504 B | `fdfa04a6e6be07aa1baaaf36724ee3993bf66fda4caedf64b7e1917a7f0b4836` |
| Custom gzip initramfs | 1,935 B | `980c2499a099c45abae54c8e42c33940a5f6edaf09c3f98d37acbc43af16aee7` |
| T45 test boot image | 11,077,632 B | `ddec82f9f3cd06d4b7c9750cdc24d44854a6a3bdc9dc1c2b8afc2cd52909373d` |

Binaries and full hardware captures live under the maintainer's local `out/` and are intentionally ignored by [`.gitignore`](.gitignore). Exact log excerpts, call trace, decoded statistics, reproduction commands, and full hashes are committed in the bilingual technical report. After evidence collection, `boot` was restored to the original backup `70b75d62…a80721`; `recovery` and `vbmeta` were not modified.

### Read next

- **[Detailed bilingual technical report](docs/17-bringup-report.md)**: mechanism, T32–T45 timeline, evidence tables, reproduction, limitations, roadmap, and file inventory, in Chinese followed by complete English.
- **[Contributor guide](CONTRIBUTING.md)**: branching/PR workflow, evidence standards, hardware safety, bilingual documentation, and style.
- [`docs/16-t32-ladder-fdt-fix.md`](docs/16-t32-ladder-fdt-fix.md): original Chinese laboratory notebook for T31–T45 with the most granular chronological record and hashes.
- [`docs/15-flash-safety.md`](docs/15-flash-safety.md): a real flashing incident, MTK BROM recovery, and mandatory safety rules.
- [`docs/11-current-status.md`](docs/11-current-status.md), [`docs/14-round7-observation-solved.md`](docs/14-round7-observation-solved.md): earlier status notes and later corrections; always honor the freshness banner at the top.
- [`scripts/`](scripts), [`patches/bringup_ladder.c`](patches/bringup_ladder.c), [`kernel/`](kernel): instrumentation, config/build helpers, packaging, decoding, QEMU regression, minimal userspace program, and board patches.

### License

Documentation and scripts are MIT-licensed. Driver code adapted from vendor trees and kernel patches retain their original GPL-2.0 terms (`patches/bringup_ladder.c` carries an SPDX identifier). Third-party reference material is not redistributed here and must be obtained under its own license.
