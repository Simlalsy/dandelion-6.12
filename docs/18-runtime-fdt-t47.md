# T46–T52：从原厂 DTB 引导、在内核中切换 mainline FDT，到 PMIC/regulator 真机打通 / Boot with the vendor DTB, switch to a mainline FDT inside Linux, and bring up PMIC/regulators on hardware

日期：2026-12-20（UTC+8）。状态：T47–T51 已有真机执行证据，其中 T50b 验证 pwrap 时钟 gate 修复，T51 进一步打通 mt6357-regulator 并完成 484 条诊断记录；T52（SWIOTLB-force）仅离线构建，**未刷入**。T50 早期“未加载”的判断已由更正的 expdb 证据取代，详见下文。设备最终已恢复为刷写前校验过的原厂 `boot`，仍在线于 r48 recovery。本文中英文并列，命令、哈希与证据路径保持一致。

## 中文

### 结论摘要

| 实验 | 做法 | 结果 |
|---|---|---|
| T45（已有基线） | T42 `#54` 内核 + 原厂 DTB + 极简 ELF initramfs | 真机到达 EL0，执行 `T45USER` 三条标记后按设计退出；1644 条 trace。是最早的 EL0 验证基线。 |
| T46 | 直接把 boot 镜像的 DTB 换成新编译的 mainline `dandelion.dtb` | **真机失败，重启循环。** 用户按键救回 recovery；pstore 无新 6.12 记录，LK 日志没有 T46 内核加载记录。恢复原 boot。 |
| T47 | boot 镜像保留原厂 DTB；只替换内核，内核在 `setup_arch` 后段把驱动使用的 FDT 切到内嵌 mainline DTB | **真机确认切换成功并启动 8 个 CPU，进入 mainline 驱动探测；随后在 `scpsys_pm_domain_driver_init` 内停住。** 内核看门狗尚未接管，无法自行复位，由用户按键恢复。已恢复原 boot。 |
| T48（未上机） | T47 内核只关闭 `CONFIG_MTK_SCPSYS_PM_DOMAINS` | QEMU 离线构建成功，`#59`。这是待验证的绕过实验，**没有真机结果，也不是根因修复**。 |
| T49 | 诊断 initramfs 与更深的驱动探针 | 串口/时钟/pinctrl/看门狗等到位；pwrap 因第二路时钟取不到而失败，eMMC 延迟于 `ldo-vio18`。 |
| T50（两次真机尝试） | `clk-mt6765.c` 补 `ifr_pmic_ap` gate；增量构建 `#62` | LK 两次都加载了内核，但构建误链入 QEMU 8,448 字节 virt FDT，GIC/定时器缺失、只有 1 CPU，诊断卡在 `0003 SLEPT` 前。不是 pwrap 硬件失败；已恢复原 boot。 |
| T50b | 重建正确的 31,905 字节内嵌 DTB，`#63` | **真机 8 CPU/13 MHz timer，407 条诊断记录；pwrap 时钟与驱动绑定、PMIC regmap 成功。** 新阻塞为 mt6397 IRQ 160 注册 `-EINVAL`，regulator 尚未创建。 |
| T51 | 补入 MT6765 EINT-only 虚拟引脚 GPIO180–190（映射 EINT144 等），`#64` | **真机 484 条诊断记录；IRQ 160 注册成功，`mt6357-regulator` 绑定并出现 33 个 regulator（含 1.8 V `vio18`）。** `11230000.mmc` 已绑定但 32 位 DMA 遇高地址缓冲溢出，卡初始化 `-28`；IOMMU 仍延迟。已恢复原 boot。 |
| T52（仅离线） | 同一 `#64` 内核；boot 内置 FDT 的 cmdline 将 `swiotlb=noforce` 等长改为 `swiotlb=force` | 已生成并静态验收 boot 候选，尚未刷入。预期为 32 位 eMMC DMA 启用 bounce buffer，待用户返回后授权验证。 |

### 为什么改变方案

复核发现 T39–T45 的 boot 镜像一直使用 LK 实际传入的原厂 DTB（126,985 字节，SHA-256 `333cf70c…`），而项目里旧的 `kernel/dandelion.dtb` 从未打进这些镜像。原厂树已经保留 6 GiB 内存、pstore/共享内存等保留区，并带 MTK 私有 pinctrl/pwrap/MMC 节点；仓库的 mainline DTS 描述的是通用 MTK 驱动期望的节点，两者不是同一种机器描述。

T46 尝试直接替换 DTB 并补齐 `/memory`、`/chosen`。新树本身能通过 `dtc` 和 QEMU 的基本检查，但 QEMU 用的是 `virt` DTB，不能验证 LK 对 MTK 板级 DTB 的接受度，也不能验证 MTK 硬件。真机结果证明这条路当前走不通；在缺少 LK 串口日志的情况下，不能断言究竟是 LK 拒绝、内核最早入口、或极早期硬件问题。

### T47 的隔离设计

1. **交给 LK 的 boot 镜像不改 DTB。** 以已验证的 T45 boot 为模板，只替换 gzip 内核；原厂 DTB、主/扩展 cmdline、1,935 字节自检 ramdisk 逐字节保持。已修复 `scripts/pack-boot-v2.py`：替换内核时同步刷新 boot v2 的 `id`（kernel+ramdisk+second+recovery_dtbo 的 SHA-1）。
2. **Linux 早期仍解析原厂 FDT。** `setup_machine_fdt()` 照常扫描原树，得到命令行、6 GiB 内存与全部 memblock 保留区。
3. **在驱动解展平设备树前切换。** `arch/arm64/kernel/setup.c` 在 `unflatten_device_tree()` 前调用 `bringup_override_fdt()`。后者把 `initial_boot_params` / `initial_boot_params_pa` 指向内核镜像内嵌的 dandelion mainline DTB，并更新原始 FDT 导出的 CRC。源码在 `patches/bringup_fdt_override.c`，安装器是 `scripts/install-t47-fdt-override.py`。
4. **内嵌的是无 `reserved-memory` 节点的 mainline DTB 变体。** `out/dandelion-t47-override.dtb` 31,905 字节，由 mainline 构建产物用 `fdtput -r /reserved-memory` 得到。这样 pstore/ramoops 继续走 T45 验证过的模块参数和固定诊断地址；板级源文件里的 ramoops 节点保留给将来正常启动使用。原厂保留区已经由早期 memblock 扫描保留，不依赖切换后的节点。
5. **QEMU 验证的是机制。** 用 QEMU `virt` 自己的 8,448 字节 DTB 作内嵌载荷，构建 `#57` 后测试：串口出现 `T47FDT: ... unflatten embedded 8448-byte mainline FDT`，随后仍有完整 trace 1644 条、`T45USER` 三条 EL0 标记和预期 PID 1 panic，脚本 PASS。它证明切换函数、CRC 更新和后续启动链可用，**不证明任何 MTK 驱动可在真机工作**。

