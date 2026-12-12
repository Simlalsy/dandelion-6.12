# 真机 DTB 事实（来自 boot.img 反编译）

来源：`E:\dandelion-6.12\out\boot-unpack\dtb`（AOSPA 17 正在用的 boot.img 里那颗 dtb，125 KB）
反编译：`E:\dandelion-6.12\out\stock-decompiled.dts`（4,751 行）

> 注意：这是**联发科 vendor 命名风格**的 DT（`mediatek,msdc`、`mediatek,sleep`、`mediatek,mt6758-uart`），
> 与 mainline 6.12 的 compatible 不同。它的价值是**确认真实硬件参数**，不是直接复用。

## 1. 内存

```
memory { device_type = "memory"; reg = <0x00 0x40000000 0x00 0x20000000>; };   // 512 MB 占位
```

真机实际 6 GB（`dmesg: Memory: 6009048K/6209828K`，cmdline `androidboot.ddrsize=6`）。
→ **说明 LK 会在启动时改写 memory 节点**。我们的 dts 应写真实值 `<0 0x40000000 0 0x180000000>`。

## 2. ramoops（崩溃日志，首启的关键观测手段）

```
ramoops@b0000000 {
    compatible = "ramoops";
    reg = <0x00 0xb0000000 0x00 0x400000>;   // 4 MB @ 0xb0000000
    record-size  = <0x40000>;   // 256 KB
    console-size = <0x100000>;  // 1 MB
    pmsg-size    = <0x100000>;  // 1 MB
};
```

⚠️ 与 recovery 的 cmdline（`ramoops.mem_address=0x47c90000`）**不一致** —— 以 dtb 为准：
**0xb0000000，4 MB**。我们的 `dandelion.dts` 必须带这个保留内存节点，否则首启 panic 后无从取证。

## 3. eMMC（msdc0）

```
msdc@11230000 {
    reg = <0x00 0x11230000 0x00 0x10000>;
    interrupts = <0x00 0x4f 0x08>;          // GIC_SPI 79, LEVEL_HIGH
    bus-width = <0x08>;
    max-frequency = <0xbebc200>;             // 200 MHz
    cap-mmc-highspeed; mmc-ddr-1_8v; mmc-hs200-1_8v; mmc-hs400-1_8v;
    no-sd; no-sdio; non-removable; bootable;
    status = "okay";
    vmmc-supply = <...>;
    // pinctl: default / hs400 / hs200 / register_setting 四组 pinmux
};
```

并行的还有一个 `msdc0_top@11cd0000`（compatible `mediatek,msdc0_top`）——
mainline `mtk-sd` 用第二个 reg `<0 0x11cd0000 0 0x1000>` 覆盖它。

## 4. 串口

```
serial@11020000 { reg = <0x00 0x11002000 0x00 0x1000>; compatible = "mediatek,mt6758-uart","mediatek,mt6577-uart"; };
serial@11030000 { reg = <0x00 0x11003000 0x00 0x1000>; ... };
aliases { uart0 = "/serial@11020000"; uart1 = "/serial@11030000"; };
```

→ **UART0 物理地址 0x11002000**，`compatible` 回退到 `mt6577-uart`，6.12 的 `8250_mtk` 直接支持。
控制台 921600n8。

## 5. PMIC / pwrap

```
pwrap@1000d000 {
    compatible = "mediatek,mt6765-pwrap","syscon";
    reg = <0x00 0x1000d000 0x00 0x1000>;
    interrupts = <0x00 0xb3 0x04>;          // GIC_SPI 179, LEVEL_HIGH
    clocks = <...>; clock-names = "spi\0wrap\0ulposc";
    main_pmic { compatible = "mediatek,mt6357"; ... };
};
```

→ 与 rabbit 的 `mt6765.dtsi` 完全一致，6.12 的 `mtk-pmic-wrap` 支持 `mt6765-pwrap`。

## 6. 电源管理

vendor 侧用 `sleep@10006000`（`mediatek,sleep`）+ `scpsys`，
mainline 对应 `scpsys: clock-controller@10006000` + `spi/power-controller`（`mediatek,mt6765-power-controller`）。

## 7. 其它

- `chosen.bootargs` 原文含 `console=ttyS0,921600n1`、`androidboot.hardware=mt6765`、`maxcpus=8`
- `msdc1`（SD 卡）：`cd-gpios`，热插拔
- 顶层有 `msdc2/msdc3`（未启用）、`usb_sif@11210000`、`msdc0_pad_macro`、`msdc1_pad_macro`
