# T134 真机进展：纯内存有界 printk uplink 打通，Android 13 桌面仍未到达

**记录日期：** 2026-12-22（UTC+8）。**对象：** dandelion（Redmi 9A，MediaTek MT6765）的 Linux 6.12 Android 13 bring-up。**结论：** T134 在真机上的主要成果是**有界、可校验的日志回传**，不是系统启动完成：真实硬件日志第一次直接记录了 second-stage init、SELinux、`ueventd`/`logd` 启动以及随后 `init_user0` 链的失败。项目目标仍是 Android 13 可操作桌面；本轮没有达到桌面，也没有修复 `init_user0`。

## English abstract

**Status.** The target remains an operable Android 13 desktop on Linux 6.12; it has not been reached. T134 is an observability milestone, not a boot completion. Device work is authorized only for a boot prefix, with a fresh one-time identity and durable host marker for each run. After a successful run the device is restored to the #118 pure-RAM display baseline (SHA-256 `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`); recovery/vbmeta remain unchanged. Battery was 93%, and the device is currently left in its original recovery. Raw hardware logs are private and are not part of the repository.

**Progress path.** T125 produced the first real-hardware success record in this path using PIO_ONLY plus the MT6765 TPHY device-session-bit fix; the hidden localization bug in host PS5.1 `pnputil` parsing was also fixed. Earlier T120 E06 and T121 E03 iterations preceded it. T130 integrated PIO_ONLY, TPHY and the patched runtime DTB into the isolated Android/COW kernel. T131 validated automatic return with a gate-only stub on hardware. T132a short-tested the real `second_stage`. T133 added the one-shot in-kernel return timer `/dev/t133_return`, with parent soft-kill disallowed as the return mechanism, and let the full real init run under its original policy until automatic recovery succeeded; it produced no new log. Consumed markers such as T120 and T131 are retained permanently together with T134's.

**T134 design and evidence.** The final T134 driver is a bounded in-memory printk uplink. Real second-stage init retains the stock SELinux policy load and enforcing mode. No policy is modified, no expdb/mrdump is triggered, and no parent process bypasses SELinux. After GO the parent userspace stays silent. When the kernel timer expires, the kernel facility uses the already-open `ttyGS0` through `tty_kopen_shared` and `tty->ops->write` to send bounded CRC frames. It snapshots the tail 192 KiB of printk (140724 B actually captured), hex-encodes each 256 B chunk, sends `LOG_BEGIN` through `LOG_END`, and calls `kernel_restart("recovery")`. Older MRDUMP/expdb experiments were retired and are absent from the final kernel. In QEMU the real #134 kernel delivered a 30453 B frame with verified CRC, and the COW8 synthetic base disk remained unchanged. Host PS5.1 checks passed: collection total 36/785 and CLI forwarding 37/792.

**Final hardware record.** The local evidence is `out/t134-observability/hardware-run/success-record.json` (not committed). The host exited 0. One-time identity `DAND134OBSLOG` has a consumed durable marker at `E:\9a\work\t134-host\T134-DAND134OBSLOG.go.consumed`, retained permanently. The KO full frame is 140724 B; standard CRC-32 is `0x968da9b8` (kernel `crc32_le` without final XOR: `69725647`); raw SHA-256 is `8aab470f3722efd79d6de7e8b8ead2d7c282b8450f6010786622b3d8e384c303`; the host ASCII capture is 282058 B.