### T47 真机证据

镜像 `out/boot-t47-runtime-fdt.img`：11,083,776 字节，SHA-256 `1440d129dfeda5e65ce9e7f72b0ce244bbfb2da0d24b839a0195242ab6c103f4`。其中内核 gzip 10,950,054 字节，SHA-256 `a896a9d1ab2fa4fe3c7e002cf8eb6ad2beb29f40ee3273ce54dc0ce4b9ac3598`，构建 `#59` 的前一版 `#58`，Ubuntu clang/LLD 18.1.3。最终 `vmlinux` 中可逐字节找到 31,905 字节的内嵌 DTB；带 ramoops 的旧 32,109 字节产物不在其中。

写入过程仅写 `boot` 前缀，读回一致；取证后恢复原厂完整 boot 并核对 `70b75d62…80721`，recovery `4d39e59f…` 与 vbmeta `0038b749…` 未变。

- **console 新记录**：`out/t47-console-ramoops-0.bin`，17,444 字节，SHA-256 `90c68c62a8fe8653d707f22e41301c879f81e8611f3a047803124310f996de69`；可读版 `out/t47-console-txt.txt`，222 行。开头明确是 `#58 SMP PREEMPT Sun Dec 20 00:16:40 CST 2026`。
- **pmsg 新记录**：`out/t47-pmsg-raw.bin`，65,524 字节，SHA-256 `eeea3e2c63be558d730b95fdc60777d88322d9b6f05e53a1e73ed244cfb5e84c`；解码 `out/t47-real-trace-decoded.txt` 使用 `out/t47-System.map`。
- **expdb**：`out/expdb-t47.bin` 中两次出现 `kernel real kernel_sz=0x00a715a6`，即 10,950,054 字节 T47 内核，`lk boot mode = 0`；LK 确实加载并跳转了它。
- **设备复位原因**：T47 在 watchdog 驱动接管前停住，无法自行复位；用户通过按键重启，recovery 报告的 `bootreason=reboot_longkey` 是救援重启原因，不是 T47 自动复位。原 boot 随后由主机恢复。

真机串口的关键顺序：

```text
Linux version 6.12.97-gf9211ef4472f-dirty ... #58 SMP PREEMPT Sun Dec 20 00:16:40 CST 2026
...
T47FDT: keep 284225-byte bootloader FDT at 0x47880000 for early scan and reservations; unflatten embedded 31905-byte mainline FDT at 0x418cc028
...
psci: PSCIv1.0 detected in firmware.
...
smp: Brought up 1 node, 8 CPUs
...
Memory: 5722476K/6291456K available (...)
...
ramoops: using module parameters
...
[    0.232957] /soc/pwrap@1000d000: Failed to get clk index: 1 ret: -2
[    0.233831] mt-pmic-pwrap 1000d000.pwrap: error -ENOENT: failed to get clocks
[    0.234786] mt-pmic-pwrap 1000d000.pwrap: probe with driver mt-pmic-pwrap failed with error -2
...
[    0.240571] mtk-socinfo mtk-socinfo.1.auto: probe with driver mtk-socinfo failed with error -2
```

因此 T47 不是“没换成功”。原厂 FDT 的保留区在早期日志中完整可见，随后 PSCI、GIC、定时器、8 个 CPU 和 6 GiB 内存都正常；新的 mainline 驱动也开始被匹配和探测。

与此同时，日志暴露了新的真实端口问题，尚待修复：

- `of_irq_init` 报 `/soc/interrupt-controller@10204000` 初始化失败、子节点无父节点，以及 GIC 节点自依赖 cycle；当前 GICv3/CPU 仍可用，但中断层次问题不能忽略。
- pwrap 无法取得第二个时钟（`spi`/`wrap` 引用与当前 MT6765 时钟提供者不匹配），所以 MT6357 PMIC/regulator 探测失败；`Trying to register duplicate clock ID: 0` 也再次出现。
- `mtk-socinfo` 探测返回 `-ENOENT`；它是可选的芯片信息驱动，不作为当前主要根因。

### T47 的最后卡点：SCPSYS

`pmsg` 解码得到 **1084 条 trace**，重定位偏移 `0x80000`；setup_arch 八阶段和 early/pure/core/postcore/arch/subsys/fs 各层都到达。device 级运行到索引 1083：

```text
1079 ... imx8m_blk_ctrl_driver_init
1080 ... imx8mp_blk_ctrl_driver_init
1081 ... imx93_power_domain_driver_init
1082 ... imx93_blk_ctrl_driver_init
1083 ... scpsys_pm_domain_driver_init
```

这是“进入后未返回、也没有下一条记录”，不是已证明精确到某条汇编指令。`CONFIG_MTK_SCPSYS_PM_DOMAINS=y` 注册 `mediatek,mt6765-power-controller` 平台驱动；匹配后探测会读取 syscon 状态，并对未标记 default-off 的域执行上电流程（写 SPM 控制寄存器、轮询 ACK、启用子系统时钟/总线保护等）。console 没有出现该驱动任何 `dev_err`/超时消息，也没有用户态输出，说明它在打印错误前就停住；具体是第一次 MMIO、时钟访问、轮询还是更后面的步骤，尚未用更细的打点证实。内嵌树中的 SCPSYS 节点和驱动数据来自构建树中已有的 MT6765 适配，本轮没有修改该驱动。

### T48：仅离线、仅诊断绕过

T48 在 `/root/src/ack-6.12-t48` 构建，相对 T47 的 `.config` **只差一行**：

```diff
-CONFIG_MTK_SCPSYS_PM_DOMAINS=y
+# CONFIG_MTK_SCPSYS_PM_DOMAINS is not set
```

未改源码，未刷机。动机：SCPSYS 主要服务显示、GPU、摄像头、视频、PWM 和 Modem；它不直接管理 eMMC，先关闭可判断“继续推进时下一个暴露的阻塞是什么”。这延续了此前关闭 ARM PMU/CPU_IDLE 的定位方法，仍是临时降级；依赖 `power-domains` 的设备会探测失败或延迟，显示等最终必须回到正确实现。也不能假设 T48 一定能自动复位：若它仍在内核看门狗驱动之前挂住，仍可能需要人工按键。

离线产物：

| 产物 | 大小 | SHA-256 |
|---|---:|---|
| `out/Image-t48-no-scpsys.gz` | 内核 gzip；构建 `#59 SMP PREEMPT Sun Dec 20 00:29:43 CST 2026` | `561ea0af7f51550962ce25456ddf97a14adde0834b7920e456c44b95ac14cf14` |
| `out/boot-t48-no-scpsys.img` | 11,075,584 B；未刷入 | `2014d4c3387e48e2493346bbf5a2406fc2b96ab801bea968be2089a0b4093461` |
| `out/t48.config` | T48 `.config` | `c5ed676c9869025dc9bf12f90a63dab2f7b13440420a4e06ebe73af1b10490c` |

