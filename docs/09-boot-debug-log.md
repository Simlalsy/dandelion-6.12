# 启动调试日志（2026-12-12 下午）

## 结论速查表

| 问题 | 症状 | 根因 | 状态 |
|---|---|---|---|
| 内核零输出、连 USB 都不枚举 | 刷入后设备完全不响应 | `CONFIG_ARM64_VA_BITS=52`（6.12 的 arm64 defconfig 默认值），Cortex-A53 是 ARMv8.0-A 不支持 LVA | ✅ 已修（改为 39 位 VA / 48 位 PA） |
| 镜像入口不是指令 | `code0 = 0xfa405a4d`（"MZ@" DOS 头） | `CONFIG_EFI=y` 让 Image 开头变成 PE/COFF DOS 头，而原厂镜像开头是 `b` 分支 | ✅ 已修（关闭 EFI，`code0` 现在是 `0xd503201f` = NOP） |
| 内核启动后反复重启 | logo 每 15~20 秒闪一次 | **不是 panic**，是 MTK TOPRGU 硬件看门狗复位——内核卡死在某个驱动初始化里 | 🔄 二分定位中 |
| 日志无法读取 | ramoops 写了但读不到 | 没有 `/dev/mem`（`STRICT_DEVMEM` 挡住）、没有 `/proc/kcore`、`pstore_blk` 注册太晚 | 🔧 已建 1 bit 判据替代 |

## 已建立的"无需日志"判据

`panic=0` + `rdinit=/nonexistent` 时：

| 现象 | 含义 |
|---|---|
| 开机 logo **冻结** | 内核跑完了全部 initcall，走到 `quiet` panic 并 halt —— **该配置是干净的** |
| logo **继续闪** | 内核卡死在某处，硬件看门狗复位 —— **该配置有问题** |

这个判据完全不需要串口、不需要日志，只需要人看一眼屏幕。

## 实验记录

### T0 — 打包链路对照（成功）
用我们的 `mkbootimg` 重打**原厂 kernel + 原厂 dtb + 原厂 ramdisk** → 20 秒内正常启动进 Android（AOSPA Celerity，`sys.boot_completed=1`）。
**证明打包参数完全正确**，问题在镜像内容。

### T1 — VA_BITS=52（失败，找出了根因 1）
`E:\dandelion-6.12\out\boot-t1-612.img` → 设备无响应，`bootreason=lk_crash`。
后来查明是 52 位 VA 在 A53 上 MMU 一开就死。

### T1a — 我们的内核 + 原厂 dtb + 原厂 ramdisk（失败但不可判定）
无 adb。但参考价值有限——我们的内核本来就没有 USB 驱动。

### T3/T7 — pstore_blk / ramoops 日志通道（均失败）
- `pstore_blk` 写到 `ffu`(mmcblk0p6)：ffu 全零
- ramoops 对齐 recovery 的 `0x47c90000`：`/sys/fs/pstore` 为空

### T4 — 关闭 EFI（重大进展）
`code0` 从 `0xfa405a4d`（"MZ@"）变成 `0xd503201f`（NOP），`pe_off` 从 0x40 变成 0x0。
之后**确认内核真的在跑了**（见下）。

### 决定性观察 — logo 闪烁周期
追问用户后得知 logo **每 15~20 秒闪一次**，与 `panic=15` 吻合 → 一度以为内核在 panic。

### T9 — `panic=0`（推翻上述判断）
`panic=0` 下 logo **仍在闪** → 不是 panic，是看门狗复位。
**内核卡死在驱动的 initcall 里，根本没走到 `init` 阶段。**

### V0 — 关掉全部 MTK 专用驱动（成功）
禁掉 pwrap / mmc / scpsys / watchdog / iommu / cmdq / pinctrl-mt6765 / clk-mt6765* / 8250_mt6577 / mfd-mt6397 / regulator-mt6357 / rtc-mt6397 后：
**logo 冻结** → 内核完整跑完初始化。
**核心内核（GIC、arch timer、内存、PSCI、镜像格式）全部正常。**

## 驱动分组（用于二分）

| 组 | 内容 | MTK 节点 |
|---|---|---|
| A | `PINCTRL_MT6765`, `COMMON_CLK_MT6765{,_AUDIOSYS,_CAMSYS,_IMGSYS,_MIPI0ASYS,_MMSYS,_VCODECSYS}` | pinctrl / topckgen / infracfg / apmixedsys |
| B | `MTK_PMIC_WRAP`, `MFD_MT6397`, `REGULATOR_MT6357`, `RTC_DRV_MT6397` | pwrap / main_pmic / mt6357regulator |
| C | `MMC_MTK`, `MTK_SCPSYS`, `MTK_SCPSYS_PM_DOMAINS`, `MEDIATEK_WATCHDOG` | msdc / scpsys / toprgu |
| D | `MTK_IOMMU`, `MTK_CMDQ`, `MTK_CMDQ_MBOX`, `SERIAL_8250_MT6577`, `MTK_DEVAPC` | m4u / gce / uart / devapc |

## 诊断工具（本工作区新增）

- `patches/mtk_kmsg_dump.c` — panic 时把整段 kern.log 写进裸块设备（`ffu` 分区）。
  注册在 `subsys_initcall`，另在 `late_initcall` 写一个 `MTKDUMP01 boot` 标记用于判断是否跑完初始化。
  **注意：本机卡死在 initcall 阶段，所以它还没被触发过。**
- `scripts/make-bootimg.ps1` — 打包，参数已用原厂镜像双向验证
- `scripts/fdtput-ramoops.sh` — 用 `fdtput` 原地改 dtb 节点
- `scripts/bisect-group.sh` / `build-all-groups.sh` — 驱动组二分

## 分区备忘录

| 分区 | 设备 | 大小 | 用途 |
|---|---|---|---|
| `boot` | — | 64 MB | 我们刷测试镜像的地方；备份在 `out/boot-backup-current.img` |
| `ffu` | `/dev/block/mmcblk0p6` | 8 MB | **全零、无人使用**，被选作 panic 转储目标；原始备份 `out/ffu-backup.img` |
| `expdb` | `/dev/block/mmcblk0p4` | 20 MB | MTK 崩溃日志，LK 每次异常启动会写 |
| `cache` | — | 216 MB | recovery 临时文件 |
