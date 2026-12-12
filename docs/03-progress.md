# 移植进度（更新于 2026-12-12 14:40）

## 一、已完成

### 环境
- WSL 修复：原 `Ubuntu-22.04` / `Vela22` 两个发行版的 `ext4.vhdx` 已被删除（注册表指向空目录），已重建 `Ubuntu-24.04`，vhdx 放在 **E:\WSL\ubuntu2404**，不占 C 盘
- 工具链：clang/lld、gcc-aarch64-linux-gnu、dtc、pahole、bc/bison/flex、ccache 全部就绪
- 工作区：**E:\dandelion-6.12**（与 E:\9a 的 ROM 项目隔离）

### 基线
- ACK `android16-6.12` = **Linux 6.12.97**，`ARCH=arm64 LLVM=1` 构建通过
- 源码树：`/root/src/dandelion-4.19`（小米 dandelion-q-oss，67,765 文件）、`/root/src/ack-6.12`

### SoC 支持（关键结论）
**ACK 6.12 本身已有大量 MT6765 支持**，不需要从零写：

| 子系统 | 6.12 状态 |
|---|---|
| pinctrl | ✅ `pinctrl-mt6765.c` 原生 |
| 时钟 | ✅ `clk-mt6765*.c` 7 个文件原生 |
| pwrap + MT6357 | ✅ 原生 |
| SPI / MT6357 regulator / MT6397 MFD+RTC | ✅ 原生 |
| 串口 | ✅ 经 `mt6577-uart` 回退 |
| GICv3 / sysirq / systimer / arch timer / PSCI | ✅ 原生 |

### 已落地的移植（本项目新增）

| 文件 | 改动 | 说明 |
|---|---|---|
| `drivers/pmdomain/mediatek/mtk-pm-domains.c` + **新增 `mt6765-pm-domains.h`** | +5 / +172 行 | 11 个电源域（MFG/DIS/ISP/MDP/VENC/VDEC/CAM/MD1/MD2），**G1 唯一硬阻塞项** |
| `drivers/iommu/mtk_iommu.c` | +160 行 | `mt6765_data` + `mt6765_iommu_isr/config`（6.12 已是 bank 架构，无需重构） |
| `drivers/mmc/host/mtk-sd.c` | +19 行 | `mt6765_compat`（HS400 的 3 个计数器字段 6.12 结构体没有，已裁掉；HS200 可用） |
| `drivers/mailbox/mtk-cmdq-mailbox.c` | +8 行 | `gce_plat_mt6765` |
| `drivers/watchdog/mtk_wdt.c` | +6 行 | `mt6765_data` |
| `drivers/soc/mediatek/mtk-pmic-wrap.c` | 1 行 | `devm_reset_control_get` → `_optional`（正解，替代 DTS 里的假 reset 句柄） |
| `arch/arm64/boot/dts/mediatek/dandelion.dts` | **新增 260 行** | 板级 DTS，编译 0 error / 0 warning |
| `arch/arm64/boot/dts/mediatek/mt6765.dtsi` 等 | 新增/同步 | SoC dtsi + mt6357.dtsi + 7 个缺失的 dt-bindings |
| `arch/arm64/configs/dandelion_defconfig` | 新增 | arm64 defconfig + MT6765 起机项 |

### 真机取证（重要）
从正在运行的 AOSPA boot.img 反编译出真实 DTB（4,751 行），拿到确切参数并**纠正了多处猜测**：

- **ramoops 在 `0xb0000000`，4 MB**（不是 cmdline 里的 `0x47c90000`）——首启失败唯一可取证通道
- 内存窗口 `0x40000000 ~ 0x1BFFFFFFF` = 6 GiB（`/proc/iomem` 实测 15 段，4GB 以上有一整段）
- eMMC `0x11230000` / IRQ 79 / 8-bit / 200 MHz / AUX1 pinmux
- UART0 `0x11002000` / IRQ 91（节点名 `serial@11020000` 是 MTK 怪癖）
- pwrap `0x1000d000` / IRQ 179；PMIC IRQ = GPIO144
- 充电 IC = bq2560x @ i2c5 0x6B；触摸 IRQ = GPIO0；指纹 spi0 + GPIO172/2

## 二、验证通道（不需串口线）

recovery 的 ramoops 由 LK 经 cmdline 传 `0x47c90000/0xe0000`，且 4.19 recovery 内核开了 `CONFIG_PSTORE_RAM` + `CONFIG_PSTORE_LAST_KMSG`。
→ **刷入新 boot.img → 内核 panic → 自动重启 → 进 recovery → `cat /sys/fs/pstore/*` 读日志**。

boot.img 打包参数已从原厂解剖并**双向验证**（用原厂 kernel+ramdisk+dtb 重打包，尺寸与偏移完全一致）。

## 三、剩余风险（首启最可能挂在这三处）

1. **eMMC pinmux 的 AUX1/func1 判断** —— 症状 `mmc0: error -110 whilst initialising MMC card`
2. **6 GiB 平铺 range 的空洞**：真机有十几段 modem/TEE/SCP 保留区，DTS 只保留 ramoops；若 LK 不补 reserved-memory，内核可能把页分配到 modem DRAM 上
3. **pwrap 探测**：已改 optional，但若 LK 未初始化 wrapper，`pwrap_init()` 会跑真实初始化流程，时序可能不对