T48 镜像同样只替换 T45 模板的内核，原厂 DTB、cmdline、ramdisk 保留。构建符号确认已无 `scpsys_pm_domain_driver_init`。

### 证据文件与复现入口

- `patches/bringup_fdt_override.c`、`scripts/install-t47-fdt-override.py`：运行时 FDT 覆盖源码和可重复安装器。
- `scripts/pack-boot-v2.py`：替换内核并正确刷新 v2 `id`；`scripts/pack-boot-v2-dtb.py`：只替换 DTB 并验证既有 `id`（T46 负结果保留用途）。
- `out/_prepare-t47-tree.sh`、`out/_build-t47.sh`、`out/_make-t47-qemu-probe.py`、`out/_build-t48.sh`：本轮构建与 QEMU 探针脚本；`out/t47-real-trace-decoded.txt`、`out/t47-console-txt.txt`：可读证据。
- 原始 console/pmsg/expdb 和内核镜像位于忽略提交的 `out/`。任何真机写入仍需逐次明确授权、只写已校验的 boot 前缀、备份并读回。

## English

### Summary

| Experiment | Method | Result |
|---|---|---|
| T45 baseline | T42 `#54` kernel + vendor DTB + tiny ELF initramfs | Reached EL0, printed three `T45USER` markers, exited by design; 1644 trace entries. **It remains the only verified run that reached userspace.** |
| T46 | Put a newly compiled mainline `dandelion.dtb` directly into the boot image | **Failed on hardware with a reboot loop.** The user key-rescued recovery; pstore stayed at T45 and LK logs contained no T46 kernel load. Original boot restored. |
| T47 | Keep the vendor DTB in boot; replace only the kernel and switch its driver-facing FDT to an embedded mainline tree late in `setup_arch` | **Hardware confirmed the switch, brought up all 8 CPUs and entered mainline driver probing, then stopped inside `scpsys_pm_domain_driver_init`.** Linux's watchdog was not active yet, so it could not self-recover; the user key-restarted it. Original boot restored. |
| T48 (never flashed) | T47 with only `CONFIG_MTK_SCPSYS_PM_DOMAINS` disabled | Offline build `#59` succeeded. An unvalidated bypass experiment, not a root-cause fix. |

### Why the strategy changed

T39–T45 had always booted the vendor DTB supplied by LK (126,985 bytes, SHA-256 `333cf70c…`). The old project-built `kernel/dandelion.dtb` was never in those images. The vendor tree supplies the actual 6 GiB memory node, reserved regions and vendor bindings for pinctrl, pwrap and MMC; the mainline DTS describes generic MTK bindings instead.

T46 added `/memory` and `/chosen` to the mainline DTS and replaced only the DTB. Host `dtc` and QEMU could not establish that LK or MT6762G would accept it: the QEMU harness boots its own `virt` tree. The phone proved that direct substitution currently fails. Without an LK console we cannot distinguish rejection by LK from the earliest kernel entry or an early hardware failure.

### T47 isolation design

1. **LK receives the same kind of image as T45.** Only the gzip kernel changes; the vendor DTB, both cmdline fields and 1,935-byte ramdisk remain byte-identical. `scripts/pack-boot-v2.py` now refreshes the boot v2 `id` digest when replacing the kernel.
2. **Early arm64 still parses the incoming vendor FDT.** `setup_machine_fdt()` obtains the command line, memory and every memblock reservation normally.
3. **The override runs immediately before `unflatten_device_tree()`.** `bringup_override_fdt()` points `initial_boot_params` and `initial_boot_params_pa` at the embedded 31,905-byte mainline board tree and updates the cached raw-FDT CRC. See `patches/bringup_fdt_override.c` and `scripts/install-t47-fdt-override.py`.
4. **The embedded diagnostic variant omits `/reserved-memory`.** It is the mainline build with that node removed by `fdtput -r`. Ramoops therefore stays on T45's proven module-parameter path and fixed trace address. The board source keeps its ramoops node for a future normal boot. The vendor reservations are already in memblock from step 2.
5. **QEMU proved only the mechanism.** Build `#57` embedded QEMU's own 8,448-byte `virt` DTB. Serial printed `T47FDT: ... unflatten embedded 8448-byte mainline FDT`, followed by all 1644 trace entries, the three `T45USER` markers and the expected PID 1 panic; the harness printed PASS. This validates the hook and CRC update, not any MTK driver.

### T47 hardware evidence

`out/boot-t47-runtime-fdt.img` is 11,083,776 bytes, SHA-256 `1440d129dfeda5e65ce9e7f72b0ce244bbfb2da0d24b839a0195242ab6c103f4`. Its gzip kernel is 10,950,054 bytes, SHA-256 `a896a9d1ab2fa4fe3c7e002cf8eb6ad2beb29f40ee3273ce54dc0ce4b9ac3598`, build `#58 SMP PREEMPT Sun Dec 20 00:16:40 CST 2026`, Ubuntu clang/LLD 18.1.3. The final `vmlinux` contains the exact embedded blob; the earlier 32,109-byte variant with ramoops is absent.

Only the `boot` prefix was written and read back. After evidence collection the full original boot was restored and verified as `70b75d62…80721`; recovery `4d39e59f…` and vbmeta `0038b749…` stayed unchanged.

- Console: `out/t47-console-ramoops-0.bin`, 17,444 bytes, SHA-256 `90c68c62a8fe8653d707f22e41301c879f81e8611f3a047803124310f996de69`; readable `out/t47-console-txt.txt`, 222 lines.
- pmsg: `out/t47-pmsg-raw.bin`, 65,524 bytes, SHA-256 `eeea3e2c63be558d730b95fdc60777d88322d9b6f05e53a1e73ed244cfb5e84c`; decoded to `out/t47-real-trace-decoded.txt` with `out/t47-System.map`.
- Expdb `out/expdb-t47.bin` records `kernel real kernel_sz=0x00a715a6` twice with `lk boot mode = 0`: LK loaded and jumped to T47.
- T47 stopped before Linux's watchdog driver took control. The user restarted it by keys; recovery's `rebootreason=reboot_longkey` describes that rescue, not an automatic T47 watchdog reset. The host then restored the original boot.

