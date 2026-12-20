# T54 真机结果：四个时钟提供者绑定，SMI/LARB 暴露 SCPSYS 电源域依赖（2026-12-20）

## 结论

**T54 真机启动到 EL0 并完成诊断，但未绑定 SMI/LARB/M4U。** 与 T52 对照，本次新增的四个 MT6765 显示子系统时钟驱动全部成功绑定：`clk-mt6765-mm`、`clk-mt6765-img`、`clk-mt6765-vcodec`、`clk-mt6765-cam`。这使平台已绑定设备从 T52 的 18 增至 22，诊断记录从 569 增至 622。

同时，T54 日志首次直接显示 SMI 的真实下一阻塞：`14002000.smi_common` 和四个 LARB 全部因 `supplier 10006000.clock-controller:power-controller not ready` 留在 deferred；`10205000.m4u` 仍因 `mm dts parse fail` 未绑定。该 power-controller 就是 `spm`（SCPSYS genpd），当前 `CONFIG_MTK_SCPSYS_PM_DOMAINS` 仍关闭，且 T47 曾在该驱动初始化处停住。因此下一步不能仅重复时钟或 SMI 补丁，必须离线谨慎处理 SCPSYS genpd；真机测试任何新候选仍需单独授权。

## 授权范围与写机前基线

- 用户在 T52 结果后通过针对性确认单独授权测试 T54；未授权 T53 或任何其他新候选。
- 写入前设备 `EEV845AA9LBQ8X85`，`recovery`，adbd root；分区仍为原厂 `boot` `70b75d62…3bbaa80721`、`recovery` `4d39e59f…bd551`、`vbmeta` `0038b749…a606`。
- 本次重新备份 `/dev/block/by-name/boot` → `out/pre-t54-boot.img`，67,108,864 字节，SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`，与设备基线一致。
- 候选 `out/boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img`：11,081,728 字节，SHA-256 `76a30e6582916ee12878bdcd5513b40693a3fb6c1b31684c5cd3913293f9c310`；设备 `/tmp/t54-boot.img` 哈希一致。
- 写机前再次运行仓库 `scripts/verify-boot-image.py` 与 `scripts/verify-kernel-image.py`：8 项 boot 布局断言全 PASS；vmlinux/解压 Image 各一份 31,905 字节正确 DTB、零份旧 8,448 字节 virt DTB，header bundle 等于正确 DTB；banner `#66`。payload 偏移 10,946,560、ramdisk 5,260 字节@0x51b00000，tail 与 T53 模板一致。

## 写入与启动计时

- 仅写 `boot` 前缀：`dd if=/tmp/t54-boot.img of=/dev/block/by-name/boot bs=2048 count=5411 conv=fsync; sync`，设备 `dd_rc=0`，写入 11,081,728 字节。
- 回读前 5,411 块 SHA-256 `76a30e6582916ee12878bdcd5513b40693a3fb6c1b31684c5cd3913293f9c310`，等于候选；写完后的完整 `boot` 分区 SHA-256 `75dc9ad3d4daf537c2c74570e80fbea4eb7dbfccd8b42e9f57ebeb9057ea39e6`。`recovery` 与 `vbmeta` 保持原厂哈希。
- 2026-12-20 11:54:14（UTC+8）发出 `adb reboot`，11:55:36 轮询看到 recovery 回连，历时 **82.2 秒**。
- 回连后 `ro.bootmode=recovery`、`ro.boot.bootreason=reboot_longkey`，`/sys/fs/pstore` 为空；`boot` 仍为写入后的 `75dc9ad3…7ea39e6`，两个保护分区未变。
- 拉取 `expdb` 到 `out/expdb-after-t54.bin`：20,971,520 字节，SHA-256 `4356d65d55a1a6c2e52c6efa7d12884b18cc1d9547b951dabe79f23b9bfe0e9`。
- 提取 `out/t54-kernel-log.txt`：101,737 字节，922 行；banner `Linux version 6.12.97-gf9211ef4472f-dirty ... #66 SMP PREEMPT Sun Dec 20 10:55:57 CST 2026`。LK expdb 记录 `kernel real kernel_sz=0x00a6fc01`（10,943,489 = T54 Image.gz 大小），另有旧 T52 `0xa6f37c` 和 recovery `0xd4368d` 记录，证明 T54 实际被加载运行。