**What the real log directly establishes.** Linux 6.12.97 #134 boots; the T119 COW snapshot sequence is established; real `/system/bin/init` enters second stage; SELinux `Loading SELinux policy` with `enforcing=1` is observed; real `ueventd`/`logd` startup is observed through about 10.58 s. The `init_user0` chain then fails: `vdc --wait cryptfs init_user0` returns status 25, vold logs `Version mismatch, expected 1 got …`, and init Exec service reports status 25, rebooting to recovery with reason `init_user0_failed`. Setting the bootloader message fails because `/dev/block/platform/bootdevice/by-name/para` is absent from the isolated namespace. The child init's attempt to reboot does not make the outer supervisor exit. The 20 s authorization kernel timer independently takes over at log time about 27.614 s, delivers the complete frame to the host, and the device automatically returns to recovery. `Version mismatch` and `init_user0` are the next diagnostic focus; no root cause is asserted beyond these observations. COW protection, read-only physical storage and fresh authorization still have to be maintained on the path to a desktop.

## 项目状态、授权与恢复

- **目标未变，仍未到桌面。** 目标是在 Linux 6.12 上运行 Android 13 的可操作桌面。T134 证明的是真机上的内核观测与自动回程闭环，不是 Android 启动完成，也没有证明图形界面、Zygote、SurfaceFlinger 或桌面可用。
- **写盘范围受限。** 设备在授权下仅写 `boot` 前缀。每次试验使用新的一次性身份及主机侧耐久 marker；已消耗的 marker 永久保留，不删除、不重置、不重放。
- **成功后的设备状态。** 测试成功后恢复 #118 纯 RAM 显示基线，基线 SHA-256 为 `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`。`recovery`、`vbmeta` 未修改，电池电量 93%，当前设备留在原 recovery。恢复显示基线或自动回到 recovery 都不等于完成了 Android 用户空间启动。

## 从 T125 到 T134：先建立可控回程，再取得真机日志

| 轮次 | 本轮进展概述 | 本地成功记录（未提交） |
|---|---|---|
| **T125** | 本轮真机首先取得成功记录：使用 `PIO_ONLY` 与 MT6765 TPHY 设备会话位修复，并修复旧主机隐藏的 PS5.1 本地化 `pnputil` 解析 bug。此前已经历 T120 E06、T121 E03 等迭代。 | `out/t125d-hostfix/success-record.json` |
| **T130** | 将 `PIO_ONLY`、TPHY 和修补后的运行时 DTB 整合进隔离的 Android/COW 内核。 | — |
| **T131** | 以 gate-only stub 在真机上完成自动返回验证。 | `out/t131-gate-only/hardware-run/success-record.json` |
| **T132a** | 对真实 `second_stage` 做短试。 | `out/t132-short-init/hardware-run/success-record.json` |
| **T133** | 增加一次性内置内核延时回程 `/dev/t133_return`，禁止以父进程软杀作为回程手段。完整真实 init 按原策略运行并成功自动 recovery，但**没有取得新日志**。 | `out/t133-enforced/hardware-run/success-record.json` |
| **T134** | 在 T133 回程基础上加入纯内存有界 printk uplink，真机最终取得有 CRC 校验的完整日志帧并自动回 recovery；仍未到达桌面。 | `out/t134-observability/hardware-run/success-record.json` |

T120、T131 等旧 marker 已经消耗并永久保留；T134 也使用独立的新身份和新 marker，不复用旧授权记录。上表的 `out/…` 仅是本地私有证据索引，不随本次 Git 发布。

## T134 设计：让内核设施独立完成有界回传

T133 已经能自动回到 recovery，但子 init 发起重启并没有让外层监督者退出，也没有留下可用的新日志。T134 因此不依赖父用户态执行回程，也不从父进程绕过 SELinux，而是把**到期控制与日志上行都放到内核设施中**：

