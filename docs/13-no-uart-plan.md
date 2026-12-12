# 第 5 轮：不拆机、无 UART 的观测方案

约束确认：**不能拆机，拿不到 UART 焊盘**。所以必须靠软件把"内核跑到哪一步"变成可读信号。

## 本轮新增的排除项

**expdb 的 pstore 区不是通用日志通道。** 二进制安全抓下来（917,504 字节）后看到的是
**12 月 6 日 4.19 Android 的旧日志**：

```
===1796614861.525946-C
[ 1581.811755]  (0)[587:mtp]skyward: mtp: the computer configured the function
[ 1581.811817]  (0)[587:mtp]skyward: mtp: the computer let the function go
```

`Linux version` 出现 **0 次**，`dandelion` 0 次。说明：LK 的 kedump 在 6.12 失败后**没有**拷贝任何东西，
因为 6.12 缺少 MTK 的 mrdump 驱动，无法在 0x47d70000 写异常标记让 LK 识别为崩溃。

## 到现在为止尝试过的所有观测通道（全部失败）

| 通道 | 失败原因 |
|---|---|
| ramoops 内存区 0x47c90000 | recovery 自己一启动就挂 ramoops 并启 console，覆盖证据 |
| `pstore_blk` → ffu 分区 | 分区保持全零，说明内核没跑到 pstore_blk 初始化（或没 panic、或没绑上块设备）|
| expdb / LK kedump | 只有旧快照；6.12 无法置异常标记，LK 不会转储 |
| 帧缓冲白带 0x7EC50000 | LK 交接后显示控制器不再刷新那块缓冲 |
| splash console（自写 console 驱动）| 同上；且 6.12 侧没有重新初始化 DSI |
| `adb`（Android 内）| 无 root，读不了 boot/pstore |

## 剩下的软件路线（按性价比）

### 路线 A：极简 initramfs + USB gadget 串口（**首选**）

思路：不用 vendor ramdisk，自己做一个几 MB 的 initramfs，里面只放 busybox + 一段初始化脚本：

```
mount -t configfs none /sys/kernel/config
mkdir -p /sys/kernel/config/usb_gadget/g1
... 配置 idVendor/idProduct/acm ...
ln -s functions/acm.usb0 configs/c.1/
echo <udc> > UDC
exec /dev/ttyGS0
```

需要的 6.12 配置：`CONFIG_USB_CONFIGFS`、`CONFIG_USB_CONFIGFS_ACM`、`CONFIG_USB_MUSB_HDRC`、
`CONFIG_USB_MUSB_MTU3`（MT6765 用的是 MUSB）。

**判据**：只要 PC 上出现一个新的 `/dev/ttyACMx` 或 `lsusb` 多一个设备，就说明**内核已经跑到了 init**；
如果 USB 毫无反应，说明内核在 init 之前就死了。这条不需要焊线，而且能给出明确的二分点。

### 路线 B：充电 IC / 指示灯（**第二判据**）

板载充电 IC `bq2560x`/`cx7601` 在 i2c5 `0x6B`，6.12 有 `CONFIG_CHARGER_BQ256XX`。
如果能 probe 成功，就可以用指示灯**闪码**表示进度（比如 3 闪 = 到 init，5 闪 = 到 mmc）。
这只需要 i2c + 一个驱动，比显示小得多，而且是肉眼可见的。

### 路线 C：显示（最终必须做，但最大）

MT6765 的 DSI 在 `0x14014000`，mainline 的 `mediatek` DRM 驱动**不支持 MT6765**，
需要自己加 SoC 支持 + 面板驱动（`nt36525b_vdo_hdp_boe_xinli`，720×1600）。
这是后面"显示"阶段的正式工作，不适合作为第一步的观测手段。

## 建议的执行顺序

1. 先做路线 A（极简 initramfs + gadget 串口）——它能把"内核是否到达 init"这个问题一刀切开
2. 若 A 无反应 → 内核死在早期，转去做 ROUTE B（指示灯闪码）做粗粒度二分
3. 若 A 有反应 → 直接用 USB 串口当 console，按 bring-up 顺序推进

## 当前设备状态

已恢复官方镜像，Android 正常（`sys.boot_completed=1`）。
`boot` 原始备份在 `out/boot-backup-current.img`。

## 可复用资产

