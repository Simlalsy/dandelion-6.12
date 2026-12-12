# MT6765 mainline 参考树取材报告（Rabbit R1 → Redmi 9A / dandelion）

## 1. 版本与来源判定

| 项 | 结果 |
|---|---|
| 根 `Makefile` | `VERSION=7 PATCHLEVEL=3 SUBLEVEL=8`，`NAME=Baby Opossum Posse` → **真实 7.3.8** |
| HEAD | `61713405a` "Merge tag 'v7.3.8'"，`itskenny0 <0@kenny.cat>`，2026-12-11 |
| parents | `aef1af60e`（MT6765 工作分支）+ `5c9866169`（`Linux 7.3.8` tag） |
| 分支 | `main`（仅此一支，浅克隆 depth≈40） |

**不是上游**：在 v7.3.8 tag commit 上 `mt6765.dtsi` 不存在（`git cat-file -e` exit 128），该版本 `mediatek/` 只有 mt6755/6779/6795/6797，也没有 `drivers/staging/mtk-*`。MT6765 支持是**叠在 v7.3.8 之上的 out-of-tree 补丁集**（`rev-list aef1af60e ^5c9866169` = **≥185 个提交**，浅克隆下界）。树内自带 `drivers/staging/mtk-{connectivity,ccci,vcodec-compat,ged,ion-compat}`、`drivers/gpu/img-rogue-mtk`、`drivers/soc/mediatek` 的 MCDI/SPM-SLEEP、`sound/soc/mediatek/mt6765`。

注意：工作树有 20+ 个 `M` 是 Windows 大小写不敏感导致的同名文件碰撞（如 `xt_CONNMARK.h`/`xt_connmark.h`），非真实改动，**不要在此树直接编译**。

## 2. `mt6765.dtsi` 节点覆盖（1614 行，非空 1447）

**已覆盖**：`cpus`(8×Cortex-A53 + cpu-map/idle-states/l2_0/l2_1)、`psci`、`timer`、`pmu`、`rng`、`clk13m/26m/32k`、`thermal-zones`(soc/cpu_big/cpu_little/gpu)、`gic`(GICv3)、`sysirq`、`topckgen`、`infracfg`、`pericfg`、`apmixed`、`pio`(pinctrl)、`scpsys`(11 电源域)、`watchdog`、`pwrap`、`keypad`、`cirq`、`dvfsrc`、`systimer`、`mcucfg`、`iommu`(m4u)、`gce`、`mcdi`、`spm_sleep`、`apdma`、`auxadc`、`efuse`、`uart0/1`、`pwm0/1`、`i2c0-6`、`spi0-5`、`thermal`、`usb2`(musb)、`u2phy`(tphy)、`audio`+`afe`、`mmc0/1`、`mipi_csi0/2`、`dsi_phy`、`dsi`、`gpu`(mfg/PowerVR `mediatek,doma`)、`mmsys`+`disp_mutex/smi_common/larb0-3/ovl0/ovl_2l0/rdma0/wdma0/color0/ccorr0/aal0/gamma0/dither0`、`imgsys`、`camsys`+`seninf`+`camsv1`、`vcodecsys`+`vcodec`、`modem`(ccci)。

**缺失**（由板级 dts 自补或整块没有）：`connsys`/WiFi/BT（板级另加 `mediatek,mt6765-consys`+`mediatek,wifi`+`btif`）、charger/电池/充电策略、PMIC（独立 `mt6357.dtsi`）、`scp`/`sspm` reserved-memory、`devinfo`、`dvfsrc-dram`、MIPI CSI1、第二颗 CAMSV、disp 的 OD/UFEO/RSZ。

## 3. 板级外设型号（`mt6765-rabbit-r1.dts`，1575 行 / 非空 1394）

