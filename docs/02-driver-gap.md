# 02 — MT6765（anvil SoC dts）compatible 与 ACK android16-6.12 驱动支持缺口清单

- 分析对象：`E:\dandelion-6.12\refs\anvil\mt6765.dts`（4620 行，5.10 GKI 树里改出的 MT6765 SoC 描述）
- 目标内核：`/root/src/ack-6.12`，`Makefile` 为 `VERSION=6 / PATCHLEVEL=12 / SUBLEVEL=97`，HEAD = `f9211ef44 ANDROID: selftest: wrapfd: Fix uninitialized variable usage warning`
- 判定基线：**git HEAD（纯净 6.12.97）**。原因见 §1.3：分析期间该工作区正被其他 agent 并发修改。
- 方式：只读检索，未改动任何源码。脚本与原始命中留在 `E:\dandelion-6.12\scripts\`。

---

## 1. 基线与口径

### 1.1 抽取结果

| 指标 | 数量 |
|---|---|
| dts 中 `compatible =` 的（节点, 值列表）条目 | **434** |
| 去重后的 compatible 字符串 | **397** |
| 含 2 个以上字符串的节点（厂商名 + mainline 兜底名） | **56** |
| HEAD 中字符串精确命中驱动 match 表（`.compatible =`／短格式／`IRQCHIP_DECLARE`／`TIMER_OF_DECLARE`／`CLK_OF_DECLARE`） | **30** |
| 仅出现在驱动源码非匹配位置（注释、syscon 名等） | 3 |
| **在 6.12 驱动里完全找不到** | **364** |

检索把 `drivers/`、`sound/`、`arch/` 下 **14485 条** `.compatible = "…"` 字面量全部入库比对，另核对 `Documentation/devicetree/bindings`。

### 1.2 关键发现：这份 dts 是「双串」混合写法

56 个节点写了两个（或三个）compatible，**第一个是厂商老名字，后面是 mainline 名字**。OF 匹配是逐串往下试的，所以真正决定能不能 probe 的是**后面那个**：

```
disp_ovl0@1400b000  compatible = "mediatek,disp_ovl0", "mediatek,mt6765-disp-ovl";   ← 已是 mainline 命名
infracfg_ao@10001000 compatible = "mediatek,common-infracfg_ao","mediatek,infracfg_ao",
                                   "mediatek,mt6765-infracfg", "syscon";              ← 第 3 串命中 clk-mt6765
toprgu@10007000      compatible = "mediatek,mt6765-wdt","mediatek,mt6589-wdt",
                                   "mediatek,toprgu","syscon","simple-mfd";           ← 第 2 串兜底成功
serial@11020000      compatible = "mediatek,mt6758-uart","mediatek,mt6577-uart";       ← 第 2 串命中 8250_mtk
systimer@10017000    compatible = "mediatek,sys_timer","mediatek,mt6761-timer",
                                   "mediatek,mt6765-timer";                           ← 第 3 串命中 timer-mediatek
```

**结论：凡是这里列出的兜底串已在 6.12 的，就不用改 dts、也不用改驱动。** 反之，只写单串（如 `mediatek,mt6765-i2c`）的节点就必须动驱动。

### 1.3 ⚠️ 并发修改警告

分析期间该内核树被**其他 agent 同时改动**（`git status`）：

```
 M arch/arm64/boot/dts/mediatek/{Makefile,mt6357.dtsi}
 M drivers/iommu/mtk_iommu.c            (+160)
 M drivers/mailbox/mtk-cmdq-mailbox.c   (+8)
 M drivers/mmc/host/mtk-sd.c            (+19)
 M drivers/pmdomain/mediatek/mtk-pm-domains.c (+5)
 M drivers/watchdog/mtk_wdt.c           (+6)
 M include/dt-bindings/{clock,iio/adc,pinctrl}/…