Serial proof starts with `#58`, then `T47FDT: keep 284225-byte bootloader FDT at 0x47880000 ... unflatten embedded 31905-byte mainline FDT at 0x418cc028`, PSCI v1.0, eight CPUs and `Memory: 5722476K/6291456K available`. Later ramoops again reports module parameters, while `mt-pmic-pwrap` fails with `-ENOENT` on its second clock and `mtk-socinfo` fails optional probing. So the mainline description was active, not silently ignored.

New porting defects surfaced by this run include an `of_irq_init` failure for `/soc/interrupt-controller@10204000`, the GIC self-dependency warning, the pwrap clock mismatch that prevents MT6357 regulator probing, and the duplicate clock ID 0 warning. GICv3, timers and CPUs still came up, but these warnings need proper fixes. Optional `mtk-socinfo` errors are not the immediate blocker.

### Exact stopping point: SCPSYS

The decoded pmsg contains **1084 entries** with relocation offset `0x80000`. All setup stages and early/pure/core/postcore/arch/subsys/fs levels completed. The final device-level record is index 1083, `scpsys_pm_domain_driver_init`, runtime `0x8178e250`. Entry was recorded but there is no return and no next entry. This is an initcall-level observation, not an instruction-level trace.

With `CONFIG_MTK_SCPSYS_PM_DOMAINS=y`, registering the `mediatek,mt6765-power-controller` driver binds the existing device and probes MTK SPM power domains through a syscon regmap. The probe reads status and powers on non-default-off domains using SPM control writes, ACK polling, clocks and bus protection. No `dev_err` or timeout message from this driver appears in console. The exact sub-operation (first MMIO access, clock operation, polling or later setup) is not yet proven; finer trace markers would be needed. The MT6765 data already present in the disposable build tree was not changed in this round.

### T48 is offline-only

T48 was built in `/root/src/ack-6.12-t48`. Its `.config` differs from T47 by exactly one setting: `CONFIG_MTK_SCPSYS_PM_DOMAINS` is disabled. No source was changed and **it has not been flashed**. SCPSYS mainly serves display, GPU, camera, video, PWM and modem, not eMMC. Bypassing it is intended to reveal the next blocker, like the earlier optional ARM PMU and CPU_IDLE bypasses. Devices referencing `power-domains` may fail or defer, and display work will eventually require a real SCPSYS fix. T48 also may not self-recover if it stops before Linux's watchdog probe.

Build `#59 SMP PREEMPT Sun Dec 20 00:29:43 CST 2026` produced gzip kernel `out/Image-t48-no-scpsys.gz`, SHA-256 `561ea0af7f51550962ce25456ddf97a14adde0834b7920e456c44b95ac14cf14`. `out/boot-t48-no-scpsys.img` is 11,075,584 bytes, SHA-256 `2014d4c3387e48e2493346bbf5a2406fc2b96ab801bea968be2089a0b4093461`; it is unflashed. `out/t48.config` SHA-256 is `c5ed676c9869025dc9bf12f90a63dab2f7b13440420a4e06ebe73af1b10490c`. `scpsys_pm_domain_driver_init` is absent from `out/t48-System.map`. The template's vendor DTB, cmdline and ramdisk remain intact.

### Reproduction and next steps

The hook lives in `patches/bringup_fdt_override.c` and `scripts/install-t47-fdt-override.py`; packing uses `scripts/pack-boot-v2.py`. `scripts/pack-boot-v2-dtb.py` remains the verified T46 negative-result tool. Scratch build scripts and readable evidence are under ignored `out/` (`_prepare-t47-tree.sh`, `_build-t47.sh`, `_make-t47-qemu-probe.py`, `_build-t48.sh`, `t47-real-trace-decoded.txt`, `t47-console-txt.txt`).

Before another hardware write: (1) if continuing the bypass route, explicitly authorize and test unflashed T48; or instrument SCPSYS substeps to locate the exact operation. (2) The pwrap clock gate repair completed offline in T50 was hardware-verified by T50b; the hardware path now reaches mt6357-regulator and eMMC probe. (3) SCPSYS, ARM PMU and CPU_IDLE bypasses are not finished fixes; storage DMA and display remain separate work. The device is left on the verified original boot, with recovery and vbmeta untouched.

### T50 pwrap clock gate repair: offline preparation and later hardware proof

T49's `-ENOENT` at pwrap clock index 1 has a source-level cause. `include/dt-bindings/clock/mt6765-clk.h` defines `CLK_IFR_PMIC_AP` as ID 0, and the DTS requests `<&infracfg CLK_IFR_PMIC_AP>`, but ACK 6.12's `drivers/clk/mediatek/clk-mt6765.c` omitted that gate from `ifr_clks[]`. The reference MT6765 driver contains the missing entry:

```c
GATE_IFR2(CLK_IFR_PMIC_AP, "ifr_pmic_ap", "axi_ck", 1),
```

The line was added to `/root/src/ack-6.12-t48`, and `drivers/clk/mediatek/clk-mt6765.o` plus the full `Image.gz` build completed successfully. The existing `Trying to register duplicate clock ID: 0` warning was left unchanged because ID 0 is also the fixed `CLK_TOP_CLK26M` used by the pwrap DTS, and changing that binding would be a separate risk.

T50 keeps T48's `CONFIG_MTK_SCPSYS_PM_DOMAINS` disabled and changes no other source. `out/boot-t50-pwrap-clock-diag.img` is 11,075,584 bytes with SHA-256 `6ece88bbdde80845235e964859ee849f48cd30b27bff549ed247378354e5ad31`. Its kernel is `out/Image-t50-pwrap-clock.gz` with SHA-256 `e6c0e2a94cb6f6956ad4f4b3cbfe872ffee7171c3382fae7ec6c0d3177046526`. The verified T49 diagnostic ramdisk, command line, vendor DTB and remaining boot payload are byte-identical. The exact one-line patch is `out/mt6765-pwrap-clock.patch`. T50 was later flashed twice; both boots actually ran it, but the first incremental build carried a stale QEMU FDT as described below.

### T50 修复 pwrap 时钟 gate：离线准备及后续真机验证

T49 的 pwrap 第二路时钟报 `-ENOENT` 已找到源码根因。`include/dt-bindings/clock/mt6765-clk.h` 把 `CLK_IFR_PMIC_AP` 定义为 ID 0，DTS 也请求 `<&infracfg CLK_IFR_PMIC_AP>`，但 ACK 6.12 的 `drivers/clk/mediatek/clk-mt6765.c` 漏掉了 `ifr_clks[]` 中的这个 gate。参考 MT6765 驱动里有这一行：

```c
GATE_IFR2(CLK_IFR_PMIC_AP, "ifr_pmic_ap", "axi_ck", 1),
```

该行已加入 `/root/src/ack-6.12-t48`。`drivers/clk/mediatek/clk-mt6765.o` 和完整 `Image.gz` 都编译通过。已有的 `Trying to register duplicate clock ID: 0` 警告暂未改动，因为 ID 0 同时是 pwrap DTS 使用的固定 `CLK_TOP_CLK26M`，贸然改绑定会引入另一变量。

