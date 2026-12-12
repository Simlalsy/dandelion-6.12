# 05 — `dandelion.dts` 设计说明（Linux 6.12 / MT6762G）

产出物：

| 文件 | 说明 |
|---|---|
| `/root/src/ack-6.12/arch/arm64/boot/dts/mediatek/dandelion.dts` | 本报告描述的对象，260 行 / 8,657 B |
| `/root/src/ack-6.12/arch/arm64/boot/dts/mediatek/dandelion.dtb` | 编译产物，**32,285 B** |
| `E:\dandelion-6.12\out\dandelion.dtb` | 拷贝，sha256 `cf630e02e2125d7a09ff5f6930d73ab7ed95dfd15492591b4485c6aa8ec86123` |
| `arch/arm64/boot/dts/mediatek/Makefile:94` | `dtb-$(CONFIG_ARCH_MEDIATEK) += dandelion.dtb` |

编译：`make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb` → **0 error / 0 warning**。

## 0. 引用来源与行号约定

| 代号 | 文件 |
|---|---|
| **【stock】** | `E:\dandelion-6.12\out\stock-decompiled.dts`（真机 boot.img 里那颗 dtb 反编译，4751 行） |
| **【v4.19】** | `/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek/cust_mt6765_msdc.dtsi`（原厂 eMMC 板级，223 行） |
| **【dtsi】** | `/root/src/ack-6.12/arch/arm64/boot/dts/mediatek/mt6765.dtsi`（1614 行，不可修改） |
| **【pmic】** | `mt6357.dtsi`（277 行，不可修改） |
| **【nokia】** | `mt6765-nokia-roo.dts`（467 行，不可修改，仅作对照） |
| **【驱动】** | `/root/src/ack-6.12/drivers/**`（6.12.97 ACK，只读核对） |

**【stock】的行号是反编译后文本的行号**，只对这份 159 KB 的产物成立。

---

## 1. 节点逐条论证

### 1.1 顶层 `model` / `compatible` / `chassis-type`

```dts
model = "Xiaomi Redmi 9A";
compatible = "xiaomi,dandelion", "mediatek,mt6762", "mediatek,mt6765";
chassis-type = "handset";
```

- `mediatek,mt6762` / `mediatek,mt6765` 两个 SoC 兼容串是给驱动的 `of_match` 用的：绝大多数 MT6765 驱动同时接受两者（例：`mtk-sd.c:647` 只列了 `mediatek,mt6765-mmc`，但 DT 里我们保留 `mt6765` 在最右，保证能命中）。
- `xiaomi,dandelion` 排最前，但**内核里没有任何 `of_match` 用它** —— 它只是让这份 DT 自证身份。arm64 不需要 machine descriptor，所以不留也不影响起机。
- 真机 `/proc/device-tree/compatible` 是 `mediatek,MT6765`（大写、vendor 风格），**不能照抄**：mainline 的 `of_match` 全是小写，抄过去一个驱动都匹配不上。
- `chassis-type` 从 【nokia】:20 学来，`systemd`/`udev` 用它判断设备类型，无副作用。

### 1.2 `aliases { mmc0 = &mmc0; }`

【dtsi】:24-43 已经给了 `serial0 → &uart0`、`i2c0..6`、`spi0..5` 等，但**没有 `mmc0`**。
`mmc0` 别名决定 `/dev/mmcblk0` 的编号。若缺失，eMMC 可能枚举成 `mmcblk1`（如果 SD 卡先probe），rootfs 的 `root=` 就指错盘。加一行消除这个不确定性。

### 1.3 `chosen`

```dts
stdout-path = "serial0:921600n8";
bootargs = "console=ttyS0,921600n8 earlycon=mtk8250,mmio32,0x11002000 loglevel=8 ignore_loglevel keep_bootcon";
```

- `serial0` 来自 【dtsi】:41 的别名，指向 `uart0`（0x11002000）。真机 uart0 物理地址见 【stock】:2673-2682（`reg = <0x00 0x11002000 0x00 0x1000>`），与 【dtsi】:850-861 一致。
- **921600n8**：任务给定值。注意真机 cmdline 是 `921600n1`（【stock】:10-11），`n1` 是"8 数据位无校验 1 停止位"的另一种写法，**二者等价**。我们统一写 `n8`。
- `earlycon=mtk8250,mmio32,0x11002000`：`8250_mtk.c:676` 有 `OF_EARLYCON_DECLARE(mtk8250, "mediatek,mt6577-uart", early_mtk8250_setup)`，**`mtk8250` 这个名字是真实注册的**，earlycon 能在 `early_init_dt_scan_chosen()` 阶段就工作，此时 pinctrl/clock 驱动都还没起来。这是首启唯一的观测手段。
- `keep_bootcon`：防止 `console_initcall` 之后把 earlycon 摘掉。首启时串口是唯一的输出通道，摘掉了就瞎了。
- `loglevel=8 ignore_loglevel`：把所有 `pr_debug`/`dev_dbg` 都打出来，包括 `pwrap_probe` 里的 `dev_dbg("cannot get pwrap reset: %d")` —— 这条正是下面 §4.1 要抓的证据。
- **没有 `ramoops.mem_address=...`**：任务书原本要求带，但真机 dtb 用的是 DT 节点（【stock】:535-545，0xb0000000），如果把 cmdline 的 `ramoops.mem_address=0x47c90000` 也传进去，内核会**再保留一块 4 MB 的重复区域**，并且两个地址会打架，ramoops 读到的是垃圾。以 DT 为准（见 §1.5）。
- 没有 `maxcpus=8`：DT 里 8 个 CPU 全是启用的，不需要命令行限制。

