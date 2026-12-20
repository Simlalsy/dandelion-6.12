# 离线进度交接与真机测试顺序（T52–T54）/ Offline handoff and hardware test order

> **状态 / Status：** 用户离开期间没有刷写、重启或改写设备分区。最后一次真机操作是 T51 取证后的还原：设备回到 r48 recovery，分区恢复为原厂 `boot`。本文记录的是当时写成的离线候选与测试顺序。**后续更新：** 用户返回并授权后，T52 已于 2026-12-20 11:48 真机验证成功，eMMC 区块设备枚举、取证及原厂 boot 还原均已完成，见 [T52 真机结果](21-t52-hardware-result.md)。T53/T54 当时未刷入。**后续再次更新：** 用户随后另行授权测试 T54；T54 已加载运行至诊断完成并还原原厂 boot，四个时钟驱动绑定，但 SMI/LARB 因 `10006000.clock-controller:power-controller not ready`（SCPSYS genpd）deferred，M4U 仍未绑定。详见 [T54 真机结果](22-t54-hardware-result.md)。T53 从未单独刷入，目前没有待执行的新候选；任何后续候选仍需单独授权、备份、取证并立即还原。

## 1. 最后已知的设备安全基线

| 分区 | SHA-256 |
|---|---|
| `boot`（T51 后已还原的原厂内容） | `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` |
| `recovery`（r48，保持原样） | `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551` |
| `vbmeta` | `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` |

完整原厂 `boot` 备份：`out/pre-t50-boot.img`（67,108,864 字节，SHA-256 同上）。只允许实验性写入 `boot`，绝不写 `recovery`/`vbmeta`；详细安全流程见 [docs/15-flash-safety.md](15-flash-safety.md)。真机日志证据与 T50/T50b/T51 的还原记录见 [docs/18-runtime-fdt-t47.md](18-runtime-fdt-t47.md)。

## 2. 候选清单（全部未刷入）

| 候选 | 大小（字节） | SHA-256 | 基线/内容 | 设计目的与限制 |
|---|---:|---|---|---|
| T52 `out/boot-t52-swiotlb-force-diag.img` | 11,079,680 | `76640c87435fb6a9df81df7ba8bc0b8cde7ae97f5a13899a26f7f5506634856f` | 与真机已运行 T51（#64）仅相差 FDT 内 6 字节：`swiotlb=noforce` → `swiotlb=force` | **已另行授权并在真机验证成功**：64 MiB SWIOTLB 生效，eMMC HS200 `S0J39D 116 GiB`、`mmcblk0`+43 分区出现；已恢复原厂 boot。详见 docs/21。 |
| T53 `out/boot-t53-smi-m4u-swiotlb-force-diag.img` | 11,079,680 | `b51c70d087a3ce8cfda331f671af1f3201068b744b0a35f65565ce29c54c9541` | T52 的 cmdline/ramdisk + T53 SMI #65 内核（新增 MT6765 common/LARB 插件） | 中间候选；当时四个显示时钟驱动仍未启用，SMI/LARB 预计取时钟延迟。已被 T54 包含，通常无需单独刷。 |
| T54 `out/boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img` | 11,081,728 | `76a30e6582916ee12878bdcd5513b40693a3fb6c1b31684c5cd3913293f9c310` | T53 + 内建 `clk-mt6765-{mm,img,vcodec,cam}`，#66 | **已另行授权完成真机启动并还原原厂 boot**：四个时钟驱动绑定，诊断 622 条；SMI/LARB 因 SCPSYS genpd `power-controller not ready` deferred，M4U 仍未绑定。详见 docs/22。 |

T54 相对 T53 模板的内核体积变化使载荷对齐偏移从 10,944,512 移到 10,946,560，因此候选多 2,048 字节；payload 等于 `out/Image-t54-clock-providers.gz`，ramdisk 仍为 5,260 字节、偏移 0x51b00000，命令行头不变，tail 135,168 字节与 T53 相同（SHA-256 `9539abbfd5f78cfe6137a79463ef08e9a1b62c39ab75d55e2ceb97d01d9454bf`），即保留 `swiotlb=force`。

