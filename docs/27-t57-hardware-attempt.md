# T57 真机结果：完成一次授权尝试，T57 用户态证据未证实（2026-12-20）

## 结论与边界

**T57 的离线验证通过，真机测试没有取得可确认的 T57 执行证据，因此不能把本轮记作真机成功。** 实测取回的 `SYS_PSTORE_RAW` 活动控制台与上次 T56 成功日志逐字节相同，包含 T56 的 `T49DIAG … records=643` 和旧 panic，没有 `T57:`、`MOUNT`、`HOLD`、`ALIVE` 或本轮结果。取证脚本按设计拒绝旧记录，返回非零。设备已完整还原原厂 boot 并核对保护分区，手机停在 recovery。

**目前能确定的是**：T57 候选通过了布局、boot 载荷、交叉编译与四组 QEMU 回归，用户单独授权本次写入后，前缀/整分区回读正确；工具在重启后中止连接，176.4 秒后看到设备在 recovery，`ro.bootreason=reboot_longkey`；随后成功取回 expdb、立即还原。

**尚未确定的是**：T57 的 ARM64 PID 1 是否在手机上运行、五个 ext4 是否真机只读挂载、是否驻留超过 35 秒。本轮没有串口、画面、adb 或新鲜 pstore 记录来独立判定。可能只是“驻留的非 panic 记录未被 recovery 保留”，也可能是候选没有取得正常启动或提前停住；现有证据不足以在二者中选一个，更不能把 QEMU 的通过当作手机通过。**用户现场观察（测试结束后的反馈）：本轮出现黑屏，但背光仍亮，与 T56 类似。** 这是用户对手机的观察，不是工具摄像或显示测量。它说明设备并非全程不可见地断电，但仅凭黑屏/背光不能判定 T57 内核或用户态执行到哪一步：可能是正常驻留但没有保留日志，也可能在更早阶段停住；LK/面板遗留状态同样不能排除。此处不把现象当作软件成功的替代证据。

## 授权与写入前核验

- 用户单独选择授权本次 T57，并在场负责用硬件键返回 recovery。只允许写该候选的 boot 前缀、重启一次、取证和还原；授权没有扩展到再次刷写。
- 设备 recovery，root uid 0，电量约 99%。三分区基线：boot `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`（67,108,864 B）、recovery `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`、vbmeta `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`；`super` 前 274,432 B 摘要 `bc28ab1303fc64b9356268c01dd9b195c7c35e26bd14b043689d8658c6ee7786` 与开发前一致。
- 重新从设备备份完整 boot 至 `out/pre-t57-boot.img`，设备与电脑两边哈希均为原厂 `70b75d62…3bbaa80721`，长度 67,108,864 B。
- 镜像 `out/boot-t57-system-ro.img`：11,091,968 B（5,416 ×2,048），SHA-256 `df5be93ab3d65d577e7efec8b0e9546bfbe007684e4b9716057402b8fdd71aad`。设备 `/tmp/t57-boot.img` 哈希一致。内核与 T56 相同（gzip 10,954,039 B / `0x00a72537`），内嵌厂商启动 DTB 与板级 mainline FDT 未改；仅 ramdisk 从 5,260 B 变为 4,217 B、boot v2 ID 与相邻载荷位置相应更新。静态 ELF 8,488 B。

## 授权写入与计时

- 写入前设备 boot 仍原厂；仅写 `/tmp/t57-boot.img` 的 5,416 个块到 `/dev/block/by-name/boot`，`bs=2048 conv=fsync` 后 `sync`，`dd_rc=0`。读回前缀 SHA-256 为候选 `df5be93a…fdd71aad`；完整 boot 分区（新前缀 + 保留旧尾部）SHA-256 `44958f1a9d30a904a999bf428edb23c54e4ef503fee0b5298a0e3bd8f9ec1a28`，recovery/vbmeta 未变。
- `adb reboot` 开始于 12:45:48.548（+08:00），约 2.3 秒后 ADB 断开。工具按授权只重启一次，轮询上限 180 秒，12:48:44.9 左右重新看到 recovery，记录 176.4 秒。这是手动恢复后重新连上的时刻，**不是自动回连耗时或自动恢复证明**。
- recovery 状态：`ro.bootmode=recovery`、`ro.bootreason=reboot_longkey`，与手动长按恢复相符；当时 boot 回读仍为写入后的 `44958f1a…f9ec1a28`，保护分区哈希未变，`/sys/fs/pstore` 为空。

## 取证：新 expdb 与旧活动控制台