### 1.4 `memory@40000000` —— 这里踩了一个会把 6 GB 变成 2 GB 的坑

```dts
memory@40000000 {
	device_type = "memory";
	reg = <0 0x40000000 0x1 0x80000000>;
};
```

**任务书给的写法 `<0 0x40000000 0 0x180000000>` 是错的**，编译时 dtc 直接报警：

```
WARNING: dandelion.dts:62.25-36: Value 0x0000000180000000 truncated to 0x80000000
```

根节点 `#size-cells = <2>`（【dtsi】:22-23），所以 `reg` 是 4 个 cell：`<addr_hi addr_lo size_hi size_lo>`。`0x180000000` 需要 33 位，塞不进一个 cell，dtc **静默截断成 0x80000000** —— 结果是内核只认 2 GiB 内存，而且这个错误看起来完全合理（`MemTotal: 2048000K` 不会触发任何 panic）。正确写法是把高位移到第三个 cell：`<0 0x40000000 0x1 0x80000000>`。

数值来源：
- DRAM 基址 0x40000000，窗口 0x40000000–0x1BFFFFFFF，正好 6 GiB（lead 提供的真机 `/proc/iomem`；【stock】:525-526 里只有 `0x20000000` 的 512 MB 占位，说明 LK 会重写该节点）。
- 反编译验证：`reg = <0x00 0x40000000 0x01 0x80000000>`（`/tmp/dandelion.dts:1739-1742`），末地址 = 0x1C0000000。

**注意**：这 6 GiB 在物理上不是连续的（modem / TEE / SCP / 显示 carve-out 都在里面打洞，见 lead 的 `/proc/iomem`）。DT 里只能用一条平铺 range 描述，因为内核 `memblock` 不认"带洞的大 range"；洞靠 `reserved-memory` 和固件自己的保护来让路。这一点是**推测性风险**，见 §5 与 §8。

### 1.5 `reserved-memory` / `ramoops@b0000000`

```dts
ramoops@b0000000 {
	compatible = "ramoops";
	reg = <0 0xb0000000 0 0x400000>;
	record-size = <0x40000>;
	console-size = <0x100000>;
	pmsg-size = <0x100000>;
	unbuffered;
	no-map;
};
```

**逐字抄自【stock】:535-545**（`reg`/`record-size`/`console-size`/`pmsg-size`/`unbuffered`/`no-map` 全部一致）。

为什么必须原样：
- 这是首启唯一的尸检手段。串口只有 921600 bps，一次 panic 的完整 backtrace 经常打不完；ramoops 能留下 256 KB 的 `record`（panic/oops 记录）+ 1 MB 的 `console`（dmesg 尾部）+ 1 MB 的 `pmsg`（用户态消息）。
- 地址必须和 bootloader 已经腾出来的那块一致，否则内核把日志写进正在被 modem 使用的 DRAM，等于制造新的崩溃。
- **lead 的更正优先于任务书**：任务书说 0x47c90000 / 0xe0000，那是 recovery 的 cmdline；真机 dtb 是 **0xb0000000 / 0x400000**。以 dtb 为准。
- `no-map` 必须有：这块内存不能被内核线性映射，否则 cache 别名会让 ramoops 内容随机损坏。
- `unbuffered`：真机也带，保证 `console` 段在 panic 路径上立即落盘（不走 cache flush 的时机依赖）。

反编译验证：`/tmp/dandelion.dts:1749-1757`。

### 1.6 `&uart0`

```dts
&uart0 { status = "okay"; };
```

- 节点本体在 【dtsi】:850-861：`compatible = "mediatek,mt6765-uart", "mediatek,mt6577-uart"`、`reg = <0 0x11002000 0 0x400>`、`interrupts = <GIC_SPI 91 IRQ_TYPE_LEVEL_LOW>`、`clocks = <&infracfg CLK_IFR_UART0>, <&infracfg CLK_IFR_AP_DMA>`、`dmas = <&apdma 0>, <&apdma 1>`。
- 驱动侧：`8250_mtk.c` 的 of_match **只有** `mediatek,mt6577-uart`（`8250_mtk.c:647`），靠 compatible 列表回退命中。IRQ 91 / LEVEL_LOW 与真机 【stock】:2676 `<0x00 0x5b 0x08>` 完全一致（`0x5b`=91，`0x08`=`IRQ_TYPE_LEVEL_LOW`）。
- **故意不写 `pinctrl-0`**：真机 dtb 里没有 uart0 的 pinmux 组（全文只有 `aliases/uart0` 一处出现，【stock】:4639），说明功能复用是 preloader 做的；原厂 4.19 的 `cust_mt6765_msdc.dtsi` 也只给 drive-strength、不给 pinmux。既然同一个 bootloader 在刷机前已经把这台机器的 UART0 焊盘复用好，我们**多写一个猜的 mux 只会把它写坏**。
  - 【nokia】:419-424 是有 `uart0_pins`（GPIO95 URXD0 / GPIO96 UTXD0）的，但那是 Nokia 的板子；见 §5 的推测清单。
- `dmas` 保留：8250_mtk 会尝试用 DMA，`apdma` 节点在 【dtsi】:823 是启用的。若 DMA 出问题，8250_mtk 会退回 PIO（`dma-names` 缺失/请求失败不是致命错误）。

### 1.7 `&watchdog { #reset-cells = <1>; }`