1. **保持真实 Android init 的原策略。** 真实第二 stage init 保留原厂 SELinux 策略加载与强制模式（`enforcing=1`），不修改策略。最终方案不触发 expdb/mrdump，也不使用父用户态突破 SELinux。收到 GO 后父用户态保持静默，随后由内核设施向既有已打开的 `ttyGS0` 写入诊断数据。
2. **到期后在既有 `ttyGS0` 上发有界 CRC 帧。** 内核一次性定时器到期后，经 `tty_kopen_shared` 取得既有已打开 `ttyGS0` 的共享 tty 引用，再通过 `tty->ops->write` 输出。输出带超时边界，并在发送完成后检查待发送数据是否排空。
3. **只从 RAM 取有界尾部并自动回 recovery。** 内核先抓取 printk 的尾部，上限 192 KiB；本次实际取得 140724 B。数据驻留在 RAM，按每 256 B 分块编码为十六进制行，以 `LOG_BEGIN`…`LOG_END` 帧界定并附 CRC；发送完成后调用 `kernel_restart("recovery")`，不依赖父进程存活或被软杀。

最终集成的是这一**纯 RAM 有界版驱动**。早期 MRDUMP/expdb 方向已经弃用，没有进入最终内核；它们的实验文本不属于本次公开的最终驱动。

## 证据一：QEMU 验证真实 #134 内核路径

- 真实 `#134` 内核在 QEMU 中成功交付 **30453 B** 帧，CRC 核对通过；`COW8` 合成基盘未发生变化。这证明相同内核代码的抓取、编码、CRC 和回程路径可在该合成环境工作，不能替代真机证据。
- 主机 PS5.1 采集与转发检查通过：**采集总 36/785，CLI 转发 37/792**。这是主机侧协议与转发验证，不与真机日志计数混算。

## 证据二：T134 真机最终记录

最终真机证据位于本地未提交的 `out/t134-observability/hardware-run/success-record.json`。主机退出状态为 **0**；本次使用新的一次性身份 `DAND134OBSLOG`。对应的主机耐久 marker `E:\9a\work\t134-host\T134-DAND134OBSLOG.go.consumed` **已消耗并永久保留**，不进入 Git，也不应再次使用。

| 公开摘要项 | 最终记录值 |
|---|---:|
| printk 尾部抓取上限 | 192 KiB |
| 十六进制编码分块 | 每 256 B |
| KO 完整帧 / 实际快照 | **140724 B** |
| 标准 CRC-32 | **`0x968da9b8`** |
| 内核 `crc32_le`（未作最终异或） | **`69725647`** |
| raw SHA-256 | `8aab470f3722efd79d6de7e8b8ead2d7c282b8450f6010786622b3d8e384c303` |
| 主机 ASCII 采集 | **282058 B** |

本页只保留脱敏摘要哈希、长度、计数和必要的通用诊断消息。原始内核日志只保存在本地私有位置，不提交原文、不做逐行转录，也不披露其中的设备标识。

## 证据三：真机日志直接说明了什么

以下只摘录诊断含义或已脱敏的通用消息，不包含原始日志全文。时间是内核日志相对秒数，不是墙钟；事件按可见顺序列出，不能把相邻出现自动当作因果证明。

| 日志中的直接观察 | 可支持的结论 |
|---|---|
| Linux `6.12.97` `#134` 真实启动 | 回传来自真实硬件上运行的最终 `#134` 内核，而不是 QEMU 或旧内核。 |
| T119 COW 快照序列建立 | 最终真机仍建立 T119 COW 快照序列；今后仍须保障 COW 与只读物理存储，日志回传能力不能替代这些保护。 |
| 真实 `/system/bin/init` 进入 second stage | 执行的是真实 Android init 的第二阶段，不是仅供日志输出的 stub。 |
| `Loading SELinux policy` 且 `enforcing=1` | 原厂 SELinux 策略被加载并处于强制模式；成功回传没有靠关闭强制模式或改写策略取得。 |
| `ueventd`、`logd` 等真实启动，日志持续到约 10.58 s | 这些是真实 Android 用户态守护进程的启动记录，不是合成替身；启动记录不等于服务功能完整或桌面就绪。 |
| `vdc --wait cryptfs init_user0` 返回 status 25；vold 记录 `Version mismatch, expected 1 got …`；init Exec service 返回 status 25，记录以 `init_user0_failed` 为原因重启到 recovery | `init_user0` 链在真实用户态启动后失败，是当前最直接的新诊断入口。省略号是有意保留的脱敏，不能据此补写实际版本号或密钥状态。 |
| 设置 bootloader message 失败：`/dev/block/platform/bootdevice/by-name/para` 在隔离命名空间中不存在 | 这是设置启动消息的尝试失败，不表示成功写入了 `para`，也不表示错误原因已经传到 bootloader。 |
| 子 init 尝试为重启采取动作，但外层监督者没有因此退出 | 子用户态的重启尝试没有使外层监督者退出，因此仍需要内核独立定时器保证回程与日志交付。 |
| 20 s 授权内核定时器在日志时间约 27.614 s 独立接手；主机完整收帧后，设备自动回到 recovery | 即使 `init_user0` 链失败、父用户态没有按预期退出，内核设施仍在到期后独立完成了有界日志交付与回程，硬件端到端闭环成立。 |