?? arch/arm64/boot/dts/mediatek/mt6765.dtsi      (1614 行，mainline 风格)
?? arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dts
?? drivers/pmdomain/mediatek/mt6765-pm-domains.h
?? include/dt-bindings/{gce,memory,pinctrl,power,reset}/…
```

证据：`drivers/watchdog/mtk_wdt.c` 的 `mt6765-wdt` 条目在我两次 grep 之间（14:20 → 14:24）凭空出现，`mt6765_data` 同时被加在第 98 行。因此：

- 本报告「6.12 现状」一律按 **git HEAD** 判定，可复现；
- 工作区已补的项在表中标注 **「工作区已补」**；
- 施工前请重新 `git status` 对账，本表可能已落后于工作区。

### 1.4 三档定义

- **已支持**：字符串出现在某驱动 match 表里（含声明式注册）。
- **需小改**：驱动存在且同族 SoC，只缺该 compatible 字符串 / SoC data。
- **需新写**：6.12 无等价驱动，或驱动模型与厂商节点结构性不兼容。

工作量：1 = 一行；2 = 十几行 + 一份 data；3 = 需查手册补寄存器/端口表；4 = 新驱动但可参照同族；5 = 全新子系统或厂商私有协议。

---

## 2. 分类缺口总表

### 2.1 内核基础设施 / 通用绑定

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `simple-bus` | `soc {}` 容器 | 已支持 | `drivers/of/platform.c` | 无 | 1 |
| `simple-mfd` | toprgu 等复合节点 | 已支持 | `drivers/bus/simple-pm-bus.c` | 无 | 1 |
| `arm,cortex-a53` | 8×A53 CPU 节点 | 已支持 | `arch/arm64/kernel/smp.c`（通用 cpus 解析） | 无 | 1 |
| `arm,psci-1.0` | PSCI 固件 | 已支持 | `drivers/firmware/psci/psci.c` | 无 | 1 |
| `arm,armv8-timer` | 架构定时器 | 已支持 | `drivers/clocksource/arm_arch_timer.c` | 无 | 1 |
| `arm,armv8-pmuv3` | PMU | 已支持 | `drivers/perf/arm_pmuv3.c` | 无 | 1 |
| `arm,idle-state` | 7 个 cpuidle 状态 | 已支持 | `drivers/cpuidle/cpuidle-arm.c` | 无（厂商 idle 时序需另接） | 1 |
| `arm,sec-rng` | `hwrng` 真随机 | 需新写 | 无 | 走 OP-TEE/SMC，或换 `mtk-rng` | 2 |
| `fixed-clock` | clk26m/clk13m/clk32k/ulposc1 | 已支持 | `drivers/clk/clk-fixed-rate.c` | 无 | 1 |
| `operating-points-v2` | CPU/MM OPP 表 | 已支持 | `drivers/opp/core.c` | 无 | 1 |
| `shared-dma-pool` | wifi / ssmr 预留内存 | 已支持 | `drivers/of/of_reserved_mem.c` | 无 | 1 |
| `syscon` | 寄存器共享容器（多节点） | 已支持 | `drivers/mfd/syscon.c` | 无 | 1 |
| `syscon-reboot-mode` | reboot reason | 已支持 | `drivers/power/reset/syscon-reboot-mode.c` | 无 | 1 |
| `regulator-vibrator` | 振动马达 | 需新写 | 无 | 小驱动，或删节点 | 2 |
| `mediatek,dynamic_options` | lk 启动参数加载 | 需新写 | 无 | 删节点 | 1 |

### 2.2 时钟 / 复位

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `mediatek,mt6765-topckgen` | 顶层时钟 mux/gate | 已支持 | `drivers/clk/mediatek/clk-mt6765.c:833` | 无 | 1 |
| `mediatek,mt6765-apmixedsys` | AP 混合时钟（ARM/GPU PLL） | 已支持 | `clk-mt6765.c:830` | 无 | 1 |
| `mediatek,mt6765-infracfg` | 基础设施时钟 | 已支持 | `clk-mt6765.c:836` | 无（该串是 infracfg_ao 节点的第 3 串） | 1 |
| `mediatek,mt6765-audsys` | 音频时钟 | 已支持 | `clk-mt6765-audio.c` | 无 | 1 |
| `mediatek,mt6765-camsys` | 摄像头时钟 | 已支持 | `clk-mt6765-cam.c` | 无 | 1 |
| `mediatek,mt6765-imgsys` | ISP 时钟 | 已支持 | `clk-mt6765-img.c` | 无 | 1 |
| `mediatek,mt6765-mipi0a` | MIPI CSI0A 时钟 | 已支持 | `clk-mt6765-mipi0a.c` | 无 | 1 |
| `mediatek,mt6765-mipi0b/1a/1b/2a/2b` | 其余 5 路 CSI 时钟 | 需小改 | `clk-mt6765-mipi0a.c` 只注册 0a | 扩成 6 路（同文件加 desc） | 2 |
| `mediatek,mt6765-vcodecsys` | 编解码时钟 | 已支持 | `clk-mt6765-vcodec.c` | 无 | 1 |
| `mediatek,mt6765-mmsys` | **显示时钟** | 已支持（**语义冲突**） | `clk-mt6765-mm.c:65` 用它注册 mm 时钟 | 6.12 里这串是**时钟**驱动；厂商 dts 同一串还想当显示入口 → 显示侧必须换名字 | 2 |
| `mediatek,mt6765-gceclk` | GCE 时钟 | 需小改 | `clk-mt6765.c` 无该入口 | 并入 clk-mt6765 的 gate 表 | 2 |
| `mediatek,mt6765-fhctl` | PLL 在线调频 | 需小改 | 通用框架 `clk/mediatek/clk-pllfh.c` | 补 mt6765 pllfh 频率表 | 3 |
| `mediatek,scpsys-clk` | SCP 时钟门 | 需新写 | 无 | 随电源域一起 | 2 |
| `mediatek,common-infracfg_ao` / `infracfg_ao` | infra AO syscon | 需新写 | 无（仅作 syscon 被引用） | 可删，不影响 | 1 |
| `mediatek,pericfg` | 外设配置 syscon | 需新写 | 无（以太网驱动同名串无关） | 补 pericfg 驱动或并入 clk | 2 |
| `mediatek,mt6765-dcm` | DCM 时钟门控调试 | 需新写 | 无 | 可选，不阻塞起机 | 2 |
| `mediatek,mt6765-mcucfg` / `mcucfg_mp0_counter` | MCU 配置/计数器 | 需新写 | 无 | 可选（厂商调试） | 2 |
| `mediatek,mt6765-dvfsp` / `dvfsp` | DVFS 表（厂商算法） | 需新写 | 无 | 专有算法，建议不做 | 4 |
| `mediatek,eem_fsm` | 能效管理状态机 | 需新写 | 无 | 可选 | 3 |
| `mediatek,topckgen_ao` / `topmisc` / `chipid` / `devinfo` / `sramrom` | 杂项 syscon | 需新写 | 无 | 删节点 | 1 |

### 2.3 中断 / 定时器 / 看门狗

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `arm,gic-v3` | GIC-500 中断控制器 | 已支持 | `drivers/irqchip/irq-gic-v3.c:2447` | 无 | 1 |
| `mediatek,mt6577-sysirq` | intpol 极性分发 | 已支持 | `drivers/irqchip/irq-mtk-sysirq.c:235` | 无 | 1 |
| `mediatek,mt6765-timer` | systimer@10017000 | 已支持 | `drivers/clocksource/timer-mediatek.c:341` | 无（第 3 串命中） | 1 |
| `mediatek,sys_timer` / `mt6761-timer` | 同节点上的厂商/兄弟串 | 无需处理 | — | OF 逐串尝试，前两串不匹配会自动落到第 3 串 | 1 |
| `mediatek,sys_cirq` | 低功耗 CIRQ 唤醒 | 需小改 | `drivers/irqchip/irq-mtk-cirq.c:289`（2701/8135/8173/8192） | 加 `mt6765-cirq` | 1 |
| `mediatek,mt6765-wdt` | 看门狗（toprgu） | 已支持（**靠兜底**） | `drivers/watchdog/mtk_wdt.c:551` 的 `mediatek,mt6589-wdt` 命中 | 兜底条目**无 data**，TOPRGU 复位表/超时参数取默认；要精确复位行为再加 `mt6765_data`（**工作区已补**） | 1 |
| `mediatek,toprgu` | toprgu 的厂商串 | 无需处理 | — | 被上一行兜底覆盖 | 1 |
| `mediatek,gic500` / `gic_cpu` | GIC 寄存器窗口（厂商调试） | 需新写 | 无 | 删节点 | 1 |
| `mediatek,mt6983-eint` | apirq 节点（写错 SoC 名） | 需小改 | `drivers/pinctrl/mediatek/mtk-eint.c` 由 pinctrl 内部调用 | 名字应是 mt6765-eint；不影响（eint 由 pinctrl 驱动统一接） | 1 |

### 2.4 电源 / PMIC

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `mediatek,mt6765-pwrap` | PMIC wrapper（SPI 通道） | 已支持 | `drivers/soc/mediatek/mtk-pmic-wrap.c:2449`（`pwrap_mt6765`） | 无 | 1 |
| `mediatek,mt6357` | MT6357 PMIC 主节点 | 已支持 | `mtk-pmic-wrap.c:2254` + `drivers/mfd/mt6397-core.c:367` | 无 | 1 |
| `mediatek,mt6357-keys` | PMIC 侧按键 | 已支持 | `drivers/input/keyboard/mtk-pmic-keys.c:294` | 无 | 1 |
| `mediatek,mt6357-rtc` | PMIC RTC | 需小改 | `drivers/rtc/rtc-mt6397.c:343`（mt6323/6358/6397，**无 6357**） | 加一行，data 复用 `mt6397_rtc_data` | 1 |
| `mediatek,mt6357-regulator`（MFD 子设备） | BUCK/LDO 全套 | 已支持 | `drivers/regulator/mt6357-regulator.c`（11383 B） | 无 | 1 |
| `mediatek,mt6357-auxadc`（MFD 子设备） | PMIC 内部 ADC | 已支持 | `drivers/mfd/mt6397-core.c:139` | 无 | 1 |
| `mediatek,mt6357-gauge` | 电量计 | 需新写 | 无 | 移植 MTK gauge（nvmem + IO 通道） | 4 |
| `mediatek,mt6357-battery_oc_throttling` | 过流降频 | 需新写 | 无 | 可选 | 2 |
| `mediatek,charger` / `charger,pe4` / `charger,pd` / `pd_adapter` / `mtk_ctd` | 充电策略 / PE4 / PD | 需新写 | 无 | 厂商充电框架，量很大 | 5 |
| `mediatek,mt6765-scpsys` | 电源域控制器 | 需小改 | `drivers/pmdomain/mediatek/mtk-pm-domains.c`（compatible 为 `mediatek,mtXXXX-power-controller`） | 加 `mt6765-power-controller` + `mt6765-pm-domains.h` 域表（MD1/MD2/ISP/MM/CAM/DIS/VCODEC…） | 4 |
| `mediatek,mt6765-m4u` | IOMMU（M4U） | 需小改 | `drivers/iommu/mtk_iommu.c:1790`（有 `mt6779-m4u`） | 加 `mt6765_data`：1 bank、port 表、专用 fault ISR（**工作区已补**） | 3 |
| `mediatek,secure_m4u` / `iommu_mtee_pa_mode` / `mt6765-iommu-debug` | IOMMU 安全/调试子节点 | 需新写 | 无 | 厂商 TEE 私有，删 | 2 |
| `mediatek,mt6765-dvfsrc` | DVFSRC 带宽/DVFS 请求 | 需新写 | 树内只有子驱动 `drivers/regulator/mtk-dvfsrc-regulator.c` | 新写核心驱动，或先不启用 | 4 |
| `mediatek,dvfsrc-helper` / `dvfsrc-met` | DVFSRC 辅助 / MET | 需新写 | 无 | 同上 | 3 |
| `mediatek,mt6765-mcdi` | MCDI（CPU 休眠接口） | 需新写 | 无 | 影响深睡，起机可先不启用 | 3 |
| `mediatek,sleep` / `sleep_reg_md` | SPM 休眠 | 需新写 | 无 | 深度睡眠必需，起机不需要 | 5 |
| `mediatek,devapc` | 设备访问权限控制 | 需小改 | `drivers/soc/mediatek/mtk-devapc.c:244`（mt6779/mt8186） | 加 mt6765 域表 | 2 |
| `mediatek,mt6765-qos` / `mmqos` / `mmqos-wrapper` | 多媒体 QoS | 需新写 | 无 | 可选 | 4 |
| `mediatek,mt6765-cm_mgr` / `mmdvfs` / `mmdvfs-debug` | 多媒体时钟/DVFS | 需新写 | 无 | 可选 | 4 |
| `mediatek,power_gs` / `pbm` / `mtk-bp-thl` / `cpu-power-throttling` / `md-power-throttling` / `low_battery_throttling` | 各类温控/降频策略 | 需新写 | 无 | 厂商策略框架，可全部删 | 3 |

### 2.5 存储 / USB / 低速外设

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `mediatek,mt6779-mmc` | mmc0(eMMC) / mmc1(SD) | 已支持 | `drivers/mmc/host/mtk-sd.c:629`（HEAD 即有 `mt6779_compat`） | 无 | 1 |
| `mediatek,mt6765-mmc` | mainline 风格替代串 | 需小改（**工作区已补**） | HEAD 无 | 若要上游化需补 `mt6765_compat` | 2 |
| `mediatek,msdc2` / `msdc3` | 第 3/4 路 MSDC | 需新写 | `mtk-sd.c` 只覆盖 msdc0/1 语义 | 一般不用，删节点 | 2 |
| `mediatek,msdc0_top` / `msdc1_top` / `msdc0_pad_macro` / `msdc1_pad_macro` | MSDC 顶层/焊盘 | 需新写 | 无 | 删节点（mainline 无对应） | 1 |
| `mediatek,mt6765-sdcard-ins` | SD 卡插拔检测 | 需新写 | 无 | 改用 `cd-gpios` | 1 |
| `mediatek,generic-tphy-v1` | USB2 PHY | 已支持 | `drivers/phy/mediatek/phy-mtk-tphy.c:1569` | 无（`tphy_v1_pdata` 即可覆盖 MT6765） | 1 |
| `mediatek,mt6765-usb20` | USB2.0 双角色控制器 | 需新写 | 无：`usb/musb/mediatek.c:518` 只认 `mediatek,mtk-musb`；`usb/mtu3/mtu3_plat.c:616` 只有 mt8173/mtu3 | 移植 MTK usb20，或改造 musb；需 role-switch/extcon | 4 |
| `mediatek,usb_meta` | USB 元数据 | 需新写 | 无 | 删/私有 | 2 |
| `mediatek,usb_boost` / `mt6765-usb_boost` | USB 升压 | 需新写 | 无 | 可选 | 2 |
| `mediatek,usb1p_sif` | USB SIF | 需新写 | 无 | 删 | 1 |
| `mediatek,usb_iddig_bi_eint` | USB ID 检测 | 需新写 | 无 | 用 `extcon-gpio` / `usb-role-switch` | 2 |
| `mediatek,mt6758-uart` / `mediatek,mt6577-uart` | uart0/uart1 | 已支持 | `drivers/tty/serial/8250/8250_mtk.c:647`（第 2 串命中） | 无 | 1 |
| `mediatek,mt6577-uart-dma` | UART APDMA | 已支持 | `drivers/dma/mediatek/mtk-uart-apdma.c:471` | 无 | 1 |
| `mediatek,mt6765-i2c` | 7 路 I2C | 需小改 | `drivers/i2c/busses/i2c-mt65xx.c:525`（12 个 SoC，**无 mt6765**，且该节点只有单串） | 加 of_match + `mt6765_compat`（2 时钟、auto-restart） | 2 |
| `mediatek,mt6765-spi` | 6 路 SPI | 已支持 | `drivers/spi/spi-mt65xx.c:242` | 无 | 1 |
| `mediatek,pwm` / `disp_pwm` / `disp_pwm0` / `mt6765-disp-pwm` | PWM、显示背光 | 需小改 | `drivers/pwm/pwm-mediatek.c:382`（mt6795/mt8365 同族） | 加 `mt6765-pwm` / `mt6765-disp-pwm`，data 参照 mt6795 | 2 |
| `mediatek,irtx-pwm` | 红外 PWM | 需新写 | 无 | 删 | 1 |
| `mediatek,mt6765-auxadc` | AUXADC（13 通道） | 已支持 | `drivers/iio/adc/mt6577_auxadc.c:320`（`mt6765_compat`） | 无 | 1 |
| `mediatek,md_auxadc` | modem 侧 auxadc | 需新写 | 无 | 删 | 1 |
| `mediatek,kp` | keypad | 需新写 | 无 | 改用 `matrix-keypad` / GPIO keys | 3 |
| `mediatek,mt6765-imp_iic` | IMP I2C | 需新写 | 无 | 可选 | 2 |
| `mediatek,nfi` / `nfiecc` | NAND 控制器 | 需新写 | 无 | 无 NAND 则删 | 4 |
| `mediatek,btif` | BT IF | 需新写 | 无 | 随 consys | 3 |
| `mediatek,mtk-btcvsd-snd` | BT SCO over PCM | 已支持（驱动在） | `sound/soc/mediatek/common/mtk-btcvsd.c` | 依赖缺失的 MT6765 AFE，实际不可用 | 1 |
| `mediatek,scpinfra` / `scp` / `scp_dvfs` | SCP 协处理器 | 需小改 | `drivers/remoteproc/mtk_scp.c:1536`（mt8183-scp 起） | 加 `mt6765-scp` + 内存布局/时钟 | 4 |
| `mediatek,sspm` | SSPM 协处理器 | 需新写 | 无 | 可选 | 4 |

### 2.6 显示 / 多媒体 / 连接

| compatible | 节点用途 | 6.12 现状 | 对应驱动文件 | 需做什么 | 工作量 |
|---|---|---|---|---|---|
| `mediatek,mt6765-mmsys_config` | 显示配置（mmsys） | 需小改 | `drivers/soc/mediatek/mtk-mmsys.c:461` 有 `mt6779-mmsys`；`gpu/drm/mediatek/mtk_drm_drv.c:330` 的 of_match 无 mt6765 | 加 `mt6765-mmsys` 的 DDP 路由表 —— 但该串已被 `clk-mt6765-mm.c` 占用，**必须换名**（如 `mt6765-disp-mmsys`） | 4 |
| `mediatek,mt6765-disp-ovl`（×2：ovl0 / ovl0_2l） | OVL 图层合成 | 需小改 | 匹配表在 `gpu/drm/mediatek/mtk_drm_drv.c:713`（`mtk_ddp_comp_dt_ids`），组件实现 `mtk_disp_ovl.c:745`（2701/8173/8183/8192/8195，**无 mt6765**） | 加 compatible + `mtk_ovl_comp_data` | 3 |
| `mediatek,mt6765-disp-rdma` | RDMA | 需小改 | `mtk_drm_drv.c:713` + `mtk_disp_rdma.c` | 同上 | 2 |
| `mediatek,mt6765-disp-color` | 色彩矩阵 | 需小改 | `mtk_drm_drv.c:713` + `mtk_disp_color.c` | 同上 | 2 |
| `mediatek,mt6765-disp-ccorr` | 色彩校正 | 需小改 | `mtk_drm_drv.c:713` + `mtk_disp_ccorr.c` | 同上 | 2 |
| `mediatek,mt6765-disp-aal` | 自适应背光 | 需小改 | `mtk_drm_drv.c:713` + `mtk_disp_aal.c` | 同上 | 2 |
| `mediatek,mt6765-disp-gamma` | Gamma | 需小改 | `mtk_drm_drv.c:713` + `mtk_disp_gamma.c` | 同上 | 2 |
| `mediatek,mt6765-disp-dither` | Dither | 需小改（组件缺实现） | `mtk_drm_drv.c:733` 有 compatible 入口，但本树**无** `mtk_disp_dither.c` | 除加表项外还需补组件驱动 | 4 |
| `mediatek,mt6765-disp-rsz` | 缩放 | 需小改（组件缺实现） | 本树**无** `mtk_disp_rsz.c`，`mtk_drm_drv.c` 表里也无 rsz 项 | 需新写组件 + 表项 | 4 |
| `mediatek,mt6765-disp-wdma` | 写回 DMA | 需小改（组件缺实现） | 本树**无** `mtk_disp_wdma.c` | 需新写组件 + 表项 | 4 |
| `mediatek,mt6765-disp-mutex` | Mutex | 需小改 | `drivers/soc/mediatek/mtk-mutex.c:1130`（无 mt6765） | 加 compatible + mutex 表 | 3 |
| `mediatek,mt6765-dsi` / `dsi0` | DSI 控制器 | 需小改 | `gpu/drm/mediatek/mtk_dsi.c:1296`（到 mt8188） | 加 `mt6765_dsi_driver_data` | 3 |
| `mediatek,mt6765-mipi-tx` / `mipi_tx_config0` | DSI PHY | 需小改 | `drivers/phy/mediatek/phy-mtk-mipi-dsi.c:183`（2701/8173/8183） | 加 `mt6765_mipitx_data` | 3 |
| `mediatek,mtkfb` | 厂商 framebuffer | 需新写 | 无 | 已被 DRM 取代，不做 | 5 |
| `mediatek,disp_mtee` / `mtk-drm-gateic-drv` | 显示 TEE / gate IC | 需新写 | 无 | 可选 | 2 |
| `mediatek,mt6765-smi-common` / `smi-common` | SMI 公共 | 需小改 | `drivers/memory/mtk-smi.c:724`（有 `mt6779-smi-common`） | 加 `mt6765-smi-common`，data 参照 mt6779 | 2 |
| `mediatek,mt6765-smi-larb` / `smi-larb` / `smi_larb0..3` | SMI larb0–3 | 需小改 | `drivers/memory/mtk-smi.c:440`（有 `mt6779-smi-larb`） | 加 `mt6765-smi-larb` + larb port 表 | 3 |
| `mediatek,mt6765-smi-bwc` / `smi-legacy-bwc` | 带宽控制 | 需新写 | 无（6.12 无 bwc 驱动） | 新写或忽略 | 3 |
| `mediatek,mt6761-gce` | GCE / CMDQ 邮箱 | 需小改（**工作区已补**） | `drivers/mailbox/mtk-cmdq-mailbox.c:786`（有 `mt6779-gce`） | 加 `mt6761-gce` + `gce_plat`（线程数、subsys） | 2 |
| `mediatek,mailbox-gce-sec` / `mailbox-gce-svp` | 安全 / SVP GCE | 需新写 | 无 | 厂商 TEE 协同 | 4 |
| `mediatek,cmdq-test` | CMDQ 自测 | 需新写 | 无 | 删 | 1 |
| `mediatek,imgsys` / `dip1` / `dpe` / `fdvt` | ISP 各段 | 需新写 | 无 | 无 mainline ISP 框架 | 5 |
| `mediatek,cam_*` / `camsv1..4` / `seninf1..4` / `ccu` / `camera_hw` / `cam_mem` | 摄像头（CSIS/SENINF/CCU/ISP） | 需新写 | 无 | 整套需新写（最大缺口） | 5 |
| `mediatek,vdec` / `venc` / `venc_gcon` | 视频编解码 | 需小改 | `vcodec/decoder/mtk_vcodec_dec_drv.c:541`、`encoder:456`（mt8173/8183/8192/8186/8195/8188） | 加 mt6765 数据 + dts 换 `mt6765-vcodec-*` | 4 |
| `mediatek,mtk-jpgenc-32bit` | JPEG 编码 32bit | 需小改 | `jpeg/mtk_jpeg_core.c:1947`（有 `mediatek,mtk-jpgenc`） | 加 mt6765 32bit 数据 | 2 |
| `mediatek,mt6765-thermal`（dts 实为 `mediatek,therm_ctrl`） | 热传感控制器 | 需小改 | `drivers/thermal/mediatek/auxadc_thermal.c:1137`（无 mt6765） | 加 `mt6765-thermal` + efuse 校准；dts 串也要改 | 3 |
| `mediatek,mtboard-thermistor1..3` | 板级热敏电阻 | 需新写 | 无 | 用 iio NTC 替代 | 2 |
| `mediatek,mt6765-consys` | 连接子系统（WiFi/BT/GPS） | 需新写 | 无 | 整套 consys 移植（含 ROM patch 协议） | 5 |
| `mediatek,wifi` | WiFi 供电/时钟 | 需新写 | 无 | 同上 | 5 |
| `mediatek,mt6765-ccci` / `ap_ccif*` / `md_ccif*` / `ccci_*` | 调制解调器 CCCI | 需新写 | 无 | 厂商私有协议 | 5 |
| `mediatek,mt6779-emichn` / `emicen` / `emiisu` / `emimpu` / `common-emictrl` / `common-dramc` / `dramc0` / `ddrphy` | EMI/DRAM 控制器 | 需新写 | 无（6.12 无 mtk EMI 驱动） | 新写或全部忽略 | 4 |
| `mediatek,gpufreq` / `gpufreq_wrapper` / `ged` / `mfgcfg` / `doma` | Mali-G52 GPU 变频 | 需新写 | 无（GPU 本体走 `panfrost`，需 `arm,mali-bifrost` 节点） | dts 改用 panfrost 绑定 | 5 |
| `mediatek,audio`（AFE） | 音频前端 | 需新写 | `sound/soc/mediatek/` 有 mt2701/6797/8173/8183/8186/8188/8192/8195/8365，**无 mt6765** | 新写 AFE + 机器驱动（3–5k 行） | 5 |
| `mediatek,mt_soc_pcm_*`（26 个）/ `mt_soc_dai_*` / `mt_soc_codec_*` | 厂商 PCM/DAI 拓扑 | 需新写 | 无 | 属厂商私有 ASoC 拓扑，上游化须整体重写 | 5 |
| `mediatek,audio_sram` | 音频 SRAM | 需新写 | 无 | 随 AFE | 2 |
| `mediatek,flashlights_mt6370` | 闪光灯 | 需小改 | `drivers/leds/flash/leds-mt6370-flash.c` | 加 mt6372 flash 条目 | 2 |
| `mediatek,mt6372-backlight` | 背光 | 已支持 | `drivers/video/backlight/mt6370-backlight.c` | 无 | 1 |
| `chipone,icna3311` / `goodix,touch` | 触摸屏 | 需新写 | 无（`goodix,touch` 不在 `input/touchscreen/goodix.c` 表里） | 换 mainline goodix `goodix,gt…` 绑定 | 3 |
| `mediatek,goodix-fp` | 屏下指纹 | 需新写 | 无 | 厂商私有 | 4 |
| `mediatek,nfc-gpio-v2` / `irq_nfc-eint` | NFC | 需新写 | 无 | 用 `nxp,pn5xx` 等通用绑定重写 | 3 |
| `mediatek,mt6765-auxadc` 之外的 `auxadc` 引用 | — | — | — | — | — |

**表格行数合计：15 + 22 + 9 + 20 + 27 + 45 ≈ 138 行**（覆盖 397 个字符串里所有 IP 级条目；剩余为厂商调试/MET/DFD/CCCI 碎片，见 §4）。

---

## 3. G1 起机最小集合

判据：没有它连载入 early console 之后的初始化都过不去。

| # | 功能 | dts 里的 compatible（实际生效的那一串） | 6.12 状态 | 结论 |
|---|---|---|---|---|
| 1 | 调试串口 uart0/uart1 | `mediatek,mt6758-uart`, **`mediatek,mt6577-uart`** | `8250_mtk.c:647` | **已支持**（第 2 串命中，不需要动） |
| 2 | 顶层时钟 | **`mediatek,mt6765-topckgen`**, `mt6765-apmixedsys` | `clk-mt6765.c:830/833` | **已支持** |
| 3 | 基础设施时钟 | `common-infracfg_ao`, `infracfg_ao`, **`mediatek,mt6765-infracfg`** | `clk-mt6765.c:836` | **已支持**（第 3 串命中，不需要改 dts） |
| 4 | pinctrl | **`mediatek,mt6765-pinctrl`** | `pinctrl-mt6765.c:1086` + `pinctrl-mtk-mt6765.h` | **已支持** |
| 5 | PMIC wrapper | **`mediatek,mt6765-pwrap`** | `mtk-pmic-wrap.c:2449`（`pwrap_mt6765`） | **已支持** |
| 6 | PMIC 主体 | **`mediatek,mt6357`** | `mtk-pmic-wrap.c:2254` + `mfd/mt6397-core.c:367` | **已支持** |
| 7 | PMIC 稳压器 | MFD 子设备 | `regulator/mt6357-regulator.c` | **已支持** |
| 8 | 存储 eMMC/SD | **`mediatek,mt6779-mmc`** | `mtk-sd.c:629`（HEAD 即有） | **已支持** |
| 9 | 中断控制器 | `arm,gic-v3` | `irq-gic-v3.c:2447` | **已支持** |
| 10 | 中断极性分发 | `mediatek,mt6577-sysirq` | `irq-mtk-sysirq.c:235` | **已支持** |
| 11 | 系统定时器 | `mediatek,sys_timer`, `mt6761-timer`, **`mediatek,mt6765-timer`** | `timer-mediatek.c:341` | **已支持**（第 3 串命中） |
| 12 | 架构定时器 | `arm,armv8-timer` | `arm_arch_timer.c` | **已支持** |
| 13 | 看门狗 | `mediatek,mt6765-wdt`, **`mediatek,mt6589-wdt`** | `mtk_wdt.c:551`（无 data） | **已支持**（走兜底；复位参数取默认值） |
| 14 | 电源域 | **`mediatek,mt6765-scpsys`** | `mtk-pm-domains.c` 无 mt6765 | **需小改** ← G1 里唯一真缺口 |
| 15 | PMIC RTC | `mediatek,mt6357-rtc` | `rtc-mt6397.c` 无 6357 | **需小改**（1 行；不在严格 G1 内，但 RTC 会被 -EPROBE_DEFER 卡住） |

### G1 里还需动手的项

**严格 G1（起机阻塞）只剩 1 项：**

1. **`mediatek,mt6765-scpsys` 电源域** — `drivers/pmdomain/mediatek/mtk-pm-domains.c` 需要
   ① `{ .compatible = "mediatek,mt6765-power-controller", .data = &mt6765_scpsys_data }`
   ② 新增 `drivers/pmdomain/mediatek/mt6765-pm-domains.h`（MFG / DIS / ISP / MDP / VENC / VDEC / CAM / MD1 / MD2 等域表，约 150–250 行）。
   不补的后果：所有带 `power-domains = <&scpsys …>` 的设备（GCE、MM、CAM、VCODEC）全部 -EPROBE_DEFER，串口/存储能起但多媒体全挂。

**G1 边缘（不影响启动，但会让设备树 probe 报错/功能缺失）：**

2. **`mediatek,mt6357-rtc`** — `rtc-mt6397.c` 加一行（data 复用 `mt6397_rtc_data`）。
3. **`mediatek,mt6765-wdt` 的精确 data** — 兜底 `mt6589-wdt` 无 `.data`，`mtk_wdt` 会取默认复位表；要正确复位行为需补 `mt6765_data` + `reset/mediatek,mt6765-resets.h`（**工作区已有人在做**）。

**其余 13 项全部「已支持，一行都不用改」**：串口、topckgen、apmixedsys、infracfg、pinctrl、pwrap、MT6357、regulator、mt6779-mmc、GICv3、sysirq、systimer、arch timer、看门狗（走 `mt6589-wdt` 兜底）。

> 注意：`mt6765-wdt` 与 `mt6765-infracfg` 这两个在**先前只按单行解析**时会被判成「缺失」，实际 dts 是跨行双串写法。这也是本报告要强调「必须按 OF 逐串 fallback 规则判定」的原因。

---

## 4. 剩余 364 个「驱动里找不到」的字符串怎么处理

绝大多数不是缺口，而是应当删掉或改写的厂商内部节点：

| 类别 | 数量（约） | 典型字符串 | 建议 |
|---|---|---|---|
| 时钟/电源 syscon 碎片 | 40 | `iocfg_lt/lm/lb/bl/rr/rb/rt`、`topckgen_ao`、`topmisc`、`mcupm_sram0..3` | 上游 dts 不存在，删 |
| 调试/追踪（DFD/ETM/CTI） | 35 | `dbg_apmcu_mp0`（19 个实例）、`dbg_etr`、`dbg_funnel`、`dfd`、`bus_dbg-v2`、`hw_dbg` | 删，或转 coresight |
| MET / 性能监控 | 12 | `met_emi`、`met_res_ram`、`dvfsrc-met`、`mbist*`、`infra_mbist` | 删 |
| 调制解调器（CCCI/CLDMA） | 22 | `apcldmain*`、`mdcldma*`、`md_ccif*`、`ccci_*`、`mddriver` | 无 modem 需求则删 |
| 摄像头/ISP 子块 | 45 | `cam1..3`、`cam_*`、`cama_*`、`camb_*`、`seninf*`、`camsv*`、`ccu`、`camera_af_lens` | 二期再做 |
| 显示子块 | 12 | `dispsys`、`mmsys_config`、`mtk-drm-gateic-drv` | 随 DRM 重写 |
| 音频 PCM/DAI | 40 | `mt_soc_pcm_dl1`、`mt_soc_pcm_voice_md1`…、`mt_soc_dai_*` | 整体重写 |
| TrustZone / TEE | 8 | `trustonic,mobicore`、`microtrust,utos`、`trustkernel,tkcore`、`masp`、`dxcc_sec` | 删或接 OP-TEE |
| 其它厂商私有 | ~150 | `fpsgo`、`ged`、`gpufreq`、`pbm`、`power_gs`、`low_battery_throttling`、`mtk_ctd`、`rt-pd-manager`、`mcupm_*` | 按需删/写 |

---

## 5. 结论

1. **MT6765 在 6.12 远不是「零支持」**：397 个字符串里 30 个精确命中，且 56 个节点带 mainline 兜底串，**G1 的 15 项里 13 项开箱可用**——串口、topckgen/apmixedsys/infracfg、pinctrl、pwrap、MT6357、regulator、mt6779-mmc、GICv3、sysirq、systimer、arch timer、wdt（兜底）。
2. **G1 唯一真缺口是电源域 `mt6765-scpsys`**（约 200 行：一条 of_match + 一份域表头文件）。其次是 `mt6357-rtc` 一行、`mt6765-wdt` 的精确 data。
3. **中等缺口（需小改，2–4 工作量）**在总线与外设：`i2c-mt65xx`（单串，必须改）、`mtk-smi`（common+larb+bwc）、`mtk_iommu`（m4u）、`mtk-cmdq-mailbox`（GCE）、`mtk-devapc`、`auxadc_thermal`、`pwm-mediatek`、`rtc-mt6397`、`mt6765-disp-*` 全套 DDP 组件、`mtk_dsi`/`mtk-mipi-dsi`。做完 ≈ 板子起、能存、能点屏，约 1–2 周。
4. **大缺口（需新写，5 工作量）**：摄像头 ISP、音频 AFE、consys(WiFi/BT)、usb20、dvfsrc/EMI、充电与电量计、GPU 变频。这些不是「补 compatible」，是重建子系统。
5. **两个隐蔽陷阱**：
   - `mediatek,mt6765-mmsys` 在 6.12 已被**时钟驱动**占用（`clk-mt6765-mm.c:65`），显示侧若照抄该串，只会 probe 到时钟、屏幕静默不亮 → 显示入口必须换名（如 `mt6765-disp-mmsys`）。
   - 判定必须按 **OF 逐串 fallback**：只按单行解析会误判 `infracfg`、`wdt`、`systimer`、`uart` 四类为「缺失」。
6. **并发**：写作期间工作区已被其他 agent 改动（§1.3），`mt6765-wdt`/`mt6765-mmc`/`mt6765-gce`/`mt6765-power-controller`/`mt6765-m4u` 已有补丁在飞，**开工前先 `git status` 对账**。

---

## 附录：可复现的检索命令

```bash
# 1) 抽出 dts 全部 compatible（434 条节点级 / 397 去重，支持跨行列表）
python E:/dandelion-6.12/scripts/extract_compat.py

# 2) 全树抓 of_device_id 字面量（14485 条 .compatible = "…"）
bash /mnt/e/dandelion-6.12/scripts/extract_ofmatch2.sh

# 3) 聚合判定（已支持 / 仅源码出现 / 完全没有）
python E:/dandelion-6.12/scripts/aggregate.py

# 4) 关键驱动 match 表快照
bash /mnt/e/dandelion-6.12/scripts/dump_g1.sh    # 起机相关
bash /mnt/e/dandelion-6.12/scripts/dump2.sh      # pmdomain/iommu/gce/spmi/thermal
bash /mnt/e/dandelion-6.12/scripts/dump3.sh      # usb/显示/编解码/音频
bash /mnt/e/dandelion-6.12/scripts/dump4.sh      # timer/dvfsrc/gauge/uart 节点
```

产物：`scripts/compat_nodes.json`、`scripts/compat_uniq.json`、`scripts/agg.json`、`scripts/agg_report2.txt`（30 个精确命中 + 364 个未命中的全清单）、`scripts/multi.txt`（56 个双串节点）。
