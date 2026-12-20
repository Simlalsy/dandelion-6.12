# 离线推进日志（用户不在真机旁期间）/ Offline progress log

本文件只记录未刷入的离线工作。用户明确表示暂时无法做真机验证后，设备保持已验证的原厂 `boot`，不再刷写、重启或改写任何设备分区。真机结果仍以 [docs/18-runtime-fdt-t47.md](18-runtime-fdt-t47.md) 为准。

**后续状态（2026-12-20 11:48）：** 用户返回后，T52 已获授权完成真机测试并成功识别 eMMC，取证后恢复原厂 boot；实际结果见 [docs/21-t52-hardware-result.md](21-t52-hardware-result.md)。本文件中的 T52/T53/T54 记录保持离线阶段原貌。后续 T54 也已单独授权完成真机启动并恢复原厂 boot：四个时钟驱动绑定，SMI/LARB 因 SCPSYS genpd 未就绪而 deferred，见 [docs/22-t54-hardware-result.md](22-t54-hardware-result.md)；T53 中间候选未刷入。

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

## T54：MT6765 显示相关时钟提供者（离线）

- 针对 T53 记录的时钟缺口，启用现有 ACK 6.12 驱动 `clk-mt6765-mm.c`、`clk-mt6765-img.c`、`clk-mt6765-vcodec.c`、`clk-mt6765-cam.c`。这些驱动使用 `mtk_clk_simple_probe`，分别匹配 DTS 中 `mediatek,mt6765-mmsys`、`-imgsys`、`-vcodecsys`、`-camsys`；源码未显示对 SCPSYS PM domain 的直接探测依赖，但真机绑定与寄存器效果未验证。
- 最小配置片段：`patches/t54-mt6765-display-clock-providers.config`，仅把 `CONFIG_COMMON_CLK_MT6765_CAMSYS/MMSYS/IMGSYS/VCODECSYS` 从 not set 改为 `=y`。Git 提交 `c91dbb50b6c9daa4553a5a46ba5a2c4de3b88acd`，已推送 `origin/main`。T54 `.config` 232,185 字节，SHA-256 `35812e785ca61fb5bec75b7c7de310cba19ee5672b809d2d8d521cc9a0d42ccd`；相对 T53 `.config` 只有这四项变化。
- 编译：四个 `drivers/clk/mediatek/clk-mt6765-{mm,img,vcodec,cam}.o` 单独编译通过；完整 `make ARCH=arm64 LLVM=1 -j16 Image.gz` exit 0，版本 `#66 SMP PREEMPT Sun Dec 20 10:55:57 CST 2026`。
- 产物：`out/Image-t54-clock-providers.gz` 10,943,489 字节，SHA-256 `5f139156b027560a2c59b0b99fc1ff2a443fe2ff05d9aa86382a2409a70b66e1`；`out/vmlinux-t54` 317,801,936 字节，SHA-256 `f4af046f6fde3c6215501d3afcee56814c39a96b20727016847a1beb8660955d`；`out/t54-System.map` SHA-256 `59a2da640e07883d16a6fe6e9a102293ba6944daf77ea1270f80ea304367bac2`。
- 验收：`out/verify_kernel_generic.py` 确认 vmlinux 和解压 Image 各恰好包含一份 31,905 字节正确 DTB、零份 8,448 字节旧 virt DTB；解压 Image 30,832,648 字节，SHA-256 `10a9c983176357f54416330a000604ba189282afbaca666d0fac33ad1bfff513`。T53 的 vmlinux 中不存在 `clk_mt6765_{mm,img,vcodec,cam}_drv` 符号；T54 中四个驱动的 `__initcall__kmod_clk_mt6765_*`、驱动结构和 `of_match_clk_mt6765_*` 均存在，确认并非仅在配置或 DTB 字符串中出现名称。
- Boot 候选：在 T53 候选上替换 T54 内核得到 `out/boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img`，11,081,728 字节，SHA-256 `76a30e6582916ee12878bdcd5513b40693a3fb6c1b31684c5cd3913293f9c310`。`out/verify_boot_generic.py` 通过：内核载荷逐字节等于 T54 Image.gz，地址 0x40080000；诊断 ramdisk 5,260 字节、偏移 0x51b00000；命令行头不变；tail 135,168 字节的 SHA-256 `9539abbfd5f78cfe6137a79463ef08e9a1b62c39ab75d55e2ceb97d01d9454bf` 与 T53 模板相同。由于内核大小跨过页对齐边界，载荷偏移由 10,944,512 变为 10,946,560，镜像比 T53 大 2,048 字节，属预期。
- 状态与限制：**T54 与 T52/T53 均未刷入**。`CONFIG_MTK_SCPSYS_PM_DOMAINS` 仍关闭；T54 只证明四个时钟驱动已内建并链接，不能证明真机上时钟提供者、SMI common/LARB 或 M4U 已成功探测。后续真机验证仍须先获用户授权，只写 `boot`，保留原厂备份并在测试后恢复。