离线复核命令（只读本地文件）：

```powershell
python scripts/verify-kernel-image.py `
  --vmlinux out/vmlinux-t54 --image-gz out/Image-t54-clock-providers.gz `
  --good-dtb out/dandelion-t47-override.dtb --bad-dtb out/dandelion-t47-qemu-probe.dtb `
  --header-bundle out/bringup_fdt_blob-t50b-good.h
python scripts/verify-boot-image.py `
  out/boot-t53-smi-m4u-swiotlb-force-diag.img `
  out/boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img `
  out/Image-t54-clock-providers.gz
```

T54 构建证据（#66，`Sun Dec 20 10:55:57 CST 2026`）：Image.gz SHA-256 `5f139156b027560a2c59b0b99fc1ff2a443fe2ff05d9aa86382a2409a70b66e1`，vmlinux SHA-256 `f4af046f6fde3c6215501d3afcee56814c39a96b20727016847a1beb8660955d`，`.config` SHA-256 `35812e785ca61fb5bec75b7c7de310cba19ee5672b809d2d8d521cc9a0d42ccd`。完整过程与哈希见 [docs/19-offline-progress.md](19-offline-progress.md)。

## 3. 用户返回后的真机步骤（每步都需重新授权）

1. **只读核对设备。** `adb devices` 应看到 `EEV845AA9LBQ8X85 recovery`；确认 `ro.bootmode=recovery`，重新读取/核对 `boot` 是否仍为原厂哈希。若与上表不符，先停下调查，不沿用旧备份结论。历史记录里 `out/boot-backup-current.img` 曾是另一个镜像，不能拿来当原厂备份。
2. **首个候选只测 T52。** 获明确授权后，重新把设备当前原厂 `boot` 拉到 PC 作本次测试备份；推送 T52 候选到 `/tmp`，在设备上核对候选 SHA-256。只向 `/dev/block/by-name/boot` 写入候选覆盖的前 5,410 个 2,048 字节块并用 `conv=fsync; sync`，回读前缀哈希，确认 `recovery`/`vbmeta` 哈希未变。T52/T53 大小为 5,410 块，T54 为 5,411 块；块数必须按本次候选重新计算，多写一个块可能覆盖旧数据。
3. **重启后轮询 `adb devices`。** 之前 `adb wait-for-device` 出现过设备已回 recovery 但命令仍挂住；应短暂轮询并在异常时检查进程，不能把命令挂住当作设备没回来。记录从 `adb reboot` 到回连的时间、是否进入内核、串口/日志通道。
4. **立刻取证并还原。** 尝试读取 `/sys/fs/pstore`（T50/T50b/T51 多次看到 panic 后 pstore 仍为空，不能只依赖它）；抓取并拉回 `expdb`，同时保存新日志用于定位。然后立即从本次原厂备份完整还原 `boot`（`bs=4M conv=fsync; sync`），再次校验 `boot`/`recovery`/`vbmeta` 三个哈希并把结果写回记录。任何候选触发长时间挂起也应先恢复原厂 boot，不刷 `recovery` 兜底。
5. **先判断 T52，再决定是否进入 T54。** T52 仅改启动参数，若仍失败，保留第一批新错误再设计下一补丁，不要用 T54 混淆变量。若 T52 正常启动且 eMMC 有进展，T54 仍应作为单独、明确授权的实验；不要因一次授权覆盖后续所有候选。

### T52 应观察的证据

T52 内核仍是真机 T51 的 `#64`；变化仅在启动参数。预期日志应出现 Software IO TLB 初始化/映射；此前 `DMA addr 0x000000010125ca00+512 overflow`、`mmc0: error -28 whilst initialising MMC card`、`Failed to initialize a non-removable card` 应消失或改变。若成功，应看到 ext_csd 读取结果、`mmc0` 卡/块设备（例如 `mmcblk0` 及分区）。`swiotlb=force` 会强制 bounce，有性能代价，首目标是正确性而非吞吐。诊断 initramfs 本身不挂载根文件系统，`storage_mounted=no` 不代表存储失败；要看驱动日志和块设备枚举。

### T54 应观察的证据（仅编译验证，失败方式未知）