- 【dtsi】:654-659 的节点**名字叫 `reset-controller@10007000`**，`mtk_wdt.c` 也确实注册了 `reset_controller_dev`，但 **dtsi 忘了写 `#reset-cells`**。少了它，任何 `resets = <&watchdog N>` 都无法解析，dtc 会报：

  ```
  Warning (resets_property): /soc/pwrap@1000d000: Missing property '#reset-cells'
  in node /soc/reset-controller@10007000 or bad phandle
  ```

- 因为不能改 dtsi，就在板级文件里补上。这不是 hack：节点本来就是 TOPRGU 复位控制器，`mtk_wdt.c:553` 有 `mediatek,mt6765-wdt` 的 of_match，`mt6765_data.toprgu_sw_rst_num = MT6765_TOPRGU_RST_NUM`（=11，见 `mt6765-resets.h:83`）。
- 反编译验证：`#reset-cells = <0x01>; phandle = <0x1d>`（`/tmp/dandelion.dts:645-651`）。

### 1.8 `&pwrap` —— 本文件里唯一"为了绕驱动缺陷而写"的地方

```dts
&pwrap {
	status = "okay";
	resets = <&watchdog 0>;
	reset-names = "pwrap";
};
```

节点本体在 【dtsi】:667-676，`mt6357.dtsi:9` 通过 `&pwrap { mt6357_pmic: pmic {...} }` 把 PMIC 挂上去。

**为什么必须有 `resets`**（这是一条会 100% 让首启失败的路径）：

1. `mtk-pmic-wrap.c:2280-2290` 的 `pwrap_mt6765.caps = PWRAP_CAP_RESET | PWRAP_CAP_DCM`（第 2287 行）。
2. `pwrap_probe()` 因此会走 `mtk-pmic-wrap.c:2498`：`wrp->rstc = devm_reset_control_get(wrp->dev, "pwrap");` —— **非 optional** 版本（`reset.h` 里 `devm_reset_control_get()` → `devm_reset_control_get_exclusive()` → `__devm_reset_control_get(..., optional=false, ...)`，`reset.h:564`、`:831-834`）。
3. `drivers/reset/core.c:1009-1016`：
   ```c
   if (id) {
       index = of_property_match_string(node, "reset-names", id);
       if (index < 0)
           return optional ? NULL : ERR_PTR(-ENOENT);
   }
   ```
   节点没有 `reset-names` → 返回 `-ENOENT`。
4. `pwrap_probe()` 于是 `return ret;` → **pwrap 永远不 probe**。
5. 没有 pwrap → `mt6397-core.c:322` 拿不到父节点 regmap（`-ENODEV`）→ **MT6357 的 regulator 一个都不注册**。
6. `mmc0` 的 `vmmc-supply = <&mt6357_vemc_reg>` 解析失败 → mtk-sd 拿不到 vmmc → **eMMC 不上电，rootfs 不存在**。

而 **MT6765 硬件上根本没有 PMIC-WRAP 复位线**：`mt6765-resets.h` 的 TOPRGU 段（第 71-83 行）只有 MM/MFG/VENC/VDEC/IMG/MD/CONN/CONN_MCU/C2K/AUDIO/CAMSYS 这些模块复位，没有 PMIC_WRAP；infracfg 在 6.12 里也**没有**注册 reset controller（`clk-mt6765.c` 只有 clock，没有 `mtk_clk_rst_desc`）。所以正确的修法不在 DT 里。

**为什么这个绕行是安全的**：`wrp->rstc` 全文只有两处使用 —— `mtk-pmic-wrap.c:2058-2061`：

```c
static int pwrap_init(struct pmic_wrapper *wrp)
{
	if (wrp->rstc)
		reset_control_reset(wrp->rstc);
```

而 `pwrap_init()` 只在 `!pwrap_readl(wrp, PWRAP_INIT_DONE2)` 时调用（`mtk-pmic-wrap.c:2529-2536`）。这台手机的 LK 已经把 pwrap 初始化过了（否则 Android 起不来），`PWRAP_INIT_DONE2` 是置位的，`pwrap_init()` 整个跳过 → `reset_control_reset()` **永远不会执行**，那个 `<&watchdog 0>` 句柄纯粹是为了让 `devm_reset_control_get()` 不返回错误而存在。

> **推荐的最终修法（一行，比本绕行干净）**：`mtk-pmic-wrap.c:2498` 改成
> `wrp->rstc = devm_reset_control_get_optional(wrp->dev, "pwrap");`
> 然后在 `dandelion.dts` 里删掉 `resets`/`reset-names` 两行。这属于驱动改动，超出本次"DTS 任务"的范围，所以没有直接改树，而是记录在此。

**为什么没有加第三个 `ulposc` 时钟**（lead 提到真机是 `"spi","wrap","ulposc"` 三个）：