T50 保持 T48 的 `CONFIG_MTK_SCPSYS_PM_DOMAINS` 关闭，只增加这一处源码修复。`out/boot-t50-pwrap-clock-diag.img` 大小为 11,075,584 字节，SHA-256 是 `6ece88bbdde80845235e964859ee849f48cd30b27bff549ed247378354e5ad31`。内核 `out/Image-t50-pwrap-clock.gz` 的 SHA-256 是 `e6c0e2a94cb6f6956ad4f4b3cbfe872ffee7171c3382fae7ec6c0d3177046526`。T49 已验证的诊断 ramdisk、cmdline、原厂 DTB 和其余 boot 载荷均逐字节不变。精确的一行补丁在 `out/mt6765-pwrap-clock.patch`。T50 后来实际刷入过两次；两次都由 LK 加载执行了，但第一次增量构建误带了过期的 QEMU FDT，详见下文。

### T50 hardware attempts: LK loaded #62, but the stale QEMU FDT stopped early init

Under the user's T50 authorization the candidate was written to the boot prefix and rebooted. The device returned to recovery with `ro.bootmode=recovery`, `ro.boot.bootreason=reboot_longkey`, an empty `/sys/fs/pstore`, and the written T50 boot still in place. The early conclusion that LK had not loaded T50 was wrong: it searched for hex sizes `0x00a6f8fd` and `0x00a715a6`, which were not the sizes LK logs. LK logs the compressed kernel size as a decimal-equivalent hex value. Fresh dumps in `out/expdb-after-t50.bin` (SHA-256 `59c1d0c1d543258d902370415143a7e3e6b720a96a2ba4e27ed5ed3b6b8233a1`) and `out/expdb-after-t50-attempt2.bin` (SHA-256 `95f327a62e65ed118dcd658ad9d7876df4067b7ee253303f63157adfd236bdbe`) both contain `kernel real kernel_sz=0x00a6e562`, equal to T50's 10,937,698-byte gzipped kernel. Both T50 writes therefore reached LK's kernel handoff.

The log at byte offset 592,411 of the second dump identifies `#62 SMP PREEMPT Sun Dec 20 09:44:08 CST 2026`. It also exposes the actual failure: `T47FDT: keep 284225-byte bootloader FDT ... unflatten embedded 8448-byte mainline FDT at 0x4115ba00`, followed by `GICv3: /intc@8000000: no distributor detected, giving up`, `arch_timer: No interrupt available, giving up`, `timer_probe: no matching timers found`, and `SMP: Total of 1 processors activated`, all with timestamps `0.000000`. The T49 diagnostic init from the reused ramdisk printed `0001 ENTER-EL0` and `0002 MOUNTS`, then hung in `nanosleep(2)` because there was no timer and never reached `0003 SLEPT`.

The stale payload came from the earlier QEMU mechanism probe. At 09:24 the T49 build still had the good 31,905-byte MT6762G DTB, then the QEMU probe at 09:25 overwrote `drivers/misc/bringup_fdt_blob.h` with the 8,448-byte `linux,dummy-virt` FDT and rebuilt `arch/arm64/kernel/setup.o` and `drivers/misc/bringup_fdt_override.o`. The incremental T50 build only recompiled `clk-mt6765.o` and linked the stale objects. The T49 marker in the log was only the diagnostic init, not proof that the old kernel was running.

### T50b rebuilds the embedded DTB and proves the pwrap clock-gate fix on hardware

The broken generated header is kept as `out/bringup_fdt_blob-broken-virt-8448.h.bak` (SHA-256 `fdea05f3ff2f5cde1967269962c86f0aa532c5eee5615ef9b70a5a854a658ccd`). Running `scripts/install-t47-fdt-override.py` with `out/dandelion-t47-override.dtb` (31,905 bytes, SHA-256 `7bcf231a0871a68a10e7f25baffabf63368eab86c944f52447cd1f34b4038e13`) regenerated the header, and the full `Image.gz` build rebuilt both affected objects. The resulting `#63 SMP PREEMPT Sun Dec 20 10:06:02 CST 2026` image is `out/Image-t50b-fdtfix-pwrap.gz`, 10,941,341 bytes, SHA-256 `244955159bc191e748b086a36225429422f76e617d165a0305c26d33a3577b32`. `out/vmlinux-t50b` is 317,589,704 bytes, SHA-256 `3fd3cf596fecc7c9435a7cfca3a33d9cdc3e3290ca5e4d24b0bbfb980f55f73b`. Static checks found exactly one 31,905-byte good DTB and zero 8,448-byte virt DTBs in both `vmlinux` and the decompressed Image; the generated `bringup_fdt_blob.h` blob equals the good DTB.

`out/boot-t50b-fdtfix-pwrap-diag.img` is 11,079,680 bytes, SHA-256 `df6d3069bb79e8f7d97447a6a980df792cfba1c5d4080b998d73feb8ed0672b7`. It was written under authorization to the boot prefix; readback and recovery/vbmeta hashes matched. After reboot the device returned to recovery in about 162 seconds. `out/expdb-after-t50b.bin` is 20,971,520 bytes, SHA-256 `b3bb6fdc05acdbc067c5680b94d3bf54f95776387cf67731195462b76e2495fa`. Its log proves `#63` ran with the correct embedded DTB, `arch_timer` at 13 MHz, eight CPUs and all diagnostic records through `T49DIAG: 9999 DONE records=407 ... exiting-pid1`.

T50b hardware-verified the pwrap repair: `1000d000.pwrap` bound to `mt-pmic-pwrap`, its child `1000d000.pwrap:pmic` probed with `mt6397`, the clock summary showed `ifr_pmic_ap` and `clk_26m_ck` enabled by `pwrap@1000d000`, and the pwrap interrupt was live. The next blocker appeared immediately afterwards: the mt6397 MFD read the chip but failed its IRQ registration with `genirq: Failed to request resources for mt6358-irq (irq 160) on irqchip mt-eint`, `mt6397 1000d000.pwrap:pmic: Failed to register IRQ=160, ret=-22`, and `probe with driver mt6397 failed with error -22`. Without PMIC children there were still no regulators, so `11230000.mmc` and the IOMMU remained deferred. The optional `mtk-socinfo` and `musb-mtk` `dr_mode` errors were also present. The original boot was restored completely after collecting the evidence.

### T51 adds the missing MT6765 EINT-only pin descriptors

