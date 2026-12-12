# 启动链路真相（2026-12-12 晚，决定性证据）

## 一句话结论

**DTB 必须逐字节保持原厂，任何重新编译的 DTB 都可能让 LK 崩溃——内核根本没被加载过。** 之前的"内核起不来"有相当一部分是这个原因造成的假象。

证据来自 `blossom-4.19-universal` 的 README 与构建脚本，以及我自己导出的 LK 实际 DT。

## 证据 1：别人踩过的坑（权威来源）

`blossom-4.19-universal/README.md`：

> **Important: base DTB**
> The DTB produced by this tree **can crash LK on real hardware**. The build and release packages therefore use the known-good 1020 base DTB (`126,985 bytes`, `sha256 333cf70ce8cf…`). A copy is kept in `build-tools/refs/1020boot.dtb`; `build_sashimi.sh` falls back to it when the external reference is missing.
> **Do not package a freshly built `mt6765.dtb` into a boot image.**

`build-tools/build_sashimi.sh` 里的对应代码：

```sh
# NOTE: the DTB produced by this tree does not boot on this unit (LK crashes while
# loading it).  The known-good DTB is the one from the 1020 stock boot image.
REF_DTB="${REF_DTB:-$HOME/kernel-oc/logs/refs/1020boot.dtb}"
```

## 证据 2：我自己踩的坑（T12b 实验）

**原厂内核 + 我改过的 DTB（只加了一个 reserved-memory 节点 + 改了 chosen/bootargs）→ 同样的循环重启。**

原厂内核本身能正常启动（T0 已验证），所以问题只能出在 DTB。这直接证实了上面的警告。

## 证据 3：LK 到底对 DT 做了什么（实测导出）

从 recovery 里导出 `/sys/firmware/fdt`（LK 处理完交给内核的 DT）：

| 项目 | boot.img 里的 DTB | LK 交给内核的 DT |
|---|---|---|
| 大小 | 127,278 字节 | **289,918 字节** |
| store sha256 | `b0f38c07b3a486a9…` | — |
| `memory` 节点 | `<0 0x40000000 0 0x20000000>`（512 MB，占位值） | `<0 0x40000000 1 0x80000000>`（**6 GB，LK 补的**） |
| `reserved-memory` | 只有 `ramoops@b0000000` | 多了 `mblock-1` … `mblock-14` |
| `chosen` | bootargs / kaslr-seed | 多了 `ram_console`、`log_store`、`atag,*` 一系列 MTK 专有属性 |

### LK 新增的、对我们最有用的 reserved-memory 块

```
mblock-11-ram_console { reg = <0x00 0x47c80000 0x00 0x10000>; no-map; compatible = "mediatek,ram_console"; };
mblock-12-pstore      { reg = <0x00 0x47c90000 0x00 0xe0000>; no-map; compatible = "mediatek,pstore"; };
mblock-13-minirdump   { reg = <0x00 0x47d70000 0x00 0x10000>; no-map; compatible = "mediatek,minirdump"; };
mblock-14-framebuffer { reg = <0x00 0x7ec50000 0x00 0xfb0000>; no-map; compatible = "mediatek,framebuffer"; };
```

**`mblock-12-pstore` 就是我需要的日志区**：`0x47C90000`，896 KB，带 `no-map`。
LK 已经替内核保留好了，所以**不需要改 DTB** 就能安全地往这里写。

### LK 拼 cmdline 的方式

`chosen/bootargs` = LK 自带基座 + boot.img 头里的 cmdline。
在导出的 DT 里能清楚看到 `bootopt=64S3,32N2,64N2`（来自 boot.img）被拼接进了那串长 bootargs。

→ **cmdline 走 boot.img 是有效的；写进 DT 是多余且危险的。**

### LK 自带的基座字符串（原厂内核 bootargs 的真实来源）

```
console=tty0 console=ttyS0,921600n1 vmalloc=400M slub_debug=OFZPU page_owner=on
swiotlb=noforce androidboot.hardware=mt6765 maxcpus=8 loop.max_part=7
firmware_class.path=/vendor/firmware
```

注意 `page_owner=on`、`slub_debug=OFZPU` —— 这两个调试项会让内核极慢，但原厂内核能扛。

## MTK RAM console 的完整内存布局（从 expdb 里的原厂日志挖出）

```
RAM_CONSOLE using SRAM
RAM_CONSOLE start: 0x10DC00, size: 0x800, sig: 0x43474244
RAM_CONSOLE sram_plat_dbg_info_addr:0x10E400, size:0x200
RAM_CONSOLE sram_log_store_addr:0x10E700,     size:0x100
RAM_CONSOLE mrdump_addr:0x10E800,             size:0x1400
RAM_CONSOLE dram_addr:0x47C80000,             size:0x10000
RAM_CONSOLE pstore_addr:0x47C90000, pstore_size:0xE0000
           pstore_console_size:0x40000, pstore_pmsg_size:0x10000
RAM_CONSOLE mrdump_mini_header_addr:0x47D70000, size:0x10000
kedump add: SYS_PSTORE_RAW[1] e0000/e0000@1a00
```

最后一行是关键：**LK 每次启动都会把 `0x47C90000` 这 896 KB 原样写进 expdb**。

## 由此确定的工作规则

1. **boot.img 里的 DTB：永远用 `E:\dandelion-6.12\out\stock.dtb`（sha256 `b0f38c07b3a486a9…`），不重编、不 fdtput、不加节点。**
2. **cmdline 只放 boot.img 头**（`make-bootimg.ps1 -Cmdline`），不写进 DT。
3. **日志写 `0x47C90000`**（`patches/mtk_ram_console_early.c`，`console_initcall` 注册），靠 LK 的 kedump 落到 expdb。
4. 6.12 的板级支持必须**适配 LK 处理后的 DT 结构**，不能指望自己重写的 dts 被 LK 接受。

## 仍然未解决的问题

**T11（原厂 DTB + 我们的内核）仍然循环重启。** 由于此时 DTB 已是逐字节原厂、cmdline 也走 boot.img，这不再是 DTB 问题——**是我们的 6.12 内核本身有问题**。

下一个决定性实验 T15：同一份原厂 DTB，换上带 `console_initcall` 早期 RAM console 的内核。
若 expdb 里出现 `MTKRC001`，说明内核至少跑到了 `console_init()`，日志里就有卡点位置；
若仍然没有，说明内核在 `console_init()` 之前就死了（`setup_arch` / 内存 / 入口）。