- 6.12 的 pwrap 用 `devm_clk_bulk_get_all_enable()`（`mtk-pmic-wrap.c:2521`）——**它会把 DT 里 `clocks` 列出的每一个都取出来并 enable，任何一个解析失败整体 probe 就失败**。
- `clk-mt6765.c` 里 ULPOSC 只作为 **topckgen** 的分频/选择器存在（`CLK_TOP_ULPOSC1` 等，`clk-mt6765.c:130-135`、`:461`），**apmixed 的 gate 表里没有 `CLK_APMIXED_ULPOSC1`**（apmixed 只有 SSUSB26M/APPLL26M/MIPIC0_26M/MIPIC1_26M/MEMPLL26M/CLKSQ_LVPLL_26M/MIPID0_26M 这些 26 MHz gate）。
- 如果照抄 `<&topckgen CLK_TOP_PWRAP_ULPOSC_SEL>` 或 `<&apmixed CLK_APMIXED_ULPOSC1>`，**要么 id 不存在、要么 provider 无法解析，`clk_bulk_get_all_enable()` 直接失败 → pwrap probe 失败 → 又回到 §1.8 的死局**。
- 而且 mainline 的 `pwrap_mt6765.init_soc_specific = NULL`、`init_reg_clock = pwrap_common_init_reg_clock`（`mtk-pmic-wrap.c:1733-1762`，MT6765 走 `default: break;`）——**驱动根本不使用 ulposc**。第三个时钟是 vendor 驱动的需求，不是硬件的需求。
- 结论：**保持 2 个时钟**（与 【dtsi】:672-675、以及 mainline `mt6765.dtsi` 一致）。这条是对 lead 建议的**有意不采纳**，理由如上。

### 1.9 `&mt6357_pmic` —— 没有 IRQ 就整个 PMIC 都不 probe

```dts
&mt6357_pmic {
	interrupt-controller;
	interrupt-parent = <&pio>;
	interrupts = <144 IRQ_TYPE_LEVEL_HIGH>;
	#interrupt-cells = <2>;
};
```

`mt6357.dtsi`（【pmic】:10-18）只给了 `compatible = "mediatek,mt6357"`、`adc`、`regulators`，**完全没有 interrupt 属性**。而 6.12 的 MFD 核心是硬要求的：

```c
/* drivers/mfd/mt6397-core.c:340-342 */
pmic->irq = platform_get_irq(pdev, 0);
if (pmic->irq <= 0)
	return pmic->irq;          /* ← 没有 IRQ 就整个 PMIC probe 失败 */
...
ret = pmic_core->irq_init(pmic);   /* mt6358_irq_init()，:344 */
```

数值来源：真机 【stock】:1103-1110 的 `main_pmic`：

```dts
interrupt-parent = <0x1f>;              /* pio */
interrupts = <0x90 0x04 0x90 0x00>;     /* 0x90 = 144 (GPIO144), 0x04 = LEVEL_HIGH */
```

`0x90` = 144，`0x04` = `IRQ_TYPE_LEVEL_HIGH`。与 【nokia】:261-266 的写法一致（`<144 IRQ_TYPE_LEVEL_HIGH>`），两处独立来源互相印证。

`#interrupt-cells = <2>`：MT6357 的子中断（RTC/keys 等）通过 `mt6358-irq.c` 的 irq domain 展开，`mt6397-core.c:51-54、90-94` 用 `DEFINE_RES_IRQ(MT6357_IRQ_RTC)`、`DEFINE_RES_IRQ_NAMED(MT6357_IRQ_PWRKEY, "powerkey")` 这些**平台 IRQ 索引**，必须有 `#interrupt-cells = <2>` 的父域才能解析。

反编译验证：`interrupt-parent = <0x16>`（= pio）、`interrupts = <0x90 0x04>`、`#interrupt-cells = <0x02>`（`/tmp/dandelion.dts:671-676`）。

### 1.10 `&mmc0` —— eMMC

```dts
&mmc0 {
	status = "okay";
	pinctrl-names = "default", "state_uhs";
	pinctrl-0 = <&mmc0_pins_default>;
	pinctrl-1 = <&mmc0_pins_uhs>;

	bus-width = <8>;
	max-frequency = <200000000>;
	non-removable;
	no-sd;
	no-sdio;
	cap-mmc-highspeed;
	mmc-ddr-1_8v;
	mmc-hs200-1_8v;

	vmmc-supply = <&mt6357_vemc_reg>;
	vqmmc-supply = <&mt6357_vio18_reg>;
};
```

节点本体在 【dtsi】:1151-1163，**已含两段 reg**（`0x11230000` + `0x11cd0000`）。这一点很关键，见下面第 2 条。

**逐项来源**：

| 属性 | 值 | 来源 |
|---|---|---|
| `bus-width` | 8 | 【stock】:3040 `bus-width = <0x08>`；【v4.19】:19 |
| `max-frequency` | 200000000 | 【stock】:3041 `max-frequency = <0xbebc200>`（=200 MHz）；【v4.19】:20 |
| `cap-mmc-highspeed` | — | 【stock】:3042；【v4.19】:21 |
| `mmc-ddr-1_8v` | — | 【stock】:3043；【v4.19】:22 |
| `mmc-hs200-1_8v` | — | 【stock】:3044；【v4.19】:23 |
| `no-sd` / `no-sdio` | — | 【stock】:3046-3047；【v4.19】:25-26 |
| `non-removable` | — | 【stock】:3048；【v4.19】:27 |
| `vmmc-supply` | `mt6357_vemc_reg` | 【v4.19】:37 `vmmc-supply = <&mt_pmic_vemc_ldo_reg>`（vendor 名字）→ mainline 对应 `mt6357.dtsi:221` 的 `mt6357_vemc_reg`（`regulator-name = "vemc"`） |
| `vqmmc-supply` | `mt6357_vio18_reg` | **推测**：真机 dtb 只给了 `vmmc`，但 HS200/DDR 要求 IO 1.8 V，`mt6357_vio18_reg`（`mt6357.dtsi:192`，`ldo-vio18`）是 MT6357 上唯一的固定 1.8 V LDO。与 【nokia】:281-282 完全一致 |
| `pinctrl-names` | `"default", "state_uhs"` | 名字是**驱动契约**：`mtk-sd.c:2835` `pinctrl_lookup_state(host->pinctrl, "default")`、`:2841` `pinctrl_lookup_state(host->pinctrl, "state_uhs")`，后者**缺失会直接 return error** |