| 类别 | 型号 / compatible |
|---|---|
| 面板 | `rabbit,r1-panel` 定制，**480×640**、90 Hz 上限，驱动 `panel-rabbit-r1.c` |
| 触摸 | `hynitron,cst340`（I²C 0x1a，480×640），驱动 `hynitron_cstxxx.c` |
| PMIC | **MT6357**（32 路 regulator + rtc/keys/gauge）+ **MT6370**（mfd/charger/tcpc/backlight/flashlight/indicator/adc/regulator） |
| WiFi/BT | `mediatek,wifi` + `mediatek,mt6765-consys` + `mediatek,btif`（connsys，走 staging） |
| Type-C | `mediatek,mt6370-tcpc` + `usb-c-connector` + `mt6370-charger` |
| 其它 | aw87390 智能 PA、icm42607p IMU、och1970 光感、ncp03wf104 NTC、hi846 8MP、ms35774 |

对照板 `mt6765-nokia-roo.dts`：compatible `"nokia,roo","mediatek,mt6762","mediatek,mt6765"`，**微 USB-B**（`gpio-usb-b-connector`），无面板/触摸节点 —— 它才是与 dandelion 同芯片的机型参考。

## 4. 可借鉴 / 须重写

**可直接借鉴**
1. `mt6765.dtsi` 整份 SoC 骨架（CPU/PSCI/GIC/clock/pinctrl/11 电源域）。
2. `mt6357.dtsi` 的 32 路 regulator 与 key/RTC 结构（Redmi 9A 同为 MT6357）。
3. 纯 SoC 数据：`clk-mt6765*.c`(7 个)、`pinctrl-mt6765.c`、`mt6765-clk.h`(287 个时钟 ID)、`pinfunc.h`(836 条 mux)。注：clk Kconfig 里 `_GCESYS/_MFGSYS/_MIPI0B/1A/1B/2A/2B` 共 7 个符号没有对应 .o，是空壳配置，勿开。
4. disp 管线 + `iommu`/`gce`/`efuse`/`thermal` 节点可原样复用。
5. `"mediatek,mt6762","mediatek,mt6765"` 的 compatible 写法可作 dandelion 模板。

**必须重写**
1. 面板/触摸/背光：480×640 定制面板 → dandelion 720×1600（树内已有 `panel-ilitek-ili9881c.c`、`panel-novatek-nt36523.c` 可接），触摸控制器整个换。
2. `memory`/`reserved-memory`：源码注释明说 512 MiB 是 Stock DT 占位符，非真实容量；2/3/4 GB 版本须按 stock FDT 重填。
3. MT6370 全家（charger/tcpc/backlight/flash/indicator）：Redmi 9A 为 micro-USB，需确认板上是否真有 MT6370，否则整段删除。
4. connsys/WiFi/BT、modem/ccci：固件名、reserve-memory、频段均机型相关，且依赖 staging 驱动。
5. 按键与 `spm_sleep` 唤醒链：Rabbit R1 的侧键 PTT 与 dandelion 的 vol/pwr 完全不同。
6. GPU(`mediatek,doma` + img-rogue) 与 vcodec 属外挂二进制栈，7.3.8 主线无对应驱动，须单独决策。

## 5. 抽取文件绝对路径

```
E:\9a\kernel\refs\rabbit-r1-extract\dts\mt6765.dtsi
E:\9a\kernel\refs\rabbit-r1-extract\dts\mt6765-rabbit-r1.dts
E:\9a\kernel\refs\rabbit-r1-extract\dts\mt6765-nokia-roo.dts
E:\9a\kernel\refs\rabbit-r1-extract\dts\mt6357.dtsi
E:\9a\kernel\refs\rabbit-r1-extract\lists\dts-Makefile.mt6765.txt
E:\9a\kernel\refs\rabbit-r1-extract\lists\clk-mt6765.txt
E:\9a\kernel\refs\rabbit-r1-extract\lists\pinctrl-mt6765.txt
E:\9a\kernel\refs\rabbit-r1-extract\lists\Kconfig.mt6765.txt
E:\9a\kernel\refs\rabbit-r1-extract\REPORT.md
仓库本体：E:\9a\kernel\refs\rabbit-r1
```
