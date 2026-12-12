# Redmi 9A (dandelion / MT6762G) 板级硬件事实清单

取证源：`/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek/`（只读分析）。行号均指该目录下文件。

**前提（影响全部结论）**：`dandelion.dts` 只有 58 行，是 `/plugin/` **overlay**（`custom_common.dtsi:20-21`），叠加在 `mt6765.dts` 之上；它 include 了 `custom_common.dtsi`、`touchscreen.dtsi` 与 `<dandelion/cust.dtsi>`（`dandelion.dts:15-17`），但**树中不存在 `dandelion/cust.dtsi`**（`find` 无命中）。因此传感器地址、keypad 键值表、摄像头等板级节点无法取证，下文标「未找到」。

## 一览

| # | 项目 | 事实 | 证据 |
|---|---|---|---|
| 1 | DRAM | base `0x40000000`，size 仅占位 `0x20000000`，真实值由 LK 传 | `mt6765.dts:240-243` |
| 2 | eMMC | `msdc@11230000`，SPI 79，8bit，200MHz，HS400-1.8V | `mt6765.dts:1999-2003`、`cust_mt6765_msdc.dtsi:16-43` |
| 3 | 串口 | uart0 `0x11002000`、uart1 `0x11003000`；console=ttyS0@921600 | `mt6765.dts:1612-1631`、`38` |
| 4 | PMIC | MT6357（无 i2c 地址，pmic-wrap 直连）；充电 bq2560x@i2c5 0x6B | `mt6765.dts:604-607`、`custom_common.dtsi:567-597` |
| 5 | 触摸 | **spi3 CS0** 9.6MHz，irq GPIO0，reset GPIO174 | `touchscreen.dtsi:23-53` |
| 6 | 显示 | 720x1600，4-lane DSI0 `0x14014000`，PWM 背光 | `defconfig:141-142`、`mt6765.dts:2429` |
| 7 | USB | `usb20@11200000`（mode 2），无 extcon/usb_role 节点 | `mt6765.dts:1978-1997` |
| 8 | 连接 | consys 内置（非外挂 SDIO），wifi@18000000 | `mt6765.dts:1858-1901` |
| 9 | 其它 | keypad `kp@10010000`；指纹 goodix spi0，reset GPIO172，int GPIO2 | `mt6765.dts:647-651`、`dandelion.dts:20-56` |

## 1. 内存

```
memory { device_type = "memory"; reg = <0 0x40000000 0 0x20000000>; };   /* mt6765.dts:240-243 */
zmc-default { alloc-ranges = <0 0xc0000000 1 0x80000000>; };              /* :254 窗口到 0x1_3FFFFFFF */
```
全树 grep `ddrsize` 无命中，`bootargs` 里也没有 `androidboot.ddrsize` —— 该参数由 LK 追加，内核不解析。vendor 的 2G/3G/4G/6G 差异全部走 LK 的 `memory` 节点改写，**DTS 里没有变体区别**；6GB 的具体 bank 拆分（跨 4GB 边界的第二段）**未找到**，须从本机 `/proc/iomem` 或 LK log 取，不能照抄 `0x20000000`。

## 2. 存储 MSDC0

`mt6765.dts:1999-2003`：`reg = <0 0x11230000 0 0x10000>`、`interrupts = <GIC_SPI 79 IRQ_TYPE_LEVEL_LOW>`。
`cust_mt6765_msdc.dtsi:16-43`（由 `mt6765.dts:3225` include，生效）：

```
index = /bits/ 8 <0>;  clk_src = /bits/ 8 <MSDC0_CLKSRC_400MHZ>;
bus-width = <8>;  max-frequency = <200000000>;
cap-mmc-highspeed;  mmc-ddr-1_8v;  mmc-hs200-1_8v;  mmc-hs400-1_8v;
no-sd;  no-sdio;  non-removable;  bootable;  host_function = /bits/ 8 <MSDC_EMMC>;
pinctl = <&msdc0_pins_default>;  pinctl_hs400 = <&msdc0_pins_hs400>;
pinctl_hs200 = <&msdc0_pins_hs200>;  register_setting = <&msdc0_register_setting_default>;
vmmc-supply = <&mt_pmic_vemc_ldo_reg>;
clocks/clock-names = "msdc0-clock"(CLK_IFR_MSDC0_SRC), "msdc0-hclock"(CLK_IFR_MSDC0), "msdc0-aes-clock"(CLK_IFR_FAES_FDE);
```
pinctrl 组只有 drive-strength（default 3mA；hs200/hs400 的 dat/clk/ds 为 4mA），`msdc0_register_setting_default` 三个采样沿均 `MSDC_SMPL_RISING`（`:145-149`）。相关地址：`msdc0_top@11cd0000`（`:2025`）、`msdc0_pad_macro@11cd0000`（`:2156`，与前者同址）。

