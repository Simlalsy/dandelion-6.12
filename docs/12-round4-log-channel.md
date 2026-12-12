# 第 4 轮：日志通道（2026-12-12 晚）

## 发现的问题

1. **我们编的 6.12 内核根本没开 pstore**：`.config` 里是 `# CONFIG_PSTORE is not set`。
   这解释了之前几次"写了标记却读不到"——那些机制背后压根没有驱动在跑。已补上
   `PSTORE` / `PSTORE_RAM` / `PSTORE_CONSOLE` / `PSTORE_PMSG` / `PSTORE_BLK`。

2. **内存保留区做日志通道在结构上不成立**。recovery 自己一启动就执行：

   ```
   [0.085654] ramoops: using module parameters
   [0.092832] console [pstore-1] enabled
   [0.092908] ramoops: attached 0xe0000@0x47c90000, ecc: 0/0
   ```

   它把 ramoops 挂到同一个 `0x47c90000` 并立即启用 console —— **只要为了读日志而进 recovery，
   6.12 留在那里的东西就被覆盖干净**。`/sys/fs/pstore/` 是空的，正是这个原因。

3. **expdb 里的"pstore 原始区"是旧快照**：头四字节后跟着 `1796614861.525946`（约 12 月 6 日），
   不是本次启动产生的内容。

## 已做的改动

- `dandelion.dts` 增加 `reserved-memory/ramoops@47c90000`（compatible = "ramoops"，
  0xe0000 保留，record 0x20000 / console 0x60000 / pmsg 0x20000）
- 打开 `CONFIG_PSTORE_BLK`，准备把日志落到 **`ffu` 分区**（`/dev/mmcblk0p6`，8 MB，全零，
  recovery 从不碰）—— 这是唯一能跨重启保留证据的位置
- 新增脚本：`scripts/build-612-pstore.sh`、`scripts/build-612-pstoreblk.sh`

## 实验结果

T27 = 6.12（PSTORE_BLK）+ 我们的 dandelion.dts + 官方 ramdisk，cmdline 带
`pstore.backend=pstore_blk pstore.blkdev=/dev/mmcblk0p6 panic=10`。

刷入后启动失败，回 recovery 读 `ffu`：**全零，什么都没写进去**。

含义：kernel 要么没跑到 pstore_blk 初始化，要么没有 panic（是卡死而非崩溃），
要么 pstore_blk 没能绑上块设备。目前无法区分这三种。

设备已恢复官方镜像（`sys.boot_completed=1`）。

## 下一轮该做什么（优先级）

1. **先证明"6.12 到底有没有执行第一条指令"**。这是所有后续工作的前提。可行手段：
   - 用**秒表测重启时刻**：LK 卡死 vs 内核跑了一段再被看门狗复位，耗时不同
   - `pstore_blk` 的 `blkdev` 用分区名而非路径（`mmcblk0p6`），并确认它是否注册成功
     —— 需要能看到 `/sys/module/pstore_blk/parameters/blkdev`
   - 最可靠：**焊 USB-TTL 走 UART**（LK 的 cmdline 里 `console=ttyS0,921600n1` 已经配好，
     板上有 UART 焊盘），这是唯一不依赖内核自身健康状态的通道
2. 若能确认内核在跑，就按 6.12 的 bring-up 顺序排查：head.S → 早期页表 → `start_kernel`
3. 参考 anvil（MT6762 在 5.10 GKI 上跑 Android 的先例）的 dts 与 config 差异

## 已确立的可靠基线（下一轮直接用）

- **能启动的组合**：自编内核 + **官方 dtb + 官方 ramdisk + 官方 cmdline**（T22 已验证）
- 官方外围件已解包在 `out/official-unpack/{kernel,dtb,ramdisk}`
- 打包参数：header v2 / page 2048 / base 0x40000000 / kernel 0x00080000 / ramdisk 0x11b00000 /
  tags 0x07880000 / dtb 0x07880000
- 刷机只能走 recovery：`adb push` 到 `/cache` → `dd` 到 `/dev/block/by-name/boot`
