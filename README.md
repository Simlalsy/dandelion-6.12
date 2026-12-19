# dandelion-6.12

把 **Redmi 9A（dandelion / MediaTek MT6762G）** 的 Android 内核从 **Linux 4.19** 移植到 **Linux 6.12** 的工作区：设备树、驱动补丁、可复现构建链、打包/刷写脚本，以及每一次实验的完整记录。

> **当前状态（2026-12-12）**：移植面已完成并可复现构建；**6.12 尚未观察到成功启动**，卡点是"无法观测内核是否执行"。
> 本文如实记录了这个结论，以及为此排除掉的所有假设（包括几个后来被证伪的判断）。

---

> ## ⚠️ 刷写安全红线（2026-12-19 事故后新增，必读）
>
> **不要把未验证能否启动的自制内核刷进 `recovery` 分区。**
> 一旦 `boot` 与 `recovery` 同时不可启动，`adb` / `fastboot` **全部失效**，
> 唯一退路是 **MTK BROM（`VID_0E8D&PID_0003` COM 口）**，代价为
> **全盘格式化 + 清数据 + bootloader 重新上锁 + 分区表恢复原厂**。
>
> - 动 `boot` / `recovery` / `seccfg` 前，先确认 USB 线、MTK Auth Bypass Tool、SP Flash Tool + 官方固件包就位
> - 优先用 **root + `dd` 在系统内操作**（有 adb 就有无限次重试）；写前先 `dd` 备份到 PC 并记 sha256
> - **绝不点 `Format All + Download`**，除非明确要恢复原厂
>
> 完整事故经过、恢复流程、命令行/工具链为什么救不了砖，以及本机 recovery 的两个坑（`recovery-from-boot` 回写、LK 不解析 BCB），
> 见 [`docs/15-flash-safety.md`](docs/15-flash-safety.md)。

---

## 1. 设备

| 项 | 值 |
|---|---|
| 机型 | Redmi 9A，代号 `dandelion` |
| SoC | MT6762G（MT6765 家族，4×Cortex-A53 + 4×A53，ARMv8.0-A） |
| 内存 / 存储 | 6 GiB / 128 GB（`super` 6 GiB，`userdata` 108.5 GiB） |
| 原内核 | `4.19.325-cip137-st21-Nadeko` |
| ROM | AOSPA 17（`ro.build.type=user`，无 root、无 `su`） |
| 分区（相关） | `boot` 64 MB · `recovery` 64 MB · `cache` 216 MB · `expdb` 20 MB · `ffu` 8 MB（全零、无人使用） |

板级关键事实（含出处）见 [`docs/01-dandelion-board-facts.md`](docs/01-dandelion-board-facts.md)。

---

## 2. 当前状态

### 已完成并验证

- **5 个驱动的 MT6765 支持**（移植自 vendor 7.3.8 树，适配 6.12 结构差异）：

  | 驱动 | 文件 | 落地验证 |
  |---|---|---|
  | watchdog | `drivers/watchdog/mtk_wdt.c` | `vmlinux` 内有 `mt6765_data` |
  | GCE/cmdq | `drivers/mailbox/mtk-cmdq-mailbox.c` | 因 `CONFIG_MTK_CMDQ=m` 单独编 `.ko`，`gce_plat_mt6765` 符号在 |
  | MMC | `drivers/mmc/host/mtk-sd.c` | `mt6765_compat` 在镜像内 |
  | scpsys 电源域 | `drivers/pmdomain/mediatek/mt6765-pm-domains.h`（新增，172 行）+ `mtk-pm-domains.c` | `mt6765_scpsys_data` 在镜像内 |
  | IOMMU/M4U | `drivers/iommu/mtk_iommu.c`（+160 行） | `mt6765_iommu_isr` 在镜像内 |