- 打包：`scripts/make-bootimg.ps1`（header v2 / page 2048 / base 0x40000000）
- 6.12 构建：`/root/src/ack-6.12`，`make ARCH=arm64 LLVM=1 -j16 Image dtbs`
- 4.19 构建（对照组，已验证能启动）：`scripts/build-419-neutron2.sh`
- 官方外围件：`out/official-unpack/{kernel,dtb,ramdisk}`
- 已验证能启动的组合：自编内核 + 官方 dtb + 官方 ramdisk + 官方 cmdline（T22）

## 第 5 轮结果（补充）

### 抓到一个自伤：`Image.gz` 不在 `make Image` 的依赖链里

```
.config                    18:56:40
arch/arm64/boot/Image      18:56:56   ← 真的重编了
arch/arm64/boot/Image.gz   17:49:47   ← 还是旧的
```

后果：**T26 / T27 刷进去的内核里根本没有 pstore**，所以"pstore_blk 什么都没写"这个现象虽然真实，
归因却是错的。以后一律用 `make Image.gz dtbs`，并在刷机前核对 `Image.gz` 的时间戳与大小。

### 第二个配置漏洞

`CONFIG_USB_MUSB_MEDIATEK` 依赖 `NOP_USB_XCEIV`，之前没开，所以 MUSB 平台胶水层没编进去。

### T28：USB gadget 串口控制台（新内核，已验证符号）

- `Image.gz` 10,886,597（旧的是 10,675,641），`Image` 30,472,200
- `vmlinux` 里 pstore 符号 106 个，`mtk_musb_driver_init6`、`f_acm` 都在
- 配置全绿：`USB_MUSB_MEDIATEK` / `USB_MUSB_HDRC` / `USB_GADGET` / `USB_CONFIGFS` /
  `USB_CONFIGFS_ACM` / `NOP_USB_XCEIV` / `PHY_MTK_TPHY` / `PSTORE` / `PSTORE_RAM` /
  `PSTORE_CONSOLE` / `PSTORE_BLK` 全 =y
- `dandelion.dts` 追加 `&usb2` / `&u2phy` / `&u2port` 的 `status = "okay"`
- initramfs 1.1 MB，`/init` 自动建 ACM gadget 并 `exec sh` 到 `/dev/ttyGS0`

**结果：刷入后 PC 上 90 秒内没有枚举出任何新 USB 设备。**

但这条还**不能定案**——有两种解释没分开：
1. 6.12 死在 init 之前（那么 MUSB 永远 probe 不到）
2. MUSB 驱动没 probe 成功（内核活着但 USB 没起来）

### 下一轮必须先做的对照（关键）

**用已知能启动的 4.19 内核 + 同一个极简 initramfs 刷一次。**
- 若 4.19 也不枚举 → 是我的 gadget 配置有问题，T28 的结果无意义
- 若 4.19 能枚举 → 坐实 6.12 死在早期，而且同时得到了一条可用的 USB 串口通道

## 第 6 轮结果：这条对照也失败了，T28 结论作废

T29 = **已知能启动的 4.19 内核** + 官方 dtb + 同一个极简 initramfs。

**结果：同样没有任何 USB 设备枚举出来**（`adb devices` 空，串口列表只有蓝牙那两个）。

结论：
- 极简 initramfs 方案在**能启动的 4.19 上也不工作** → 说明是我的 gadget 初始化本身有问题
  （极可能 4.19 用的是 MTK 自家 UDC，`# CONFIG_USB_MUSB_HDRC is not set`，configfs 建了
  gadget 但没有可用 UDC，`echo $UDC > UDC` 那步静默失败）
- **所以 T28 的“没枚举”不能用来推断 6.12 死没死。这条证据作废。**

## 下次继续时的第一件事

要么修好 gadget 方案（先用 4.19 验证到能枚举为止，再拿 6.12 比），
要么换一个**完全不依赖驱动、也不依赖用户态**的早期标记手段。

一个还没试过、可行性较高的方向：**在 `arch/arm64/kernel/head.S` 里直接用 MMIO 把
MTK 的 UART0（`0x11002000`）配置起来并输出字符**——不经过 8250 驱动、不经过 console 框架，
纯裸写寄存器。虽然 UART 没引出，但**如果板上 UART 的 TX 恰好和某个可观测的东西复用**就赚了；
即使不行，这条也验证了“内核是否执行到 head.S”的问题。

更实际的备选：给 6.12 补上 **充电 IC（bq2560x，i2c5 0x6B）** 或 led 驱动，用指示灯闪码表示进度
——这只需要 i2c 总线和一个小驱动，而且是肉眼可见的。