**诊断边界。** `Version mismatch, expected 1 got …` 与 `init_user0` status 25 是本轮日志直接揭示的失败链，也是下一步首要诊断对象。现有证据不足以给出版本不匹配或 `init_user0` 失败的确定根因；不能据此声称密钥已损坏、SELinux 已被绕过或用户存储已修复。T134 的贡献是第一次在真机上直接取得可校验的启动日志，把这份此前拿不到的证据带回主机。

## 边界与下一步

1. **先查 `Version mismatch` 和 `init_user0`，不预设根因。** 以 T134 的真实私有日志为首要依据，先核对 `Version mismatch, expected 1 got …` 的上下文，以及 `init_user0` 从 `vdc`、vold 到 init 的失败链，再决定下一步最小诊断。当前不把任何单一解释写成结论。
2. **继续保障 COW、只读物理存储与新授权。** T134 只增加纯内存有界观测与内核回程，不等于放宽了 COW 或物理存储只读边界，也不是新的写入许可。后续真机步骤仍须逐次获得授权，每次使用新的一次性身份和耐久 marker，仅按授权范围写 `boot` 前缀，并核验恢复状态；旧已消耗 marker 永久保留。
3. **观测成功不等于启动成功。** T134 已证明真机上真实 init 运行到 `init_user0` 失败并能自动回 recovery，且完整校验帧可独立回传；它没有证明 `init_user0` 已解决、Android 用户空间已完整启动、图形界面可用或桌面可操作。目标仍是 Android 13 可操作桌面，当前未达到。

## 随报告公开的增量补丁

以下为本轮关键公开源码文本，均为对应 bring-up 树的增量补丁，不是可一次应用到上游内核的完整系列：

- [`t119-mmc-read-only.patch`](../patches/t119-mmc-read-only.patch)：MMC 块设备只读限制及对非 READ 请求路径的拒绝。
- [`t119-mmc-command-guard.patch`](../patches/t119-mmc-command-guard.patch)：在 MMC 请求下发前拦截写入、擦除及危险配置切换等命令，作为只读策略的底层保护。
- [`t125-tphy-device-active.patch`](../patches/t125-tphy-device-active.patch)：MT6765 TPHY 的 USB device 模式设备会话位处理，对应 T125 的 TPHY 修复。
- [`t133-kernel-return.patch`](../patches/t133-kernel-return.patch)：一次性 `/dev/t133_return` 延时内核回程，最终调用 `kernel_restart("recovery")`。
- [`t134-memory-uplink.patch`](../patches/t134-memory-uplink.patch)：在 T133 回程中集成最终纯 RAM 有界 printk uplink、CRC 帧和发送后恢复。最终驱动不包含已弃用的 MRDUMP/expdb 实验。

本报告与上述五份补丁文本可公开；`out/` 的原始硬件日志、串口采集、解码私有日志、expdb 私有镜像、完整 `vmlinux`/boot 二进制、已消耗 marker 及构建产物均不得随提交发布。