The PMIC interrupt path failed in `mtk_eint_irq_request_resources()`. mt6397's Linux virq 160 maps to mt-eint hwirq 144; `mtk_xt_get_gpio_n()` and `mtk_xt_find_eint_num()` could not find any pin descriptor whose `.eint.eint_n` was 144. ACK 6.12's `drivers/pinctrl/mediatek/pinctrl-mtk-mt6765.h` (original SHA-256 `c5ef32a13b79c550dd73230cff70892891dc8c163ff978106bb53b1441a61cf2`, 1,754 lines) listed only pins 0-179. Pins 0-112 mapped to EINT 0-112 and pin 179 to EINT 151, while pins 113-178 were marked `NO_EINT_SUPPORT`.

The corrected table in `/root/src/subset` adds 11 EINT-only pins, GPIO180-GPIO190. All have `MTK_EINT_FUNCTION(0, <eint>)` and `MTK_FUNCTION(0, NULL)`, so the mainline driver's virtual-pin check sees a null function name and does not try to mux a physical pad. The additions are 180 to EINT 144, 181 to 145, 182 to 152, 183 to 153, 184 to 154, 185 to 155, 186 to 156, 187 to 157, 188 to 158, 189 to 159, and 190 to 147. This matches the 66-line upstream proposal `[PATCH 3/5] pinctrl: mediatek: mt6765: Add virtual GPIOs` (Arseniy Velikanov, 2024-07-29, <https://lists.openwall.net/linux-kernel/2024/07/29/336>). It is deliberately preferred over editing GPIO144 itself: GPIO144's real pin functions are GPIO144 and PWRAP SPI; EINT144 is represented by the virtual GPIO180 descriptor.

The final normalized source header is SHA-256 `a24fc3c1843421c9869e78f4f224011ae8a833652bd7b42008fe11192b012902`. `patches/mtk6765-pinctrl-eint-only.patch` (1,549 bytes, SHA-256 `ddf7e21a0fa4d001cb351f8c3e29bbdd972c201e60e237f573a052c47d1cd9cf`) contains exactly 66 insertions and no deletions. The full build produced `#64 SMP PREEMPT Sun Dec 20 10:22:00 CST 2026`. `out/Image-t51-eint-gpios.gz` is 10,941,308 bytes, SHA-256 `b1168b6bf70cfb80021317eeb8ca7fd66ae128c45e4b3de5d8214c35ac8f2923`; `out/vmlinux-t51` is 317,590,448 bytes, SHA-256 `6388d21924ca9ff915cb08ef7cbe2c5ea8a9494356177e29bd1e9f8d4c1d3e11`. The linked `mtk_pins_mt6765` symbol grew from `0x1680` (5,760) to `0x17e0` (6,112) bytes, a delta of 352 bytes = 11 entries x 32 bytes. `out/boot-t51-eint-gpios-diag.img` is 11,079,680 bytes, SHA-256 `306bbc95d82553dac0b5935be2a75a55b65b0563866f3458336af1c7e68fd343`.

After explicit T51 authorization the boot prefix was written and read back; the full boot hash became `3324c898a217a8d66d90de07912408f636e353de788fdd928b8293aa27ff4a92`, while recovery and vbmeta stayed unchanged. After reboot `out/expdb-after-t51.bin` (20,971,520 bytes, SHA-256 `9743623137efeeecd6f785ea5852545173a41b1cadf9c2d5061d40af3e1032e0`) showed the `#64` banner and `T47FDT: ... unflatten embedded 31905-byte mainline FDT ...`. The extracted text log is `out/t51-kernel-log.txt`.

T51 hardware results:

- The previous IRQ 160 failure disappeared. `/proc/interrupts` contains `160: ... mt-eint 144 Level mt6358-irq`, and `1000d000.pwrap:pmic -> mt6397` is bound.
- `mt6357-regulator` bound and `/sys/class/regulator` grew from one dummy entry to 33 entries. The regulator summary includes `vemc` at 3300 mV and `vio18` at 1800 mV, both used by `11230000.mmc`.
- `11230000.mmc` bound to `mtk-msdc`, its interrupt 79 is registered, and `/sys/class/mmc_host` now contains `mmc0`. `/sys/kernel/debug/devices_deferred` has only one entry left: `10205000.m4u mtk-iommu: mm dts parse fail`.
- The diagnostic completed 484 records instead of 407, including `0003 SLEPT 2s ret=0`.

The eMMC card still did not initialize. The stack is `mmc_rescan -> mmc_attach_mmc -> mmc_init_card -> mmc_read_ext_csd -> msdc_prepare_data -> dma_map_sg_attrs -> dma_direct_map_sg`. The driver set a 32-bit DMA mask, while the mmc core's ext_csd buffer had physical address `0x10125ca00`, above the 4 GiB boundary. With `swiotlb=noforce` in the boot command line, no bounce buffer was available, producing `mtk-msdc 11230000.mmc: DMA addr 0x000000010125ca00+512 overflow (mask ffffffff, bus limit 0)` and four retries of `mmc0: error -28 whilst initialising MMC card`, then `mmc0: Failed to initialize a non-removable card`. This is a DMA addressing failure, not a regulator or card-detect failure.

The original boot was restored immediately after pulling expdb. Final on-device hashes were boot `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`, recovery `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`, and vbmeta `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`.

### T52 offline candidate: enable SWIOTLB bounce for the 32-bit MSDC DMA mask

T52 has not been flashed. Both the current ACK driver's local `mt6765_compat` addition and the newer reference `mtk-sd.c` declare `.support_64g = false` for MT6765, so setting `.support_64g = true` merely to obtain a 36-bit mask would be an unsupported guess. The kernel already has `CONFIG_SWIOTLB=y`; arm64 calls `swiotlb_init()`, but the vendor boot command line contains `swiotlb=noforce`, which sets `swiotlb_force_disable` and makes `swiotlb_init_remap()` return without allocating a pool. `swiotlb=force` instead sets `swiotlb_force_bounce`, allocates the default bounce pool below the addressing limit, and causes dma-direct to bounce mappings for the 32-bit device.

`scripts/patch-t52-swiotlb.py` changes only the single token in the boot image's appended FDT from `swiotlb=noforce` to `swiotlb=force` plus two trailing spaces, preserving the 15-byte token and whole-FDT length. `out/boot-t52-swiotlb-force-diag.img` is 11,079,680 bytes, SHA-256 `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f`. `out/verify_t52_boot.py` proved that relative to T51 only six bytes inside offsets 10,950,911-10,950,917 changed; the 2,048-byte boot header, the exact `#64` gzip kernel, the diagnostic ramdisk and every other byte are unchanged. On a future authorized boot the expected signs are `Software IO TLB` initialization, successful `mmc0` ext_csd reads, and a new card/block device rather than the DMA overflow. The possible performance cost of bounce buffers and the separate M4U/SMI work remain open.

### T50 真机尝试：LK 确实加载了 #62，但过期的 QEMU FDT 让早期初始化停住