**关于两段 reg（必须注意，别"优化"掉）**：

`mtk-sd.c:511-527` 的 `mt6765_compat` 注释写得很直白：

```c
	/*
	 * Its pad delays, and the data strobe's with them, live in the top
	 * block. 6.12 maps that block from the second "reg" entry and uses it
	 * whenever it is present, so no explicit needs_top_base flag is needed.
	 */
	.pad_tune_reg = MSDC_PAD_TUNE0,
```

第二段 `<0 0x11cd0000 0 0x1000>` 对应真机里独立的 `msdc0_top@11cd0000`（【stock】:3114-3118，`compatible = "mediatek,msdc0_top"`）。删掉第二段 → pad 延时寄存器映射不到 → HS200/HS400 tuning 失败。

**为什么先不开 HS400**：真机支持（【stock】:3045 `mmc-hs400-1_8v`），但 HS400 需要 `hs400-ds-delay`（`mtk-sd.c:2685` 读它），而这个值是**每块板 layout 决定、必须实测**的。抄 【nokia】:284 的 `0x12814` 等于赌一颗不同板子的走线。HS200 @200 MHz 已经比 921600 串口快三个数量级，首启够用；HS400 放到第二阶段，用 `hs400-ds-delay` 扫参。`mt6765_compat` 里 `.hs400_tune = false`、`.data_tune = false` 也说明这颗 SoC 的 tuning 交给 pad_tune 硬件做，不是软件扫。

### 1.11 `&pio` 里的 MSDC0 pinmux —— 全文件最需要判断的地方

```dts
pins-cmd-dat {
	pinmux = <PINMUX_GPIO122__FUNC_AUX1_MSDC0_CMD>,
		 <PINMUX_GPIO123__FUNC_MSDC0_DAT0>,
		 <PINMUX_GPIO128__FUNC_MSDC0_DAT1>,
		 <PINMUX_GPIO125__FUNC_MSDC0_DAT2>,
		 <PINMUX_GPIO132__FUNC_AUX1_MSDC0_DAT3>,
		 <PINMUX_GPIO126__FUNC_MSDC0_DAT4>,
		 <PINMUX_GPIO129__FUNC_MSDC0_DAT5>,
		 <PINMUX_GPIO127__FUNC_MSDC0_DAT6>,
		 <PINMUX_GPIO130__FUNC_AUX1_MSDC0_DAT7>;
	...
};
pins-clk { pinmux = <PINMUX_GPIO124__FUNC_AUX1_MSDC0_CLK>; };
pins-ds  { pinmux = <PINMUX_GPIO131__FUNC_AUX1_MSDC0_DSL>; };
pins-rst { pinmux = <PINMUX_GPIO133__FUNC_AUX1_MSDC0_RSTB>; };
```

**为什么必须自己写**：

- 真机 dtb 的 `msdc0@default / @hs400 / @hs200 / @register_default`（【stock】:770-846）**只有 `drive-strength`，一个 `pinmux` 都没有**。
- 原厂 4.19 的 `msdc0_pins_default` 等组（【v4.19】:91-149）同样**只有 drive-strength**。
- 即 vendor 内核完全依赖 **preloader** 把 GPIO122-133 复用成 MSDC0。这正是 `NOTES.anvil.md` 坑 #1 的原话："**do not rely on preloader pin state**"。
- 主线内核没有 preloader 的这层保证（我们换了 kernel，但 bootloader 还在；即便如此，把功能复用写进 DT 才是可移植的写法），所以必须显式给出。

**怎么确定是"全部 func 1"**：

`mt6765-pinfunc.h` 里 GPIO122-133 每个焊盘都有多个编号，且 **func 1 的名字在部分焊盘上是 `AUX1_*` 别名、在其余焊盘上是普通 `MSDC0_*`**：

| GPIO | func1 名字 | 承担的 MSDC0 信号 |
|---|---|---|
| 122 | `AUX1_MSDC0_CMD` | CMD |
| 123 | `MSDC0_DAT0` | DAT0 |
| 124 | `AUX1_MSDC0_CLK` | CLK |
| 125 | `MSDC0_DAT2` | DAT2 |
| 126 | `MSDC0_DAT4` | DAT4 |
| 127 | `MSDC0_DAT6` | DAT6 |
| 128 | `MSDC0_DAT1` | DAT1 |
| 129 | `MSDC0_DAT5` | DAT5 |
| 130 | `AUX1_MSDC0_DAT7` | DAT7 |
| 131 | `AUX1_MSDC0_DSL` | DSL |
| 132 | `AUX1_MSDC0_DAT3` | DAT3 |
| 133 | `AUX1_MSDC0_RSTB` | RSTB |

（`mediatek,mt6765-pinfunc.h:601-610、777-823`）

真机 dws 里 gpio122-133 的 `def_mode` **全是 1** → 就是上表。这个结论还有一条独立证据：`refs/anvil/cust_mt6765_msdc.dtsi:45-107` 里那块**已证明能起机**的板子，`aux1` 组恰好只写了 132/130/122/124/131/133 这 6 个（有 AUX1 别名的那些），其余 DAT 用普通名 —— 与我们完全同构。

