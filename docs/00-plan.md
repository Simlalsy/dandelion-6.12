# 移植计划：dandelion (MT6762G) Android 内核 4.19 → 6.12

目标：以 **ACK android16-6.12** 为内核骨架，把 dandelion 的 vendor 驱动按需移植进来，尽可能推进到 Android 可启动、可交互的程度。
原则：**能跑什么就先跑什么**，每一阶段都有可验证的产物与失败证据；不做"全量移植"这种不可能完成的事。

## 阶段门（每关有明确产物）

| 门 | 目标 | 产物 | 关键依赖 | 状态 |
|---|---|---|---|---|
| G0 | 工具链与基线构建 | 6.12 arm64 `Image` + `dtbs` 构建成功 | WSL + clang/lld | 进行中 |
| G1 | 6.12 在真机起内核（串口/earlycon 有输出） | `Image` + `dandelion.dtb` + `boot.img`；last_kmsg 或 ramoops 证据 | clk/pinctrl/pwrap/UART/GIC/timer | 待开始 |
| G2 | 存储可用、能挂 rootfs | eMMC 可读写（HS200 兜底）、F2FS 挂载成功 | mtk-sd + mmc pinctrl + regulator | 待开始 |
| G3 | 显示点亮 | 面板初始化、framebuffer/DRM 出画面 | mmsys/DSI/CMDQ/MDP 或 mainline 等价实现 | 待开始 |
| G4 | Android userspace 起得来 | init → servicemanager → SurfaceFlinger（软件渲染） | binder/binderfs、dma-buf heaps、ION/sync shim、ashmem 替代 | 待开始 |
| G5 | 外设逐个通 | 触摸、充电、WiFi、音频 | NVT ts、charger、gen4m、AFE | 待开始 |
| G6 | 不可行项归档 | 相机 / modem / GPU 加速的结论与替代方案 | — | 待开始 |

## 三条硬约束（来自实测与先例）

1. **vendor `.ko` 不可复用**：4.19 编出的 `.ko` 在 6.12 上 KMI/ELF 不兼容，必须重编。所以所有 MTK 驱动都要进树或作为 out-of-tree 模块用 6.12 头文件重编。
2. **ION 与 sync 是单点**：`/dev/ion` 与 `/dev/mtk_sync` 是 display/camera/codec HAL 的入口。必须写 `mtk_dma_heap`（`dma_heap_ops` + `dma_buf_export`）与基于 `dma_fence` 的 sync 实现，并保留 `ION_IOC_*` / `MTK_SYNC_IOC_*` ioctl 翻译层，才能让旧 HAL 二进制继续工作。
3. **M4U 是最大不确定项**：优先评估 mainline `mtk_iommu_v1.c` 能否承载 MT6765 的端口表/larb 语义；不行就保留极薄的 M4U 层，DMA 映射交给 `iommu-dma`。

## 已知坑（来自 anvil 的先例，5.10 上实测）

- eMMC：mainline `mtk-sd` 对 mt6765 设 `hs400_tune=false`，HS400 会写坏（CMD6 FLUSH_CACHE 超时 → f2fs 卡死、写入 -EIO）→ 必须退回 HS200。
- Type-C/OTG：原厂用 `wusb3801x`（i2c6@0x60），无等价驱动 → 角色检测缺失。
- 时钟竞争：`clk-mt6765-{mm,cam,img,audio,vcodec,mipi0a}` 与 `mt6765-mmsys`/dispsys 抢同一节点。
- 符号重复导出：`mtk_spk_get_type`、`register_devapc_vio_callback` → modpost "exported twice"。
- devapc 的 INFRA violation IRQ storm。
- KASAN 装不进 33MB 的 boot 分区 → 调试版内核要关 KASAN 或用 `vendor_boot`。
- 从"能启动"到"日常可用"是多人月级工程，且 boot 到 `sys.boot_completed` 仍需 ~73s（anvil 实测）。

## 执行顺序（本工作区）

1. G0：`scripts/build-ack-baseline.sh`
2. 移植骨架：`vendor-mtk` out-of-tree 模块目录 + Kbuild，先编 `sync`、`m4u`、`ion`，产出错误矩阵
3. G1：`dandelion.dtb` 从 rabbit-r1 的 `mt6765.dtsi` 派生 + vendor `dandelion.dts` 的板级外设；打 `boot.img`
4. G2 之后按门推进，每步把证据写进 `docs/`

## 观察手段（关键）

- MTK cmdline 已带 `ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000` → 内核 panic 后可从 recovery 读 `/sys/fs/pstore`，这是没有串口线时唯一可靠的引导阶段观测手段。
- 现有 skyward recovery 已能读 `/dev/kmsg` 并写 `/cache/recovery/log`，可复用。