**AUX2**：DTS 全树无 `aux2` 字样，MSDC0 引脚未配 pinmux（只有 drive-strength）。`mt6765-pinfunc.h:786-833` 提供 GPIO122-133 的 `AUX1_/AUX2_MSDC0_*` 两套；`dandelion.dws` 中 gpio122-133 全为 `def_mode=1` → 实际是 **AUX1**（CMD122、CLK124、DAT0-7=123/125-130/132、DSL131、RSTB133）。6.12 写 `pinmux = <PINMUX_GPIO122__FUNC_AUX1_MSDC0_CMD>` 这一套。

## 3. 串口

`uart0: serial@11020000`（**label 与 reg 不符**）`reg = <0 0x11002000 0 0x1000>`，`interrupts = <GIC_SPI 91 ...>`，clocks `clk26m` + `CLK_IFR_UART0`，dmas `apdma 0/1`（`mt6765.dts:1612-1622`）；`uart1: serial@11030000` → `0x11003000`，SPI 92（`:1624-1631`）。**pinctrl 组名未找到**（该目录无任何 uart pinmux 定义，引脚由 bootloader 预置）。console 用 ttyS0（=uart0），`921600n1`。

## 4. PMIC / 充电 / 音频检测 / 振动 / RTC

- PMIC：`main_pmic: mt-pmic { compatible = "mediatek,mt_pmic"; interrupt-controller; }`（`mt6765.dts:604-607`）——**没有 reg**，MT6357 经 pmic-wrap 访问，`CONFIG_MTK_PMIC_CHIP_MT6357=y`（`defconfig:109`）；`mt6357.dtsi` 只补充子节点（auxadc、`ldo_vemc`/`ldo_vmch` 等）。
- 充电：`charger@6B`，`compatible = "ti,bq2560x_charger","cx,cx7601_charger"`，`i2c5`（`custom_common.dtsi:567-597`）；`CONFIG_CHARGER_BQ2560X=y`（`defconfig:469`）、`CONFIG_CHARGER_CX7601` 未开（`:470`）、`CONFIG_CHARGER_RT9465` 未开（`:322`）→ 实际 **bq2560x @ 0x6B**。`rt9471.dtsi:14-21` 的 `rt-swchg@53`（0x53）被 `#ifdef CONFIG_CHARGER_RT9471` 包裹（`mt6765.dts:3229`），defconfig 未开 → 不生效。
- 电量计：`mt6357_gauge`（`mt6765.dts:713-717`）+ `gauge_timer`（719）。
- accdet：`&accdet`（`custom_common.dtsi:362-375`，mic-vol 6、三键阈值 `0 80 220 400`），EINT 引脚 **GPIO9**（`:379-385`）；注意 DWS 把 gpio9 命名为 `GPIO_EINT_SAR_SENSOR_PIN`。
- vibrator：`vibrator0` `vib_timer 25 / vib_limit 9 / vib_vol 11`（`custom_common.dtsi:81-86`）。
- rtc：**未找到**（DTS 无 rtc 节点，RTC 在 MT6357 PMIC 驱动内部）。
- 另有 subpmic MT6370：intr GPIO11、typec GPIO41（`custom_common.dtsi:600-608`），与 DWS `eint11=CHR_STAT`、gpio11=`GPIO_EINT_CHG_STAT_PIN` 吻合。

## 5. 触摸屏

