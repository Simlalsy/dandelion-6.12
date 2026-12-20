# T52 真机结果：SWIOTLB-force 解除 eMMC DMA 溢出（2026-12-20）

## 结论

**T52 真机验证成功。** 启动参数 `swiotlb=noforce` → `swiotlb=force` 后，T51 的 `DMA addr ... overflow (mask ffffffff)` / `mmc0: error -28 whilst initialising MMC card` 不再出现；Linux 识别 eMMC 为 HS200、型号 `S0J39D`、容量 116 GiB，并注册 `mmcblk0`（43 个分区）、两个 boot 分区和 RPMB。诊断 init 完成 569 条记录，驱动探测汇总 62 个平台设备、18 个已绑定、44 个未绑定，唯一 deferred 项仍是尚未补 SMI 时钟链的 M4U。

本次只启动 T52；T53、T54 仍未刷入。取证后已立即恢复原厂 boot 并核验。

## 安全基线与候选核对（写入前）

- 设备 `EEV845AA9LBQ8X85`，`recovery`，`ro.bootmode=recovery`，`ro.boot.bootreason=reboot_longkey`，adbd root；`/sys/fs/pstore` 为空。
- 写入前分区 SHA-256：`boot` `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bba80721`；`recovery` `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`；`vbmeta` `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`。
- 本次重新备份：设备 `/tmp/pre-t52-boot.img` → PC `out/pre-t52-boot.img`，67,108,864 字节，SHA-256 `70b75d62…3bbaa80721`，与写入前设备原厂 boot 一致。
- T52 候选 `out/boot-t52-swiotlb-force-diag.img`，11,079,680 字节，SHA-256 `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f`；设备 `/tmp/t52-boot.img` 哈希相同。
- `out/verify_t52_boot.py` 对照真机已运行 T51 候选：仅偏移 `10,950,911..10,950,917` 的 6 字节变化，FDT 偏移 10,950,656、totalsize 126,985；2,048 字节头保持不变，内核载荷逐字节等于 T51 Image.gz，ramdisk 与其余全部字节不变；唯一令牌从 `swiotlb=noforce` 替换为 `swiotlb=force` 加两空格。

## 写入、启动与取证

- 仅执行 `dd if=/tmp/t52-boot.img of=/dev/block/by-name/boot bs=2048 count=5410 conv=fsync; sync`，设备返回 `dd_rc=0`。
- 回读 boot 前 5,410 块的 SHA-256 为 `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f`，等于候选；写完后的完整 boot 分区哈希（含后续原有尾部）为 `c41b4a2ab66becbc3bd633915b99028ec562dfdb4aa6d1797ccbd7fe623ee7ce`。`recovery` 与 `vbmeta` 哈希保持原厂不变。
- `adb reboot` 在 2026-12-20 11:47:32（UTC+8）发出，轮询 `adb devices` 在 11:48:49 看到 recovery 回连，历时 76.4 秒；期间未继续写机。
- 回连后：`ro.bootmode=recovery`、`ro.boot.bootreason=reboot_longkey`，`/sys/fs/pstore` 为空；`boot` 仍为写入后的 `c41b4a2a…623ee7ce`，`recovery`/`vbmeta` 未变。
- 从 `/dev/block/by-name/expdb` 读取并拉回 `out/expdb-after-t52.bin`，20,971,520 字节，SHA-256 `d4360c7d87edf6f16cb03f804f0a6c0a0c659f8acf3851b46c5a788f822cf652`。
- 提取完整日志 `out/t52-kernel-log.txt`（91,021 字节，869 行）。首行 `Linux version 6.12.97-gf9211ef4472f-dirty ... #64 SMP PREEMPT Sun Dec 20 10:22:00 CST 2026`，确认为实际启动的 T51/T52 内核镜像；expdb 的 LK 记录中 `kernel real kernel_sz=0x00a6f37c`（10,941,308 = T51/T52 gzip 大小）与 `0x00d4368d` recovery 记录出现，进一步证明 T52 被加载运行。

## 真机启动证据

- 内核命令行实际包含 `swiotlb=force   `，已无 `swiotlb=noforce`。
- `[0.000000] software IO TLB: area num 8.`；`software IO TLB: mapped [mem 0x00000000f9e00000-0x00000000fde00000] (64MB)`。
- `[0.404932] mmc0: new HS200 MMC card at address 0001`
- `[0.406527] mmcblk0: mmc0:0001 S0J39D 116 GiB`
- `[0.411046] mmcblk0: p1 … p43`；`[0.418285] mmcblk0boot0 ... 4.00 MiB`，`mmcblk0boot1 ... 4.00 MiB`，`[0.423109] mmcblk0rpmb ... 16.0 MiB`。
- 全文无 T51 的 `DMA addr ... overflow`、`error -28 whilst initialising MMC card` 或 `Failed to initialize a non-removable card`。
- `T49DIAG: 0001 ENTER-EL0 pid=1 uid=0`，随后正常打印 `0003 SLEPT 2s ret=0`；平台汇总 `total=62 bound=18 unbound=44`；`/sys/bus/mmc/devices/mmc0:0001`、`/sys/class/mmc_host/mmc0`、`mmcblk0`、43 个分区块设备均被诊断列出；`11230000.mmc -> mtk-msdc`，IRQ 79 注册。最终 `T49DIAG: 9999 DONE records=569 storage_mounted=no exiting-pid1`（T51 为 484 条）。
- `/sys/kernel/debug/devices_deferred` 只有 `10205000.m4u mtk-iommu: mm dts parse fail`。这是 T53/T54 离线补丁要处理的下一阶段项，T52 未包含它们。
- 其他可见但非本次回归的项：mtk-socinfo 两个可选探测 `-ENOENT`；`mt6357-sound: Failed to locate of_node`；`musb-mtk ... Error 'dr_mode' property` 仍未配置 USB；`T49DIAG: OPENFAIL /sys/class/drm ret=-2` 表明 DRM 不存在；pstore 在 panic 时仍记录 ramoops 写入错误 `-28`，日志靠 expdb 取得。`storage_mounted=no` 是诊断 init 的设计结果，本次尚未挂载根文件系统或进入 Android 用户空间。

## 恢复结果

- 将本次备份 push 到设备 `/tmp/pre-t52-boot-restore.img`，设备端 SHA-256 `70b75d62…3bbaa80721` 核对通过。
- 完整执行 `dd if=/tmp/pre-t52-boot-restore.img of=/dev/block/by-name/boot bs=4M conv=fsync; sync`，返回 `dd_rc=0`。
- 最终设备 SHA-256：`boot` `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`（原厂）；`recovery` `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`（始终未变）；`vbmeta` `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`（始终未变）。设备处于 recovery，原厂 boot 已恢复。

## 下一步

T52 已从真机验证清单完成。下一候选为 T54（#66）：在已验证的 T52 基础上新增 MT6765 SMI common/LARB 与四个显示时钟提供者，目标观察四个时钟控制器、五个 memory-controller 是否能绑定，以及 M4U deferred 是否消失。T54 未获本次单独刷写确认，须先征得用户明确授权，再按 [docs/20-offline-handoff.md](20-offline-handoff.md) 的独立备份/写入/取证/还原顺序执行。真机和 USB 常量等限制仍在，不应把 eMMC 枚举成功等同于已能启动 Android。
