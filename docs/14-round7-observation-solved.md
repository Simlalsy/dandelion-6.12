# 第 7 轮：观测通道打通（决定性突破）

> **2026-12-19 复核**：C1 的 4.19 panic→ramoops→expdb 对照仍然成立；但文末作为后续解法的 T31 进度梯把 `x0..x3` 启动参数改坏，不能用来判断 6.12 执行到哪一级。修正版 T32 的构建与取证见 [`16-t32-ladder-fdt-fix.md`](16-t32-ladder-fdt-fix.md)。本文“设备当前状态”与“本轮解法”是当时历史记录。
>
> **最终进展（2026-12-19 23:46 UTC+8）：** 观测问题已经解决并超越目标：T39 首次真机留下记录，T40 持久 initcall trace 精确定位 ARM PMU，T41/T42 逐项排除 PMU/CPU_IDLE，T44 用主 cmdline 的 ignore-unused 参数完成全部内核初始化，T45 真机进入 EL0 并成功执行自写静态 init、输出 `T45USER` 三标记后按设计 PID 1 panic/复位。当前结论、证据与限制见双语 [`17-bringup-report.md`](17-bringup-report.md) 和 [`README.md`](../README.md)；本文仅保留为无 UART 时代的观察方法档案。

日期：2026-12-14 晚。**前五轮"看不到内核输出"的僵局已解除。**

## 一句话结论

**日志通道一直是好的，缺的是"让 LK 认为上次崩溃过"的那个标记。**
我们的 4.19 vendor 内核自带 MTK mrdump，会写这个标记；6.12 没有，所以 LK 从不转储。

## 端到端证实（对照组 C1，全部实测）

C1 = `out/Image-419n24.gz`（T22 那个已验证能启动的 4.19）+ 官方 dtb + 官方 ramdisk
+ T22 原 cmdline + `rdinit=/nonexistent panic=0`。
镜像 `out/boot-c1-419-ctrl.img`，15,163,392 字节，sha256 `e914868d118731d3…`。

刷入 → 重启 → 进 recovery → 从 expdb 取出完整日志，解压后 9052 字节，结尾：

```
Kernel panic - not syncing: VFS: Unable to mount root fs on unknown-block(1,0)
SMP: stopping secondary CPUs
Kernel Offset: 0x1a61880000 from 0xffffff8010000000
PHYS_OFFSET: 0xffffffd740000000
```

日志里每个驱动都 probe 过（FTS/NVT 触摸 `nt36525b`/XINLI、eMMC 43 个分区全枚举）。
这个 panic 正是 `rdinit=/nonexistent` 的预期结果：init 执行失败 → 回落
`prepare_namespace()` → 挂 `root=/dev/ram` 失败 → panic。**对照完全成立。**

## 通道全链路（每一环都已实测）

```
内核 panic
  → pstore/ramoops 写 dmesg 记录（deflate 压缩）到 0x47c90000
  → MTK mrdump 在 SRAM 0x0010E800 写 cblock sig = "MRDUMP09"
  → 下次启动 LK 的 kedump 把 0x47c90000+0xe0000 原样拷进 expdb 偏移 0x1a00
  → recovery 里 dd expdb → 取出 → 解压
```

### 关键地址（全部来自实测，不是猜的）

| 项 | 值 | 来源 |
|---|---|---|
| pstore 区 | `0x47c90000` + `0xe0000` | LK `mblock-12-pstore`，`no-map` |
| ├ dmesg 子区 | `0x47c90000`–`0x47d20000`（`0x90000`） | mem_size − console − pmsg |
| ├ console 子区 | `0x47d20000` + `0x40000` | cmdline `ramoops.console_size` |
| └ **pmsg 子区** | **`0x47d60000` + `0x10000`** | cmdline `ramoops.pmsg_size` |
| mrdump cblock | **SRAM `0x0010E800` + `0x1400`** | `/chosen/mrdump,cblock` |
| ram_console | SRAM `0x0010DC00` + `0x800` | `/chosen/ram_console` |
| log_store | SRAM `0x0010E700` + `0x100` | `/chosen/log_store` |
| minirdump | `0x47d70000` + `0x10000` | `mblock-13-minirdump` |
| **atf-reserved（空闲信箱）** | **`0x47d80000` + `0x50000`** | `mblock-4-atf-reserved`，`no-map` |
| expdb 内 pstore 镜像 | 偏移 **`0x1a00`**，长 `0xe0000` | `kedump add: SYS_PSTORE_RAW[1] e0000/e0000@1a00` |

`/chosen/mrdump,lk` **不存在** → `mrdump_full_init()` 不执行 → `enabled` 字段一直是 0。
**LK 看到的只有 `sig="MRDUMP09"`，这就够触发转储。**
`/chosen/mrdump,ddr_rsv` = `"yes"`。