- **设备树**：`mt6765.dtsi`（新增 1614 行，覆盖 CPU/PSI/GIC/sysirq/topckgen/infracfg/apmixed/pinctrl/scpsys/watchdog/pwrap/i2c/spi/mmc/usb/thermalsys 等）+ `dandelion.dts`
- **构建链**：`make ARCH=arm64 LLVM=1 Image.gz dtbs`，干净全量构建通过，全树 0 warning
- **打包链**：mkbootimg（header v2 / page 2048 / base 0x40000000 / kernel 0x80000 / ramdisk 0x11b00000 / tags & dtb 0x7880000），用原厂内核+原厂 dtb 重打包实测**能进 Android**
- **一条经过验证的"能启动"基线**：自编内核 + **官方 dtb + 官方 ramdisk + 官方 cmdline** 实测能启动（见下）

### 关键对照实验结果

| # | 内核 | 外围件 | 结果 |
|---|---|---|---|
| T0 | 原厂 4.19 | 我们的 mkbootimg 重打包 | ✅ |
| — | 原厂 4.19 | 自定义 cmdline | ✅（证明 cmdline 通道有效） |
| T20 | 官方 release 4.19 | 原样刷 | ✅ |
| T19 | 自编 4.19（clang 18） | 原厂 dtb + AOSPA ramdisk | ❌ |
| T21 | 自编 4.19（Neutron clang 24） | 原厂 dtb + AOSPA ramdisk | ❌ |
| **T22** | **自编 4.19（Neutron clang 24）** | **官方 dtb + 官方 ramdisk + 官方 cmdline** | ✅ **能启动** |
| T24/T25 | 自编 6.12 | 官方外围件 | ❌ |
| T28 | 自编 6.12（USB gadget console） | 我们的 dtb + 极简 initramfs | ❌（PC 未枚举） |
| T29 | 自编 4.19 + 同一 initramfs（对照） | 官方 dtb | ❌（同样未枚举 → **T28 结论作废**） |

**T22 的意义**：同一份自编内核，只换外围件就从"不启动"变成"能启动"。这说明此前大量"内核不启动"的现象里，有相当一部分其实**不是内核的问题**。

### 未完成

**6.12 目前没有确凿证据说明它执行过哪怕一条指令。** 所有观测通道都试过并失败：

| 通道 | 失效原因 |
|---|---|
| `expdb` / LK `kedump` | 只有 12 月 6 日的旧快照；6.12 缺 MTK `mrdump` 驱动，置不了异常标记，LK 不会转储 |
| `ramoops` 内存区 `0x47c90000` | recovery 自己一启动就挂 ramoops 并启 console，覆盖证据 |
| `pstore_blk` → `ffu` 分区 | 首次测试时内核里**根本没编 pstore**（构建命令错误），结论作废 |
| 帧缓冲白带 / 自写 splash console | LK 交接后显示控制器不再刷新该缓冲，屏幕无变化 |
| USB gadget 串口控制台 | 连能启动的 4.19 也不枚举 → 方案本身不成立 |
| UART | 不能拆机，拿不到焊盘 |

> ⚠️ 上面几项里有**三条曾被当成证据**、后来被自己推翻：expdb 通道、"pstore_blk 什么都没写"、帧缓冲白带。
> 详见 [`docs/13-no-uart-plan.md`](docs/13-no-uart-plan.md) 的"作废"小节。引用本仓库结论时请注意这一点。

---

## 3. 仓库结构

```
docs/      分析记录（板级事实、驱动缺口、dts 设计、启动链、每轮实验结论）
scripts/   构建 / 打包 / 刷写 / 分析脚本（.sh 在 WSL 内跑，.ps1 在 Windows 侧）
patches/   三个早期日志通道尝试（splashlog.c、mtk_ram_console_early.c、mtk_kmsg_dump.c）
kernel/    关键产物：dandelion.dts、mt6765.dtsi、mt6765-pm-domains.h、驱动补丁
refs/      外部参考资料（anvil 的 MT6762 5.10 移植材料、Rabbit R1 的 mt6765 DTS 抽取）
notes/     移植过程中与子代理的会话记录（原始、未整理）
```

值得先看的几篇：