## T54 真机日志证据

### 成功项：四个显示相关时钟驱动全部绑定

- `14000000.clock-controller -> clk-mt6765-mm`
- `15020000.clock-controller -> clk-mt6765-img`
- `17000000.clock-controller -> clk-mt6765-vcodec`
- `1a000000.clock-controller -> clk-mt6765-cam`

基础 `clk-mt6765`（1000c000、10001000、10000000 等）已在 T51 正常。T54 的平台汇总 `T49DIAG: PLATSUMMARY total=62 bound=22 unbound=40`；相对 T52 `bound=18` 正好增加四个时钟驱动。最终 `T49DIAG: 9999 DONE records=622 storage_mounted=no exiting-pid1`（T52 为 569）；eMMC 仍正常枚举。

### 新暴露的阻塞：SMI 需要 SCPSYS genpd

`/sys/kernel/debug/devices_deferred` 现有 6 行（T52 仅 1 行）：

1. `10205000.m4u mtk-iommu: mm dts parse fail`
2. `14002000.smi_common platform: supplier 10006000.clock-controller:power-controller not ready`
3. `14003000.memory-controller platform: supplier 10006000.clock-controller:power-controller not ready`
4. `15021000.memory-controller platform: supplier 10006000.clock-controller:power-controller not ready`
5. `17010000.memory-controller platform: supplier 10006000.clock-controller:power-controller not ready`
6. `1a002000.memory-controller platform: supplier 10006000.clock-controller:power-controller not ready`

平台设备状态中 `10205000.m4u`、`14002000.smi_common` 与四个 memory-controller 均为 `[unbound]`。这说明 T53 的 `mtk-smi` 匹配已编入 T54，但驱动探测在设备核心解析 `power-domains` 时先被拦住；四个时钟已经可用，仍不足以让 SMI/LARB 绑定。M4U 的 `mm dts parse fail` 是 LARB 尚未绑定的下游结果，不是本次新增的另一条独立报错。

时钟汇总中可见新提供者已注册的时钟（例如 `mm_smi_common` 273 MHz、其他 mm/img/vcodec/cam 门控）；未出现四个时钟驱动 probe error 或新增时钟警告。T54 没有解除 SCPSYS：其配置与 T52/T53 相同。

### 其他错误对照

仍只有此前已有的可选/未配置项：mtk-socinfo 两个 `-ENOENT`、`mt6357-sound` 找不到 of_node、`musb-mtk` 缺 `dr_mode`、`/sys/class/drm` 不存在，以及 panic 时 ramoops pstore 写入 `-28`。这些不属于 T54 新回归；USB、DRM、Android 用户空间仍未启用。

## 还原结果

- 取证后立即推送 `out/pre-t54-boot.img` 到 `/tmp/pre-t54-boot-restore.img`，设备端哈希 `70b75d62…3bbaa80721` 核对通过。
- 完整还原 `dd if=/tmp/pre-t54-boot-restore.img of=/dev/block/by-name/boot bs=4M conv=fsync; sync`，`dd_rc=0`。
- 最终设备 `ro.bootmode=recovery`；`boot` SHA-256 回到 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`；`recovery` 为 `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`；`vbmeta` 为 `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`。

设备保持 recovery、原厂 boot，T53/T54 均未继续刷入，没有触碰 recovery/vbmeta。

## 下一步

下一离线/真机候选需先解决 `spm@10006000` 的 power-controller 提供者。历史事实：T47 打开 `CONFIG_MTK_SCPSYS_PM_DOMAINS` 后停在该驱动初始化，T48 起一直关闭；不能盲目重新启用。需要对照保存的 T47 trace 与当前 `mtk-pm-domains.c`/`mt6765-pm-domains.h` 审查为何 `scpsys_pm_domain_driver_init` 卡住、现在新增的四个时钟是否改变依赖、以及是否应只为 SMI 所需电源域安全注册。任何 T55 候选在真机写入前必须重新取得单独授权并沿用原厂备份/取证/立即还原流程。