进入 T54 后先看内核是否仍到诊断 EL0。正常绑定链路预期为：

- 四个时钟提供者：`14000000.clock-controller`（mmsys）、`15020000`（imgsys）、`17000000`（vcodecsys）、`1a000000`（camsys）不再 unbound，能解析 DTS 中 MT6765 时钟 ID；
- `14002000.smi_common` 与 `14003000`/`17010000`/`15021000`/`1a002000` 四个 memory-controller 绑定 `mtk-smi-common` / `mtk-smi-larb`；
- M4U `10205000.m4u` 的 `mtk-iommu: mm dts parse fail` 应消失，可能绑定 `mtk-iommu`；`/sys/kernel/debug/devices_deferred` 应不再列 M4U。若绑定，再检查 `mtk_smi_larb_*` 是否在 runtime resume 中无报错地配置 SMI；离线无法确认。

仍关闭 `CONFIG_MTK_SCPSYS_PM_DOMAINS`，所以即使 SMI/M4U 绑定，也不表示电源域、显示或 Android 已可工作。若出现新的 deferred、panic、hard hang 或时钟驱动失败，保留日志后再决定是否处理。T54 改了更多代码路径，风险高于 T52，必须单独授权和还原。

## 4. 显示与 Android 用户空间：离线就绪度结论

- T54 `.config` 仍为 `# CONFIG_DRM is not set`；`CONFIG_MTK_MMSYS=m`、`CONFIG_PWM_MTK_DISP=m`、`CONFIG_PHY_MTK_MIPI_DSI=m` 等是模块而非内建，本次 initramfs 不会加载它们。
- ACK 6.12 `drivers/gpu/drm/mediatek/mtk_drm_drv.c` 的 `mtk_drm_of_ids` 没有 `mediatek,mt6765-mmsys`，`mtk_dsi.c` 也没有 MT6765 专用分支；仅把 `CONFIG_DRM_MEDIATEK=y` 打开不会让当前驱动匹配板卡。
- 工作区参考树 `refs/rabbit-r1/drivers/gpu/drm/mediatek` 已包含 MT6765 OVL/RDMA/DSI、寄存器时序、CMDQ 等较多改造，但忽略换行后的差异仍约 42 个文件、5,671 行新增/1,604 行删除，并混有其他 SoC/HDMI 重构；没有真机日志与面板时序，不适合在用户离开时盲目整包移植或宣称可以点亮。
- 板级 `kernel/dandelion.dts` 当前有意只启用 console、pwrap/PMIC、eMMC；没有面板、DSI、背光、触摸等节点。实际 Android 启动还需要 eMMC 块设备稳定后，确定分区/文件系统、内建必要模块与用户空间加载链，再逐项启用显示/输入/充电等，不在本离线批次已验证范围内。
- 因此本批次推进到“eMMC DMA 候选待测 + SMI/MT6765 时钟驱动编译链接完成”的边界；没有伪造 T52–T54 真机结果，也没有把只有静态证据的 M4U/显示说成已工作。

## 5. 已推送 GitHub 的步骤记录

| 提交 | 内容 |
|---|---|
| `658334a` | T47–T49 运行时 FDT 覆盖、诊断与打包工具 |
| `3c06bfe` | T50 `ifr_pmic_ap` pwrap gate 补丁 |
| `91eef01` | T51 MT6765 EINT-only GPIO180–190 补丁 |
| `87ed470` | T52 SWIOTLB-force 离线补丁脚本 |
| `83f3040` | T47–T52 双语报告与 README（随后离线进展以 docs/19 为准） |
| `e273741` | T53 MT6765 SMI common/LARB 支持补丁 |
| `951cecc` | T53 离线构建与候选记录 |
| `c91dbb5` | T54 四个 MT6765 显示时钟提供者配置片段 |
| `c36ee55` | T54 构建、符号验证、候选哈希与限制记录 |
| `9ca34fb` | 通用内核/FDT 与 boot 镜像离线校验脚本 |

`out/` 下二进制、构建产物和原始设备日志不进入 Git；它们的定位与完整性靠本文档及 docs/19 中的大小、SHA-256、版本与复现命令。
