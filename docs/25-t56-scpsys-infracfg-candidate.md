# T56 离线候选：为 MD1/CONN/MFG 补上 mediatek,infracfg（尚未刷入）

> **后续实测更新：** 用户随后已单独授权测试本候选（#68，候选 SHA-256 `f50d19a0…9c40c61d4`）。真机完成 SCPSYS 全部探测并绑定 SMI/LARB/M4U，见 [T56 真机结果](26-t56-hardware-result.md)。本文以下保留上机前的离线准备与验收记录；“尚未刷入”指当时状态。

## 目标与依据

T55 真机日志表明 SCPSYS 能完成 DPY/DISP/ISP/CAM/VCODEC/IFR/MFG_ASYNC 上电，但在 `mfg` 域释放 INFRA 总线保护时因 `pd->infracfg == NULL` 在 `regmap_write` 触发 NULL 指针 Oops。ACK 6.12 驱动从每个 domain 节点读取 `mediatek,infracfg`；MT6765 dtsi 带 INFRA `bp_cfg` 的 MD1、CONN、MFG 三个域缺该属性。T56 只补这三个引用；T55 的 SCPSYS 探针保留，便于从日志验证修复后是否完成整个 probe。

## 补丁

- `patches/t56-mt6765-scpsys-infracfg.patch`，833 字节，SHA-256 `51e5113d511d68be25932605a2c7504ea66ec5039aa06f496d776ba79c2b39d2`；标准 `git diff` 保留原 DTS 的 CRLF，`git apply --reverse --check` 对当前构建树通过。
- 相对 T55 的 `arch/arm64/boot/dts/mediatek/mt6765.dtsi`（SHA-256 `90200553b11569dedf5d3c4403a2f9d6c31b31feb7df71b6982c9675b4c5a96b`）只新增三行 `mediatek,infracfg = <&infracfg>;`：MD1、CONN、MFG 各一行。T56 dtsi SHA-256 `2b9a205d89a955dca8e5a171eadf2c91f66ae03e515c60e4d8fa32676a1bed2b`。
- 未修改任何 C 控制流或寄存器值；插桩、调度、时钟、SMI、SWIOTLB 参数与 T55/T54 相同。PM_DOMAINS 仍启用，T55 探针补丁仍生效。

## 重要构建链核验

第一次执行 `make Image.gz` 只输出 `CALL scripts/checksyscalls.sh` 并退出 0，实际未重建 DTB/镜像，`Image.gz` 仍是 T55 `#67`。原因是运行时 FDT 来自编译进内核的 `bringup_fdt_blob.h`，而普通增量 `Image.gz` 未自动跟踪被改写的 dtsi/重新生成 header。已纠正，没有把旧镜像误标为 T56：

1. 用构建树内正确目标 `make -C /root/src/ack-6.12-t48 ARCH=arm64 LLVM=1 -j16 mediatek/dandelion.dtb` 重建；DTC 成功，产生新 `dandelion.dtb` **32,157 字节**，SHA-256 `add781e1e5258c0a3b5c122d19d49085dcf908cbcf0a1c6f9dad94aa435540d0`（旧 T55 为 31,905 字节），复制到 `out/dandelion-t56-override.dtb`。
2. `dtc -I dtb -O dts` 反编译确认三个目标节点（MD1、CONN、MFG）各有 `mediatek,infracfg = <0x17>;`，与原 infracfg phandle 一致；其他已有项不变。DTC 对 efuse/cirq/camsv unit-address 的警告是原有布局警告，不是新增失败。
3. 运行仓库 `scripts/install-t47-fdt-override.py` 重新生成 `drivers/misc/bringup_fdt_blob.h`：195,939 字节，SHA-256 `3bc1bdc52bfbbb1c630d174db411e25bd99b8d0336ece367f424195341abc44c`；副本 `out/bringup_fdt_blob-t56.h`。
4. 重新 `make -C /root/src/ack-6.12-t48 ARCH=arm64 LLVM=1 -j16 Image.gz`，日志确认重新编译 `arch/arm64/kernel/setup.o`、`drivers/misc/bringup_fdt_override.o` 并重链 vmlinux/Image；版本 `#68 SMP PREEMPT Sun Dec 20 12:10:21 CST 2026`。

## T56 产物与验收

- `out/Image-t56-scpsys-infracfg.gz`：10,954,039 字节，SHA-256 `dd15a16cb0dd5e7e42879f1abad16779d90b2a764c8491a7afaa1d7d5ab808f9`。
- `out/vmlinux-t56`：317,963,568 字节，SHA-256 `969d29022b597432cff69763c51eb43406a2ae5698fda22659d9ee3a8d521365`；`out/t56-System.map` SHA-256 `3c4b33cb27fd744a952d4e32610166f774b5beb537dcb96570fe6a1d2f1fedba`；`out/t56.config` SHA-256 `ce47ca260f26c2239a59f647e062153a1a463bfc9fca5e2926dfd9f6d36b7c65`（与 T55 相同）。
- `scripts/verify-kernel-image.py --good-dtb out/dandelion-t56-override.dtb --bad-dtb out/dandelion-t47-qemu-probe.dtb --header-bundle out/bringup_fdt_blob-t56.h` 通过：vmlinux 与解压 Image 各恰好一份新的 32,157 字节 DTB、零份旧 QEMU DTB，header bundle 精确等于新 DTB。解压 Image 30,832,648 字节，SHA-256 `b1900c74c5cc83567e5c9c0ec65f0e174e609a32ceee008b938beb7b4dfc1754`。
- Boot 候选 `out/boot-t56-scpsys-infracfg-diag.img`：11,091,968 字节，SHA-256 `f50d19a0b1bfa38d5088ac35b3703b585bad3d16e514f0228ccd7e09c40c61d4`。在 T55 候选模板上仅替换内核；`scripts/verify-boot-image.py` 全 PASS：内核载荷等于 T56 Image.gz，ramdisk 5,260 字节@0x51b00000、命令行头不变、tail135,168 字节 SHA `9539abbf…1d9454bf` 与 T55 模板相同，保留 `swiotlb=force`。载荷偏移仍为 10,956,800。写入块数仍为 5,416。**未刷入，需用户明确授权。**

## 若获 T56 真机授权的观察点

1. 预期不再在 `T55: mfg sram_ready` 后出现 NULL Oops；应看到 `mfg power_on done`、`added mfg`，然后进入嵌套 `mfg_core0` 上电及 `added mfg_core0`，最终 `T55: scpsys provider added`。
2. probe 注册 genpd 后，T54 已绑定的时钟驱动和 SMI common/LARB 应继续匹配；检查 `devices_deferred` 中 `14002000.smi_common` 及四个 LARB 的 `power-controller not ready` 是否消失，M4U `mm dts parse fail` 是否解除或变成新错误；观察 `mt6765-pm-domains` 的运行时回调是否出现新错。
3. 实际电源域上电/关断的长期正确性仍未验证；探针只是诊断，若成功后续需精简为正式日志/补丁并审查运行时 PM。仍可能存在其他错误导致重启，用户需在场。写入前再次备份并核对原厂三分区；若出现循环重启，请用户长按恢复后立即取证还原，不重复盲刷。