> **不要**把这里改成"全部 AUX1"或"全部普通名"：前者对 123/125-129 无定义（编译失败），后者会把 CMD/CLK/DAT3/DAT7 复用到错误的焊盘上（能编译，但 eMMC 认不到卡，表现为 `mmc0: Timeout waiting for hardware interrupt`）。
>
> 顺带记录：**【nokia】:331-393 用的是另一套（AUX2 混合）路由** —— 它把 DAT0 放 GPIO129 func2、DAT1 放 127 func2、CLK 放 124 **AUX2**。这跟真机 dws 不一致，说明 MT6762G 与 Nokia 那块 MT6762 的封装/走线不同，**不能照抄 nokia 模板的 pinmux**。这是本次最容易踩的坑之一。

反编译验证（`/tmp/dandelion.dts:507-556`）：12 根线全部 `0x?01`（= `(pin<<8)|1`），即 func 1；bias 值 `0x65`=101=`MTK_PUPD_SET_R1R0_01`、`0x66`=102=`MTK_PUPD_SET_R1R0_10`（`mt65xx.h:15`）。

**drive-strength 的来源**：默认组 3、uhs 组 dat/clk/ds 4（【stock】:770-841 与 【v4.19】:91-143 一致）。`pins_ds`（DSL，GPIO131）只放在 uhs 组 —— 与 【nokia】:382-386 同构；HS200 用不到 DSL，但复用到它无害。

---

## 2. 反编译验证结果（`dtc -I dtb -O dts`）

DTC 1.7.0，输出 1759 行。逐项确认：

| 检查项 | 结果 |
|---|---|
| memory | `reg = <0x00 0x40000000 0x01 0x80000000>` → 6 GiB，末地址 0x1C0000000 ✅ |
| chosen | `stdout-path = "serial0:921600n8"`；bootargs 含 `earlycon=mtk8250,mmio32,0x11002000` ✅ |
| ramoops | `0xb0000000` / `0x400000`，三段 size 齐全 ✅ |
| uart0 | `serial@11002000`，`interrupts = <0x00 0x5b 0x08>`，`status = "okay"` ✅ |
| mmc0 | `mmc@11230000`，双 reg，`interrupts = <0x00 0x4f 0x08>`，bus-width 8，0xbebc200，两个 supply ✅ |
| pwrap | `status = "okay"`，`resets = <0x1d 0x00>`，`reset-names = "pwrap"` ✅ |
| mt6357 | `pmic` 节点在，`interrupt-parent = <0x16>`(pio)、`interrupts = <0x90 0x04>`、`#interrupt-cells = <0x02>`，7 个 regulator 子节点齐全 ✅ |
| watchdog | `#reset-cells = <0x01>`，`phandle = <0x1d>` ✅ |
| pinmux | 12 根线，全 func 1 ✅ |

反编译时还冒出 3 条 warning，**全部来自 `mt6765.dtsi` 本体，与本次改动无关**（`efuse@08000000`、`interrupt-controller@0c000000` 的 unit address 前导零，以及 `camsv@1a050000/ports` 的单子节点 graph）。dtsi 不可修改，故不处理。

---

## 3. 三个会直接让首启失败的发现（按严重程度）

### 3.1 `pwrap` 的 reset 依赖（已绕行，风险最高）

见 §1.8。一句话：`PWRAP_CAP_RESET` + 非 optional `devm_reset_control_get()` + dtsi 无 `reset-names` = **PMIC 不 probe = eMMC 无电**。DTS 里用 `<&watchdog 0>` 顶住，正确修法是驱动改 `_optional`。

### 3.2 `memory` 的 cell 截断（已修）

见 §1.4。任务书给的 4-cell 写法会让 6 GiB 变 2 GiB，而且**不产生任何 panic**，只是内存少了 4 GB。

### 3.3 eMMC pinmux 必须自写，且 AUX1/AUX2 不能混（已按 dws 写）

见 §1.11。vendor 树靠 preloader，nokia 模板用的是另一套路由。

---

## 4. 推测项（诚实清单）

标注 ★ 的都不是从任何 DTS 直接读到的，而是推断：

1. ★ **`vqmmc-supply = <&mt6357_vio18_reg>`**：真机 dtb 只有 `vmmc`。推断依据是 HS200 要求 IO 1.8 V + `mt6357_vio18_reg` 是唯一的固定 1.8 V LDO + 【nokia】:282 同样这么写。
2. ★ **UART0 不配 pinmux**：依据是"真机 dtb 和原厂 4.19 都没有 uart pinmux 组"这条**否定证据**。若实测 console 无输出，第一个要查的就是 preloader 是否真的把 GPIO95/96 复用成 URXD0/UTXD0（【nokia】:419-424 给的是这对焊盘，`mt6765-pinfunc.h:601-610` 里也是这两个 pin 才有 URXD0/UTXD0 定义）。
3. ★ **`resets = <&watchdog 0>` 不会真的触发复位**：依据是 `pwrap_init()` 在 `PWRAP_INIT_DONE2` 置位时被跳过。若某块板子的 bootloader 没初始化 pwrap，这个句柄会往 TOPRGU 的 SW_RST 写 `BIT(0)`（id 0 在 `mt6765-resets.h` 里未定义，大概率无效果，但这是未验证的）。
4. ★ **6 GiB 平铺一条 range 是安全的**：真机 `/proc/iomem` 显示大量空洞（modem/TEE/SCP/显示）。内核只会用我们声明的范围，空洞必须靠 `reserved-memory` 或固件保护。我们只声明了 ramoops 一块，**其余空洞没有任何 DT 层面的保护**。
5. ★ **驱动侧兼容性判断**（不是 DT 值，但决定 DT 是否有效）：`mediatek,mt6765-mmc` 在 `mtk-sd.c:647` 有 `mt6765_compat`；`mediatek,mt6765-wdt` 在 `mtk_wdt.c:553`；`mediatek,mt6765-power-controller` 在 `drivers/pmdomain/mediatek/mtk-pm-domains.c:622-624`（注意：不在 `drivers/soc/`，这个树里 scpsys 已迁到 pmdomain 子系统）。