```
&spi3 { touch@0 { compatible = "focaltech,fts","novatek,NVT-ts-spi","mediatek,himax_touch";
  spi-max-frequency = <9600000>; status = "okay";
  interrupt-parent = <&pio>; interrupts = <13 0x02>;                    /* :40-41 */
  focaltech,reset-gpio = <&pio 174 0x01>; focaltech,irq-gpio = <&pio 0 0x02>;
  focaltech,display-coords = <0 0 720 1600>;                            /* :45 */
  novatek,reset-gpio = <&pio 174 0x00>; novatek,irq-gpio = <&pio 0 0x2001>; }; }  /* :23-53 */
```
**中断引脚以 GPIO0 为准**（不是 13）：`ctp_pins_eint_as_int = PINMUX_GPIO0__FUNC_GPIO0`（`custom_common.dtsi:270-276`）+ 两个驱动的 `irq-gpio` 都写 GPIO0 + `dandelion.dws` `eint0 = TOUCH`、`gpio0 varName=GPIO_CTP_EINT_PIN`。`interrupts = <13 0x02>` 与三方证据冲突，且 DWS 中 gpio13 是 `def_mode=3` 的非 GPIO 功能 —— 6.12 应写 GPIO0。reset = **GPIO174**（`custom_common.dtsi:291-303`，DWS 名 `GPIO_CTP_RST_PIN`）。CS = GPIO22（`PINMUX_GPIO22__FUNC_SPI3_CSB`，`:314-319`）。供电无独立 regulator（**未找到**），面板偏压走 GPIO168/173 + `tps65132@3E`（i2c6，`custom_common.dtsi:229-232`）。控制器判定为 **Novatek NT36525B 系列**（MP criteria 5934/593A/593F，`touchscreen.dtsi:69/440/811`）。注意 `&touch` 里 `tpd-resolution = <1080 1920>`（`custom_common.dtsi:243`）是错的残留值。

## 6. 显示

`chosen`（`custom_common.dtsi:28-35`）：`atag,videolfb-lcmname = "hx83012d_vdo_hdp_boe_tongxingda"`、`fb_base_l = 0x5e605000`、`vramSize = 0x017bb000`、`fps = 6000`。分辨率不在这里，而在 `defconfig:141-142` 的 `CONFIG_LCM_WIDTH="720"` / `CONFIG_LCM_HEIGHT="1600"`；面板驱动同为 720x1600（`hx83102d_vdo_hdp_boe_xinli.c:89-90`、`nt36525b_vdo_hdp_boe_dijing.c:89-90`），`params->dsi.LANE_NUM = LCM_FOUR_LANE`（各 `:374/:280`）。DSI0 `dsi0@14014000`（`mt6765.dts:2429`）、`mipi_tx0@11c80000`（`:2146`）、`disp_pwm@1100e000`（`:1903`）。背光 = **PWM**（led `compatible="mediatek,lcd-backlight"`，`pwm_config = <0 3 0 0 0>`，`custom_common.dtsi:76-79`）+ 使能脚 GPIO154（DWS `GPIO_LCD_BL_EN`）。lcm 复位 GPIO45（DWS `GPIO_LCM_RST`）。**lcm 初始化序列长度：DTS 中无 lcm 节点，序列在驱动 .c 内（未找到 DTS 侧序列）**。候选面板只有 hx83102d 与 nt36525b 两组，`hx83012d` 这个名字在驱动里不存在（厂商命名不一致），6.12 建议按 nt36525b（touch 为 Novatek）或实测确认。

## 7. USB

```
usb0@11200000 { compatible = "mediatek,mt6765-usb20";
  reg = <0 0x11200000 0 0x10000>, <0 0x11CC0000 0 0x10000>;   /* :1978-1992 */
  interrupts = <GIC_SPI 73 IRQ_TYPE_LEVEL_LOW>; mode = <2>; multipoint = <1>; num_eps = <16>; }
usb_sif@11210000 "mediatek,usb_sif"                            /* :1994-1997 */
otg_iddig "mediatek,usb_iddig_bi_eint"                          /* :653-655 */
```
**无 tphy / musb / extcon / usb_role 节点**（MT6765 用 mtk legacy musb，PHY 在驱动内），OTG 判定靠 `otg_iddig` EINT + `chr_stat` EINT（`:686-688`）；**OTG GPIO 号未找到**（在驱动/缺失的 cust.dtsi）。

## 8. 连接

`consys@18002000`（`mediatek,mt6765-consys`，多段 reg，irq SPI 267/269/270，`clocks = <&scpsys SCP_SYS_CONN>`，`mt6765.dts:1858-1895`）；`wifi@18000000`（`mediatek,wifi`，SPI 268，`:1897-1901`）；保留内存 `consys-reserve 0x400000`、`wifi-reserve 0x300000`（`:278-292`）；gpslna GPIO91（`custom_common.dtsi:327-348`）。`CONFIG_MTK_COMBO_CHIP_CONSYS_6765=y`（`defconfig:177`）→ WiFi/BT 是 **SoC 内置 connsys（MT6765 gen4m 一体）**，非外挂芯片；**SDIO 参数未找到**（`mt6765.dts` 无 sdio 节点，`msdc2/msdc3` 在 `cust_mt6765_msdc.dtsi:82-88` 被 disable）。