在用户授权下，T50 候选被写入 boot 前缀并重启。设备随后回到 recovery，`ro.bootmode=recovery`、`ro.boot.bootreason=reboot_longkey`，`/sys/fs/pstore` 为空，写入的 T50 boot 仍在。早先“LK 没有加载 T50”的结论是错误的：当时查找的是错误的十六进制大小 `0x00a6f8fd`、`0x00a715a6`；LK 实际以 `kernel real kernel_sz=0x...` 记录压缩内核大小。重新采集的 `out/expdb-after-t50.bin`（SHA-256 `59c1d0c1d543258d902370415143a7e3e6b720a96a2ba4e27ed5ed3b6b8233a1`）与 `out/expdb-after-t50-attempt2.bin`（SHA-256 `95f327a62e65ed118dcd658ad9d7876df4067b7ee253303f63157adfd236bdbe`）都记录了 `kernel real kernel_sz=0x00a6e562`，正好等于 T50 的 10,937,698 字节 gzip 内核。

第二次 expdb 偏移 592,411 处的内核日志显示版本为 `#62 SMP PREEMPT Sun Dec 20 09:44:08 CST 2026`，并直接暴露根因：`T47FDT: keep 284225-byte bootloader FDT ... unflatten embedded 8448-byte mainline FDT at 0x4115ba00`，之后是 `GICv3: /intc@8000000: no distributor detected, giving up`、`arch_timer: No interrupt available, giving up`、`timer_probe: no matching timers found`、`SMP: Total of 1 processors activated`，时间戳全部停在 0。复用的 T49 诊断 init 只打印了 `0001 ENTER-EL0`、`0002 MOUNTS`，随后卡在 `nanosleep(2)`，没有到达 `0003 SLEPT`。

过期载荷来自更早的 QEMU 机制验证：09:24 的 T49 构建仍含正确的 31,905 字节 MT6762G DTB；09:25 的 QEMU 探针用 8,448 字节 `linux,dummy-virt` FDT 覆盖了 `drivers/misc/bringup_fdt_blob.h` 并重建了 `arch/arm64/kernel/setup.o` 与 `drivers/misc/bringup_fdt_override.o`。T50 增量构建只重编 `clk-mt6765.o`，链接时带上了过期对象。日志里的 T49 标记只来自诊断 init，并不能证明旧内核在运行。

### T50b 重新生成内嵌 DTB，并在真机上证明 pwrap 时钟 gate 修复

损坏的生成头保存为 `out/bringup_fdt_blob-broken-virt-8448.h.bak`（SHA-256 `fdea05f3ff2f5cde1967269962c86f0aa532c5eee5615ef9b70a5a854a658ccd`）。使用正确的 `out/dandelion-t47-override.dtb`（31,905 字节，SHA-256 `7bcf231a0871a68a10e7f25baffabf63368eab86c944f52447cd1f34b4038e13`）重新运行 `scripts/install-t47-fdt-override.py` 并完整重编后得到 `#63 SMP PREEMPT Sun Dec 20 10:06:02 CST 2026`。`out/Image-t50b-fdtfix-pwrap.gz` 为 10,941,341 字节，SHA-256 `244955159bc191e748b086a36225429422f76e617d165a0305c26d33a3577b32`；`out/vmlinux-t50b` 为 317,589,704 字节，SHA-256 `3fd3cf596fecc7c9435a7cfca3a33d9cdc3e3290ca5e4d24b0bbfb980f55f73b`。静态检查确认 vmlinux 与解压 Image 中各有且仅有一份 31,905 字节正确 DTB，没有 8,448 字节 virt DTB，生成头也与正确 DTB 完全一致。

`out/boot-t50b-fdtfix-pwrap-diag.img` 为 11,079,680 字节，SHA-256 `df6d3069bb79e8f7d97447a6a980df792cfba1c5d4080b998d73feb8ed0672b7`。授权写入并回读一致后重启，设备约 162 秒后回到 recovery。`out/expdb-after-t50b.bin` 为 20,971,520 字节，SHA-256 `b3bb6fdc05acdbc067c5680b94d3bf54f95776387cf67731195462b76e2495fa`。日志证明 `#63` 使用了正确 DTB，13 MHz `arch_timer`、8 个 CPU 全部启动，诊断记录跑到 `T49DIAG: 9999 DONE records=407 ... exiting-pid1`。

T50b 在真机上验证了 pwrap 修复：`1000d000.pwrap` 绑定到 `mt-pmic-pwrap`，子设备 `pwrap:pmic` 由 `mt6397` 探测，时钟摘要里 `pwrap@1000d000` 已启用 `ifr_pmic_ap` 与 `clk_26m_ck`，pwrap 中断也已生效。紧接着的阻塞点是 mt6397 MFD 已能读到芯片但 IRQ 注册失败：`genirq: Failed to request resources for mt6358-irq (irq 160) on irqchip mt-eint`、`mt6397 1000d000.pwrap:pmic: Failed to register IRQ=160, ret=-22`、`probe with driver mt6397 failed with error -22`。PMIC 子设备没有创建，仍然没有 regulator，因此 `11230000.mmc` 和 IOMMU 依旧延迟。日志还保留可选的 `mtk-socinfo` 错误和 `musb-mtk` 缺 `dr_mode` 错误。采集完证据后已完整恢复原厂 boot。

### T51 补入 MT6765 缺失的 EINT-only 引脚描述

PMIC 中断在 `mtk_eint_irq_request_resources()` 中失败。mt6397 的 Linux virq 160 对应 mt-eint 硬件号 144，而 `mtk_xt_get_gpio_n()` / `mtk_xt_find_eint_num()` 找不到 `.eint.eint_n == 144` 的引脚描述。ACK 6.12 的 `drivers/pinctrl/mediatek/pinctrl-mtk-mt6765.h`（原始 SHA-256 `c5ef32a13b79c550dd73230cff70892891dc8c163ff978106bb53b1441a61cf2`，1,754 行）只有 0-179 号引脚；0-112 映射 EINT 0-112，179 映射 EINT 151，113-178 全部标为 `NO_EINT_SUPPORT`，其中也包括 144。

`/root/src/subset` 中较新的表新增 11 个 EINT-only 引脚 GPIO180-GPIO190，均使用 `MTK_EINT_FUNCTION(0, <eint>)` 与 `MTK_FUNCTION(0, NULL)`。后者使主线驱动的虚拟引脚判断看到空功能名，不去复用某个真实焊盘。映射为：180→144、181→145、182→152、183→153、184→154、185→155、186→156、187→157、188→158、189→159、190→147。这与上游邮件列表提案 `[PATCH 3/5] pinctrl: mediatek: mt6765: Add virtual GPIOs`（Arseniy Velikanov，2024-07-29，<https://lists.openwall.net/linux-kernel/2024/07/29/336>）的 66 行新增完全一致。没有直接把 GPIO144 标成 EINT144：GPIO144 真实功能是 GPIO 与 PWRAP SPI，而 EINT144 由虚拟 GPIO180 描述。

