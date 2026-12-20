# 离线推进日志（用户不在真机旁期间）/ Offline progress log

本文件只记录未刷入的离线工作。用户明确表示暂时无法做真机验证后，设备保持已验证的原厂 `boot`，不再刷写、重启或改写任何设备分区。真机结果仍以 [docs/18-runtime-fdt-t47.md](18-runtime-fdt-t47.md) 为准。

Entries here cover offline-only work while the user is away from the device. No commits in this log authorize a hardware write; T52/T53 remain unflashed candidates.

## T52：SWIOTLB-force 启动候选（离线）

- 根因：T51 真机日志显示 `11230000.mmc` 使用 32 位 DMA mask，ext_csd 缓冲在高地址 `0x10125ca00`，而启动参数 `swiotlb=noforce` 禁止 bounce buffer，导致 `-28`。
- 实现：`scripts/patch-t52-swiotlb.py` 只把 boot 内置 FDT 的 `swiotlb=noforce` 原位替换为等长 `swiotlb=force` 加两空格，FDT totalsize 保持 126,985 字节。
- 产物：`out/boot-t52-swiotlb-force-diag.img`，11,079,680 字节，SHA-256 `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f`。相对 T51 仅偏移 10,950,911-10,950,917 的 6 个字节变化；内核和其余数据逐字节不变。
- 状态：**未刷入**，待用户返回并授权。

## T53：MT6765 SMI common/LARB 离线支持

- 真机 T51 的唯一 deferred 项为 `10205000.m4u mtk-iommu: mm dts parse fail`；`14002000.smi_common` 及四个 LARB 设备均 unbound。M4U 的解析路径要求所有 LARB 设备已绑定驱动，因此先补 SMI。
- 参考：工作区参考树 `refs/rabbit-r1/drivers/memory/mtk-smi.c` 已有 MT6765 数据。仅移植本 SoC 必需项，不夹带其他 SoC：common 初始化寄存器宏、初始化表容量 6→12、LARB `cmd_thrt` 字段及写入、MT6765 OStD 限制表、common 仲裁初始化与 `bus_sel`、`mediatek,mt6765-smi-common`/`mediatek,mt6765-smi-larb` 匹配项。
- 数值交叉核对：厂商 4.19 `smi_config_mt6765.h`/`smi_reg.h` 确认 `0x30c30c`、`0x4fd`、`0x1ba5`、`0x1000`、`0x15d3`、`0x370223` 以及各 LARB OStD 值；厂商 `RWULTRA_WRR` 使用 y=0，对应补丁中的 `SMI_RWULTRA_WRR(master, rw)` 公式。
- 补丁：`patches/mtk6765-smi-support.patch`，4641 字节，SHA-256 `d81b4ef681bf4d1e31c99fe356862a2c8a31f4d596d31af883b31e4bcd8600a7`。Git 提交 `e273741db0e0a394436320c93ada1dc2a07c3f0b`，已推送 `origin/main`。
- 编译验证：`drivers/memory/mtk-smi.o` 单独编译 exit 0；对象中包含 `mediatek,mt6765-smi-common`、`mediatek,mt6765-smi-larb` 等符号字符串。完整 `make ARCH=arm64 LLVM=1 -j16 Image.gz` exit 0，版本 `#65 SMP PREEMPT Sun Dec 20 10:51:18 CST 2026`，`.config` 仍为 `c5ed676c9869025dc9bf12f900a63dab2f7b13440420a4e06ebe73af1b10490c`。
- 产物：`out/Image-t53-smi-m4u.gz` 10,940,709 字节，SHA-256 `52256c0593ab2a7dd78f86e9eb0ca75c057742ae6f1bf2e61dac7b9496eb6861`；`out/vmlinux-t53` 317,590,808 字节，SHA-256 `b16a8b5e0957a54b780f0502040bd2f457ba35cc411c939045f0a35990b3aae3`；`out/t53-System.map` SHA-256 `26e05f11de81c306d9c4ab333e93fef8cef7ae9a99cca8163b4daee5cc49c5fe`。
- 内核验收：vmlinux 与解压 Image 各含且仅含一份 31,905 字节正确 DTB、零份 8,448 字节 virt DTB。vmlinux 中存在 `mtk_smi_common_mt6765`（0x18 字节）、`mtk_smi_common_mt6765_init`（0x60）、`mtk_smi_larb_mt6765`（0xa8）、`mtk_smi_larb_mt6765_ostd`（0x80）及扩展后的 `mtk_smi_common_of_ids`/`mtk_smi_larb_of_ids`。
- Boot 候选：在 T52 候选上仅替换 T53 内核得到 `out/boot-t53-smi-m4u-swiotlb-force-diag.img`，11,079,680 字节，SHA-256 `b51c70d087a3ce8cfda331f671af1f3201068b744b0a35f65565ce29c54c9541`。结构验证通过：内核载荷等于 T53 Image.gz，ramdisk 5,260 字节，命令行头不动，tail 与 T52 模板相同（保留 `swiotlb=force`）。**未刷入**。
- 已知离线限制：当前 `.config` 中 `CONFIG_COMMON_CLK_MT6765_MMSYS`、`_IMGSYS`、`_VCODECSYS`、`_CAMSYS` 全部未启用，且 `CONFIG_MTK_SCPSYS_PM_DOMAINS` 关闭。没有这些时钟提供者时，即便匹配表已存在，SMI common/LARB 探测仍会在取时钟阶段延迟。因此 T53 只是 SMI 代码层进展，不代表已在真机验证 M4U；下一离线步骤是启用并构建这些时钟驱动，核对依赖和探测顺序。