---

## 5. 刻意**没有**加的节点

| 节点 | 状态 | 为什么不加 |
|---|---|---|
| `i2c0`–`i2c6` | 保持 【dtsi】 默认 `disabled` | 任务允许 disabled。更要紧的是**我们没有这台机器的 i2c pinmux**（vendor dtb 里 i2c 也没有 pinmux 组，同样靠 preloader）。写成 okay 只会让 7 条总线上出现 7 个永远 timeout 的设备，probe 阶段白等。第二阶段接 bq2560x（i2c5 0x6B）、AF6133E（i2c1 0x0C）时再逐个打开 |
| `mmc1`（SD 卡） | 不写 | 首启不需要。写错 `cd-gpios` 反而可能让 mmc 子系统在 card detect 上挂住 |
| `&scpsys` / `spm` | 保持 【dtsi】 默认启用 | 节点已由 dtsi 给出（`clock-controller@10006000` + `power-controller`），`mtk-pm-domains` 会自己 probe。**没有**额外属性需要板级补充：`access-controllers = <&infracfg>` 已在 dtsi 里。刻意不加 `mediatek,infracfg` 之类的 vendor 属性 |
| 显示链（`dsi`/`dsi_phy`/`mmsys`/`ovl0`…/`pwm0`/背光） | 全部保持 disabled | G1 只要求起机。DSI + 面板 + 背光是最容易在 probe 阶段挂死的一整条链（NOTES 坑 #14 记录过显示 CRTC 注册失败导致 composer 崩溃循环） |
| 触摸（Novatek NVT） | 不写 | 需要 i2c/spi pinmux + 中断线（GPIO0），且 vendor 驱动 `nvt_tpd` 不在 6.12 树内 |
| 充电（BQ2560x @ i2c5 0x6B） | 不写 | 同上；而且 `NOTES.anvil.md` 坑 #2 明确警告过 PMIC 充电子块"看起来全对但不走电流"。首启不需要充电器 |
| 指纹（goodix @ spi0） | 不写 | spi0 需要 pinmux；无指纹不影响起机 |
| 摄像头 / ISP / CAMSYS | 不写 | 本机就一个 ToF（VL53L4CD），无相机模组 |
| `usb2` / `u2phy` | 不写 | 首启不靠 USB（没 adb、没 fastboot gadget 需求）；`u2phy` 的 `#phy-cells` 在 dtsi 里已完整，第二阶段加 |
| `keypad` / `gpio-keys` | 不写 | 音量/电源键走 PMIC 的 `mt6357-keys`（`mt6397-core.c:90-94` 已经在 MFD cell 里），不需要 `gpio-keys` |
| `auxadc` / `thermal-zones` | 保持 dtsi 默认 | `auxadc` 在 dtsi 里是 disabled，但它不是起机必需；`thermal-zones` 由 dtsi 定义，不影响起机。开 thermal 反而引入 cooling device 绑定的额外失败点 |
| `rng` | 保持 dtsi 默认 | `mediatek,mt6765-rng` 不在 6.12 树内（dtsi 注释也写了 "The TRNG is the secure world's"），留着无害 |
| 【nokia】:55-73 的 bootloader 怪癖节点（`scp@10500000`、`gpio@10005000` 假 phandle、`__symbols__ { gpio = ...; }`） | **不加** | 那三条是 Nokia 自己的 LK 补丁所依赖的（"required by stock bootloader"）。小米的 LK 是另一套 fixup，照抄反而可能让 LK 的 DT patch 走到没预期的分支。`reserved-memory` 本身我们有（ramoops 需要），但不是为了 LK |
| `assigned-clocks` / `assigned-clock-parents`（`refs/anvil` 的 `mt6765.dts:3523-3526` 有） | 不加 | 想把 `msdc50_0_sel` 钉到 MSDCPLL。但 `of_clk_set_defaults()` 失败会让 **probe 失败**（不是 warn），而我们无法验证这几个 clock id 在 `clk-mt6765.c` 里的注册形态。首启取默认父即可；若 eMMC 速率异常再作为独立改动加 |

---

## 6. 与原厂 DTS 的行号对照（可复核）