最终规范化源码头 SHA-256 为 `a24fc3c1843421c9869e78f4f224011ae8a833652bd7b42008fe11192b012902`。`patches/mtk6765-pinctrl-eint-only.patch` 为 1,549 字节，SHA-256 `ddf7e21a0fa4d001cb351f8c3e29bbdd972c201e60e237f573a052c47d1cd9cf`，恰好 66 行新增、0 删除。完整编译产物为 `#64 SMP PREEMPT Sun Dec 20 10:22:00 CST 2026`。`out/Image-t51-eint-gpios.gz` 为 10,941,308 字节，SHA-256 `b1168b6bf70cfb80021317eeb8ca7fd66ae128c45e4b3de5d8214c35ac8f2923`；`out/vmlinux-t51` 为 317,590,448 字节，SHA-256 `6388d21924ca9ff915cb08ef7cbe2c5ea8a9494356177e29bd1e9f8d4c1d3e11`。链接后的 `mtk_pins_mt6765` 从 `0x1680`（5,760）增至 `0x17e0`（6,112）字节，差值 352 字节正好等于 11 项 x 32 字节。`out/boot-t51-eint-gpios-diag.img` 为 11,079,680 字节，SHA-256 `306bbc95d82553dac0b5935be2a75a55b65b0563866f3458336af1c7e68fd343`。

获得 T51 明确授权后写入并回读 boot 前缀，写入后的 boot 全哈希为 `3324c898a217a8d66d90de07912408f636e353de788fdd928b8293aa27ff4a92`，recovery 与 vbmeta 未变。重启后采集的 `out/expdb-after-t51.bin`（20,971,520 字节，SHA-256 `9743623137efeeecd6f785ea5852545173a41b1cadf9c2d5061d40af3e1032e0`）显示 `#64` banner 以及 `T47FDT: ... unflatten embedded 31905-byte mainline FDT ...`。提取的文本日志为 `out/t51-kernel-log.txt`。

T51 真机结果：

- 原来的 IRQ 160 注册失败消失；`/proc/interrupts` 出现 `160: ... mt-eint 144 Level mt6358-irq`，`1000d000.pwrap:pmic -> mt6397` 已绑定。
- `mt6357-regulator` 绑定，`/sys/class/regulator` 从一个 dummy 增加到 33 个。regulator summary 中有 3300 mV 的 `vemc` 和 1800 mV 的 `vio18`，并已由 `11230000.mmc` 使用。
- `11230000.mmc` 绑定到 `mtk-msdc`，中断 79 已注册，`/sys/class/mmc_host` 出现 `mmc0`。`/sys/kernel/debug/devices_deferred` 只剩一条 `10205000.m4u mtk-iommu: mm dts parse fail`。
- 诊断记录从 407 增至 484，包括 `0003 SLEPT 2s ret=0`。

eMMC 卡仍未初始化成功。调用栈是 `mmc_rescan -> mmc_attach_mmc -> mmc_init_card -> mmc_read_ext_csd -> msdc_prepare_data -> dma_map_sg_attrs -> dma_direct_map_sg`。驱动给设备设置的是 32 位 DMA mask，而 mmc core 的 ext_csd 缓冲物理地址为 `0x10125ca00`，高于 4 GiB；启动参数 `swiotlb=noforce` 又禁止 bounce buffer，于是报 `mtk-msdc 11230000.mmc: DMA addr 0x000000010125ca00+512 overflow (mask ffffffff, bus limit 0)`，随后四次 `mmc0: error -28 whilst initialising MMC card`，最后 `mmc0: Failed to initialize a non-removable card`。这是 DMA 寻址失败，不是 regulator 或卡检测失败。

取证后已立即恢复原厂 boot。最终设备哈希：boot `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`，recovery `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`，vbmeta `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`。

### T52 离线候选：为 32 位 MSDC DMA mask 启用 SWIOTLB bounce

T52 尚未刷入。当前 ACK 驱动中本地新增的 `mt6765_compat` 和较新参考 `mtk-sd.c` 都为 MT6765 写着 `.support_64g = false`，所以为了得到 36 位 mask 而把它改为 true 只是无依据的猜测。内核已有 `CONFIG_SWIOTLB=y`，arm64 也会调用 `swiotlb_init()`，但厂商启动命令行带 `swiotlb=noforce`，会置位 `swiotlb_force_disable`，使 `swiotlb_init_remap()` 直接返回而不分配池。改成 `swiotlb=force` 会置位 `swiotlb_force_bounce`，在寻址限制以下分配默认 bounce 池，并让 dma-direct 对 32 位设备的映射走 bounce。

`scripts/patch-t52-swiotlb.py` 只把 boot 镜像附加 FDT 中的唯一 `swiotlb=noforce` 令牌改成 `swiotlb=force` 加两个尾随空格，保持 15 字节令牌长度和整个 FDT 长度不变。`out/boot-t52-swiotlb-force-diag.img` 为 11,079,680 字节，SHA-256 `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f`。`out/verify_t52_boot.py` 已证明：相对 T51 只有偏移 10,950,911-10,950,917 内的 6 个字节变化；2,048 字节 boot 头、完全相同的 `#64` gzip 内核、诊断 ramdisk 及其他全部字节均未改变。将来获授权启动时，预期应出现 `Software IO TLB` 初始化、`mmc0` 成功读取 ext_csd，并出现新的卡设备/块设备，而不是 DMA overflow。bounce buffer 的性能开销以及独立的 M4U/SMI 工作仍待处理。

### Git 发布记录 / Git publication record

2026-12-20 的已推送提交（`origin/main`）：

| 提交 | 已记录步骤 |
|---|---|
| `658334a58436a6d891aeb8adf67976a2c6eb90dc` | T47–T49 运行时 FDT 覆盖、诊断 ramdisk 与打包/QEMU 工具 |
| `3c06bfe9ff606f3b5a4a32562cd919f8b1810198` | T50 `ifr_pmic_ap` pwrap 时钟 gate 补丁 |
| `91eef012302cd9f9abee1de2ab0eaaaada01fde9` | T51 MT6765 EINT-only GPIO180–190 补丁 |
| `87ed4709e9fe5d7a23be608d24f9dca31539ae35` | T52 离线 SWIOTLB-force boot 候选脚本 |

二进制产物与原始 expdb 不进入 Git（`out/` 被忽略）；它们保留在工作机并用上表及正文中的大小、SHA-256 定位。