| 文档 | 内容 |
|---|---|
| [`docs/01-dandelion-board-facts.md`](docs/01-dandelion-board-facts.md) | 板级硬件事实与出处（触摸 GPIO0、eMMC AUX1、充电 IC i2c5 0x6B…） |
| [`docs/02-driver-gap.md`](docs/02-driver-gap.md) | 434 个 compatible 与 6.12 的逐项比对，量化移植面 |
| [`docs/04-driver-patches.md`](docs/04-driver-patches.md) | 5 个驱动的适配细节与构建验证 |
| [`docs/05-dandelion-dts.md`](docs/05-dandelion-dts.md) | 设备树设计依据 |
| [`docs/10-boot-chain-facts.md`](docs/10-boot-chain-facts.md) | LK 如何改设备树、`atag,videolfb` 的小端编码、`mblock-1…14` 布局 |
| [`docs/11-current-status.md`](docs/11-current-status.md) | 状态总纲与对照矩阵 |
| [`docs/13-no-uart-plan.md`](docs/13-no-uart-plan.md) | 无 UART 约束下的观测方案与失效证据清单 |

---

## 4. 复现

### 构建 6.12

```bash
# 内核树：AOSP ACK android16-6.12
cd /path/to/ack-6.12
# 应用 kernel/ 下的驱动补丁与 dts
make ARCH=arm64 LLVM=1 -j$(nproc) Image.gz dtbs
```

> **坑**：`Image.gz` **不在 `make Image` 的依赖链里**。必须显式 `make Image.gz`，
> 否则拷出去的是上一次的旧内核（这个坑直接导致过一轮错误结论）。

### 打包

```powershell
.\scripts\make-bootimg.ps1 `
  -Kernel  <Image.gz> `
  -Dtb     <dtb> `
  -Ramdisk <ramdisk.gz> `
  -Out     <boot.img> `
  -Cmdline 'androidboot.hardware=mt6765 loglevel=8'
```

### 刷写

Android 侧是 `user` 版、无 root，**只能走 recovery**：

```bash
adb push boot.img /cache/boot.img
adb shell 'dd if=/cache/boot.img of=/dev/block/by-name/boot bs=4096'
adb shell 'sync'
adb reboot
```

---

## 5. 用过的工具链

- **Neutron clang 24**（官方 release 内核就是用它的）：`antman -S` 安装到 `/root/tc/neutron`
- 4.19 树**不支持 `LLVM=1`**（那是 5.x 才有的），必须用
  `CC=clang CROSS_COMPILE=aarch64-linux-gnu- LD=ld.lld AR=llvm-ar ...`
- 混用 LLVM 版本会炸：`Invalid attribute group entry (Producer: 'LLVM24.0.0git' Reader: 'LLVM 18.1.3')`
  → 先 `export PATH=/root/tc/neutron/bin:$PATH`，再全部用裸命令名

---

## 6. 下一步

1. **先解决观测**。没有 UART 的情况下，最可行的是用**指示灯闪码**表示进度：
   充电 IC `bq2560x` 在 i2c5 `0x6B`，6.12 有现成驱动，只要 i2c + 一个节点就能 probe，
   肉眼可见且不依赖内核自身健康状态。
2. 确认内核能跑到 `init` 之后，按 `head.S → 早期页表 → start_kernel` 顺序排查。
3. 参考 anvil（MT6762 在 5.10 GKI 上跑 Android 的先例）的 dts 与 config 差异。
4. 之后才是显示（MT6765 的 DSI 在 `0x14014000`，mainline `mediatek` DRM 不支持 MT6765，
   需要自己加 SoC 支持与面板驱动 `nt36525b_vdo_hdp_boe_xinli`）。

---

## 7. 参考

- [blossom-4.19-universal](https://github.com/plmzaq2112/blossom-4.19-universal) — 本设备的 4.19 主线化内核（含 `dandelion.dts`）
- [dandelion-4.19-purity](https://github.com/plmzaq2112/dandelion-4.19-purity) — 纯净版
- AOSP ACK `android16-6.12` — 6.12 基线

> 该仓库的 README 明确警告：**不要把新编的 `mt6765.dtb` 打进 boot.img**，会让 LK 崩；
> 发布一律使用固定的 `1020boot.dtb`（126,985 字节）。

---

## 许可

文档与脚本：MIT。移植自 vendor 树的驱动代码遵循其原始 GPL-2.0 许可。