### 取日志的确切步骤

```sh
# recovery 里
dd if=/dev/block/by-name/expdb of=/tmp/expdb.bin bs=1048576
```
```bash
# WSL 里（bs=512，不要用 bs=1，9p 上极慢）
dd if=expdb.bin of=pstore-raw.bin bs=512 skip=13 count=1792   # 0x1a00 / 0xe0000
```
```python
# 记录格式：persistent_ram_buffer{ sig(4) start(4) size(4) data[] }
# data = "====<timestamp>-C\n" + raw-deflate 流
sig, start, size = struct.unpack('<4sII', raw[:12])
data = raw[12:12+size]
comp = data[data.find(b'\n')+1:]
log  = zlib.decompress(comp, -15)      # wbits=-15，raw deflate
```

## 必须更正的旧结论

| 旧结论 | 实际 |
|---|---|
| "expdb 是旧快照，LK kedump 只跑过一次" | **错。** C1 之后 expdb 出现了全新时间戳 `1797251442` 和 C1 的完整日志。kedump 会跑，条件是内核写了 mrdump 标记 |
| "recovery 一启动就把 pstore 证据全覆盖" | **只对 console 子区成立。** dmesg 子区不被 recovery 的 console 覆盖；C1 的 dmesg 记录完好取出 |
| "`panic=0` 时 logo 冻结 = 跑完了，循环 = 卡死" | **不可靠。** MTK 硬件看门狗没人喂就复位，`panic=0` 不保证冻结。用户实测 V0 也重启。**此判据作废，改用真实日志** |
| "6.12 的 `text_offset=0` 是致命差异" | **错。** 我们的 4.19（能启动）`text_offset` 也是 0，`flags` 同为 `0xa`（LE/4K/anywhere）。已排除 |
| "recovery 有 devmem 所以能读物理内存" | **错。** `command -v devmem` 有，但 `# CONFIG_DEVMEM is not set`、无 `/dev/mem`。`i2cget` 同理（`I2C_CHARDEV` 未开）|

## 仍然未知

**6.12 到底执行到哪一步。** T30（6.12 + 官方外围件 + 同 cmdline）刷入后 expdb 的
pstore 区**一字节未变**，仍是 C1 那份。两种可能未分开：
1. 6.12 死在 `device_initcall`（ramoops probe）之前 → 什么都没写
2. LK 转储后消费掉了 cblock 标记，T30 这次没触发转储

## 本轮的解法：pmsg 进度梯（不用刷 recovery 分区）

往 **pmsg 子区 `0x47d60000`** 写带合法 `DBGC` 头部的 8 字节标签。
recovery 的 ramoops 挂同一块区、同一套参数，头部合法就会暴露成
`/sys/fs/pstore/pmsg-ramoops-0`；pmsg 区 recovery 用户态基本不写，不会覆盖。

- `head.S`（MMU 未开，纯物理写）：写 `sig=DBGC / start=0 / size=64`，清零 8 槽，写 rung0 `"R0HEAD"`；
  另往 SRAM `0x0010E800` 写 `"MRDUMP09"` 让 LK 转储
- `drivers/misc/bringup_ladder.c`：各级 initcall 写 rung1..7
  （`R1ERLY`/`R2PURE`/`R3CORE`/`R4POST`/`R5ARCH`/`R6SUBS`/`R7DEVC`）

读到哪一级就知道死在哪一级之前。**不依赖显示、USB、LK 是否转储。**

## 可复用资产（本轮新增）

- `out/boot-c1-419-ctrl.img` — 已证实能跑完并留下日志的对照镜像
- `out/boot-t30-612-pstore.img` — 6.12 + 官方外围件 + 同 cmdline
- `out/Image-419reader.gz` — 4.19 + `CONFIG_DEVMEM=y`/`PROC_KCORE=y`、`STRICT_DEVMEM` 关
  （备用：若 pmsg 梯不够，可打包进 recovery 分区拿物理内存直读能力；
  recovery 分区已确认是标准 `ANDROID!` header v2 / page 2048，可重打包，
  部件在 `out/rec-unpack/{kernel,ramdisk,dtb,recovery_dtbo}`）
- 脚本：`E:\9a\work\{extract-c1-log.sh,decomp-c1.sh,analyze-t30.sh,install-ladder.py,build-612-ladder.sh}`

## 设备当前状态

boot = T30（6.12，循环重启）；recovery 正常可进。
恢复官方：`out/boot-t20-official.img`（sha256 `97d410d7…`，= 当前之前的官方状态）。
原始 Magisk+AOSPA boot 备份：`out/boot-backup-current.img`（sha256 `e0ea4088…`）。