## 9. 其它

- keypad：`keypad: kp@10010000 { compatible = "mediatek,kp"; interrupts = <GIC_SPI 180 IRQ_TYPE_EDGE_FALLING>; }`（`mt6765.dts:647-651`）；键值表**未找到**（在缺失的 cust.dtsi）。
- 传感器：`CONFIG_CUSTOM_KERNEL_ACCELEROMETER=y` / `ALSPS=y`，驱动目录只有 `bmi160-i2c`、`lsm6ds3hg`、`mpu6050g` 与 `cm36558`；**DTS 里没有任何传感器节点，i2c 地址未找到**（板级配置在驱动 cust_*.c）。`thermal_message board-sensor = "VIRTUAL-SENSOR"`（`custom_common.dtsi:610-612`）。
- 指纹：**goodix**，`&spi0 { fingerprint@0 { compatible = "goodix,goodix-fp"; reg=<0>; spi-max-frequency = <8000000>; } }`（`dandelion.dts:20-30`），spi0 = `spi@1100a000`（`mt6765.dts:1817-1826`）；reset **GPIO172**（`dandelion.dts:41-56`，注意 DWS 里 gpio172 名为 `GPIO_NFC_RST_PIN`）；中断 **GPIO2**（`fpsensor_fp_eint int-gpios = <&pio 2 0x0>`，`mt6765.dts:676-679`，DWS `eint2=FPSENSOR_FP_EINT`、`gpio2=GPIO_FP_EINT_PIN`）。`CONFIG_FOCALTECH_FINGERPRINT` 未开（`defconfig:467`）。
- bootargs 原文（`mt6765.dts:38-42`，dandelion overlay 未覆盖）：
  `console=tty0 console=ttyS0,921600n1 vmalloc=400M slub_debug=OFZPU page_owner=on swiotlb=noforce androidboot.hardware=mt6765 maxcpus=8 loop.max_part=7 firmware_class.path=/vendor/firmware`

## 6.12 版 dandelion.dts 必须写死的 10 个值

| # | 值 | 出处 | 坑 |
|---|---|---|---|
| 1 | `memory@40000000`，base **0x40000000**；size 必须实测（6GB 变体，`0x20000000` 是占位） | `mt6765.dts:242` | 照抄 0x20000000 → 只识别 512MB |
| 2 | uart0 `0x11002000`（irq 91） | `:1615` | label 写的是 `serial@11020000`，别抄地址 |
| 3 | uart1 `0x11003000`（irq 92） | `:1627` | 同上 |
| 4 | PMIC：**无 i2c 地址**，`compatible="mediatek,mt_pmic"` + MT6357 子节点 | `:604` | 6.12 用 mt6397/mt6357 MFD，别当 i2c 设备 |
| 5 | mmc0 `0x11230000`、irq 79、8bit、200MHz、HS400-1.8V、**AUX1** | `:2001-2002`、`cust_mt6765_msdc.dtsi:16-43` | 选 AUX2 或漏 `mmc-hs400-1_8v` → 起不来 |
| 6 | 触摸：spi3 CS0 9.6MHz，**irq GPIO0**、reset **GPIO174** | `touchscreen.dtsi:29,41-53` | 抄 `interrupts=<13>` 收不到中断 |
| 7 | 面板 **720x1600**、4-lane、DSI0 `0x14014000`、mipi_tx `0x11c80000` | `defconfig:141-142`、`mt6765.dts:2429,2146` | 分辨率不在 DTS，别按 1080x1920 写 |
| 8 | 充电 IC `i2c5 0x6B`（bq2560x） | `custom_common.dtsi:569-571` | 别写成 rt9471 的 0x53（未编译） |
| 9 | 背光 GPIO154 + PWM `0x1100e000`；bias 168/173；lcm rst GPIO45 | `custom_common.dtsi:76-79,122,90,106,154` | 漏 lcm rst 则黑屏 |
| 10 | 指纹 spi0 `0x1100a000`、reset GPIO172、int GPIO2 | `dandelion.dts:20-56`、`mt6765.dts:676` | GPIO172 在 DWS 叫 NFC_RST，易误判 |