- 从 recovery 的 expdb 分区取回完整副本，经设备与 PC SHA-256 核对后保存 `out/expdb-after-t57.bin`：20,971,520 B，SHA-256 `43fee068fa3cd69d8db49892ac564cf2bba17de7704e8de927e0a0920c019f22`。这是私有原始日志，不发布到 Git。
- `out/t57-active-console-stale-t56.bin` 是从本轮 expdb 读出的 6.12 活动控制台：116,165 B、1,056 行，SHA-256 `26530b87f5727d613817be12c32ae9b0caca1d10292f3bcd5396f6360cd2220d`，与上轮 T56 成功日志逐字节相同。banner 是旧的 `#68 … Sun Dec 20 12:10:21 CST 2026`、旧 `T49DIAG: 9999 DONE records=643`、旧 `Attempted to kill init exitcode=0`。没有找到任何 `T57` 字符串或预期标记。该文件只能作为“取到旧快照”的证据，不能命名或引用为 T57 已执行日志。
- 旧日志解析器依赖 panic 结束来抓全部控制台，已增强为读取固定 0x40000 B 环形内存段并校验 `DBGC` 游标；`scripts/t57-console.py` 要求本轮专属 `T57: ENTER pid=1`、五个挂载/卸载、`INIT elf64=1`、`DONE mounted=5 init=1`、`HOLD pid=1` 与 `ALIVE`，没有旧日志就会明确报错。对 T57 实取快照运行返回 `console bytes 116165 lines 1056`、`no T57 PID 1 evidence in the active console`，符合实际，不强行通过。
- `SYS_PSTORE_RAW@0x1a00`、`SYS_RAMCONSOLE_RAW@0x1200`、`KEDUMP_CRC`、`SYS_MINI_RDUMP` 均与 T56 版本逐字节相同。r48 recovery 只暴露当前内核的 dmesg（4.19 版本），`/proc/last_kmsg` 0 B、`/proc/bootprof` 0 B，不能替代上一轮 6.12 的证据。

## LK 日志能证明什么

两份 expdb 的引导日志均有四处历史内核记录。T56 版本与 T57 版本对比如下（仅列出可以复核的字段）：

| 记录 | T56 取证时 | T57 取证时 | 判断 |
|---|---|---|---|
| `kernel real kernel_sz=0x00d4368d` | 恢复环境 32 MiB 内核；mode 2、reason 31 | 第一处未改动 | 历史恢复启动 |
| `kernel real kernel_sz=0x00a72537`、ramdisk 5,260、mode 0、reason 4 | T56 测试启动 | 同一物理位置未改动；全局仅这一处 0xa72537 | 不能当作 T57 本次加载证据 |
| 另一处恢复环境、mode 2、reason 31 | 旧日志位于约 `0x12f7e9b` | 区域 `0x12f7a00–0x139f200` 重写到新位置 `0x131cc91`，恢复内核 32 MiB、ramdisk 32,077,307，`reboot_longkey` | 本轮新增的是恢复启动日志 |
| `kernel real kernel_sz=0x00a72570`、ramdisk 5,260、mode 0、reason 4 | 历史 T55 记录 | 未改动 | 历史证据 |

- T57 沿用 T56 的 gzip 内核，故其大小也应为 `0x00a72537`，ramdisk 参数应为 4,217；**两份快照都只找到旧的 0xa72537 和旧的 5,260 或 recovery 的 32,077,307，没有找到 `(4217)` 或新的正常启动内核记录**。T57 未写入的旧证据不能冒充本次证据。
- expdb 是有限的循环转储，手动恢复后只保留最近状态；工具没有在手动长按复位前连续抓取串口或实时 LK 输出。因此“新快照未保留 T57 正常启动记录”不等于已证明 LK 没有加载 T57。恢复日志中 PStore/电池等历史错误同样不能归因给 T57。
- 无法把本轮与上一轮一样断言为“内核运行完成并成功驻留”。需要下一种取证策略（例如有界检查后主动留下可确认的退出/重启证据，或独立的早期持久标记），而不是重复盲刷或把旧日志改写为成功。

## 还原与最终设备状态

取证完成后从已验证的 `out/pre-t57-boot.img` 完整回写 boot（`bs=4M count=16 conv=fsync`, `sync`, `dd_rc=0`）。最终设备 recovery，boot `70b75d62…3bbaa80721`、recovery `4d39e59f…484bd551`、vbmeta `0038b749…7c76a606`、`super` 头部 `bc28ab13…c6ee7786` 均与测试前一致。本报告不构成新的刷写授权；手机保持原厂 boot/recovery。