| dandelion.dts 中的值 | 来源文件 | 行号 |
|---|---|---|
| ramoops 地址/大小/三段 size | 【stock】 | 535-545 |
| memory 基址 0x40000000 | 【stock】 | 525-526 |
| uart0 物理地址 0x11002000 | 【stock】 | 2673-2682 |
| uart0 IRQ 91 / LEVEL_LOW | 【stock】 | 2676 |
| pwrap 地址/IRQ 179/LEVEL_HIGH | 【stock】 | 1094-1101 |
| PMIC IRQ = GPIO144 / LEVEL_HIGH | 【stock】 | 1103-1110 |
| eMMC bus-width 8 / 200 MHz / caps | 【stock】 | 3034-3060 |
| msdc0_top @0x11cd0000 | 【stock】 | 3114-3118 |
| msdc0 drive-strength 各档 | 【stock】 | 770-846 |
| `vmmc-supply`（vemc） | 【v4.19】 | 37 |
| eMMC bus-width / max-frequency / caps | 【v4.19】 | 19-27 |
| msdc0 pinctrl 组划分（default/hs400/hs200） | 【v4.19】 | 91-149 |
| `uart0` 无 pinmux 组（否定证据） | 【stock】 | 全文仅 4639 一处别名 |
| MSDC0 焊盘 → 信号映射 | 真机 dws（lead 提供）+ `mediatek,mt6765-pinfunc.h` | 601-610、777-823 |
| `vqmmc` = vio18 | 【nokia】（≠原厂，见 §4） | 281-282 |
| PMIC interrupt 写法 | 【nokia】 | 261-266 |
| MSDC0 func1 混合命名同构证据 | `refs/anvil/cust_mt6765_msdc.dtsi` | 45-107 |

---

## 7. 驱动侧必须同时满足的 Kconfig（给做内核配置的人）

DTS 只能描述硬件；下面这些没开，节点写了也不会 probe：

```
CONFIG_SERIAL_8250=y
CONFIG_SERIAL_8250_CONSOLE=y
CONFIG_SERIAL_8250_MT6577=y          # 8250_mtk
CONFIG_MTK_PMIC_WRAP=y               # pwrap
CONFIG_MFD_MT6397=y                  # mt6357 core（mt6397-core.c）
CONFIG_REGULATOR_MT6357=y
CONFIG_MMC=y                         # + CONFIG_MMC_MTK（mtk-sd）
CONFIG_PINCTRL_MT6765=y
CONFIG_COMMON_CLK_MT6765=y
CONFIG_COMMON_CLK_MT6765_MMSYS=n     # 见 NOTES 坑 #15：双注册会坏显示
CONFIG_MTK_PM_DOMAINS=y              # 或 CONFIG_MTK_SCPSYS
CONFIG_MTK_WDT=y
CONFIG_ARM_ARCH_TIMER=y
CONFIG_ARM_PSCI_FW=y
CONFIG_PSTORE=y
CONFIG_PSTORE_RAM=y                  # ramoops
```

---

## 8. 首启最可能失败的 3 个原因

1. **`pwrap` 的 reset 绕行不成立**（§1.8）。这是全文件唯一"为了绕驱动缺陷而写"的地方。两种坏情况：(a) 内核编译时 `CONFIG_MTK_PMIC_WRAP` 没开或 probe 顺序异常 → PMIC 不注册 → `mmc0` 拿不到 `vmmc`；(b) 若这块板子的 bootloader 没初始化 pwrap（`PWRAP_INIT_DONE2`=0），`pwrap_init()` 会执行，`reset_control_reset(<&watchdog 0>)` 会往 TOPRGU 写一位未定义的 SW_RST。**症状**：串口停在 `mtk-sd` 之前，`dmesg | grep pwrap` 什么都没有（因为是 `dev_dbg`，必须 `loglevel=8` 才看得到 `cannot get pwrap reset: -2`）。

2. **eMMC pinmux 的 AUX1/func1 判断**（§1.11）。依据是 dws 的 `def_mode=1` + anvil 参考板的同构写法，逻辑上是自洽的；但 MT6762G 的封装如果实际是 Nokia 那种 AUX2 混合路由，8 根 DAT 会整组错位。**症状**：`mmc0: Timeout waiting for hardware interrupt` 或 `mmc0: error -110 whilst initialising MMC card`，且卡完全不认。这是最容易"看起来对但错"的一项。

3. **6 GiB 平铺 range 里的空洞没有 DT 保护**（§1.4 / §4.4）。真机 `/proc/iomem` 显示 0x40000000–0x1C0000000 之间有十几段空洞（modem/TEE/SCP/显示 carve-out）。我们声明的是一条 6 GiB 的连续 range，只在 DT 里保留了 ramoops 一块。如果 bootloader 不像对待它自己的 DTB 那样把这些空洞补进 `reserved-memory`，内核会在早期把 page 分配到 modem 的 DRAM 上。**症状**：`Unable to handle kernel paging request at virtual address ...` 出现在 `mem_init` 之后、`Freeing unused kernel memory` 之前，或者更隐蔽的随机 slab 损坏（NOTES 坑 #22 那种）。

> 附注：这三条的共同点是**都表现为"串口有输出、然后突然静默"**，所以 ramoops 必须先生效（§1.5），否则排查会非常痛苦。

---

## 9. 下一步建议（按投入产出排序）

1. 上电实测：先看串口有没有 `Booting Linux on physical CPU 0x0` 和 `Memory: ... available`（验证 §1.4 的 6 GiB）。
2. 若 `pwrap` 起不来：先按 §1.8 的推荐改驱动为 `_optional`，删掉 DTS 里的 `resets`/`reset-names`。
3. 若 eMMC 不认：先试 `refs/anvil` 的 AUX1 组（132/130/122/124/131/133 用 AUX1，其余同上），再试 nokia 的 AUX2 混合组，三选一靠 `dmesg` 的 `-110` 判定。
4. eMMC 通了之后再谈：`i2c5`+bq2560x、`i2c1`+AF6133E、`spi0`+goodix、DSI+面板（720×1600, 4-lane, DSI0 @0x14014000）、`usb2` + UDC（adb）。
5. HS400 需要扫 `hs400-ds-delay`，别抄 Nokia 的 `0x12814`。
