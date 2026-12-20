# T58 真机结果 · 五个 Android 逻辑分区只读挂载成功（2026-12-20）

**Redmi 9A（dandelion，MT6762G）上的 Linux 6.12 已能从真实 `super` 读取 Android 系统文件。** 诊断 PID 1 依次只读挂载并成功卸载 `system`、`vendor`、`product`、`system_ext`、`odm`，确认 `system/bin/init` 的 AArch64 ELF64 文件头符合预期，并读到 `init.rc` 的首字节。取证后已恢复原厂 boot，设备留在 recovery。

[T58 取证变体](28-t58-evidence-capture.md)和 [T57 常驻版](27-t57-hardware-attempt.md)共用同一段检查代码。T58 在检查完成、等待 2 秒后主动退出 PID 1，触发预期的内核 panic。本次证据确认了共用探针能在手机上执行。T57 那次启动是否执行了探针、是否持续驻留 35 秒，仍无直接证据。Android init 和 zygote 均未执行。

## 如何确定是本轮启动

恢复环境的 `/sys/fs/pstore` 为空。[控制台解析器](../scripts/t57-console.py)从 expdb 的 `SYS_PSTORE_RAW` 中取出 6.12 活动控制台，使用 `--capture-exit` 校验结果为 `PASS`，并用 `--save-local` 保留本地副本。两份原始记录仅供私下复核，未上传。

| 本地证据 | 大小 | SHA-256 |
|---|---:|---|
| `out/expdb-after-t58.bin` | 20,971,520 B | `10a066287f22f93392af12be74b3c4bbbb8b5fff049f6f9e5580a97d71e8b2e6` |
| `out/t58-console-t57-probe.bin` | 36,268 B，450 行 | `fac393b55c26df4fb329f3f55ac701178e26b9abcf9772e854fa8476df687e5d` |

两项证据相互印证。

- LK 新记录显示 `mode=0`、`reason=4`、`jumpK64`，内核长度 `kernel real kernel_sz=0x00a72537`，载入参数为 `booting linux @0x40080000, ramdisk @0x51b00000 (4242)`。三轮使用相同内核，区分它们的关键是 ramdisk 长度。T56 为 5,260 B，T57 候选为 4,217 B，T57 取回的旧快照中也没有本次的 4,242 B 记录。
- 本轮活动控制台出现完整的挂载、卸载与 `EXIT pid1 reason=diagnostic-complete after_s=2` 标记。[探针](../scripts/user-storage-init.c)沿用 `T57:` 前缀，只有启用 `T58_CAPTURE_EXIT` 才走这个退出分支。T57 取回的 116,165 B 控制台与 T56 相同，缺少上述标记。

## 内核与存储探针实测

内核为 `6.12.97-gf9211ef4472f-dirty … #68 SMP PREEMPT Sun Dec 20 12:10:21 CST 2026`。`T47FDT` 保留 284,225 B 的 bootloader FDT，展开内嵌的 32,157 B 主线 FDT。ramoops 使用 `0xd0000@0x47c90000`，ECC 为 0。下文时间均为内核启动后的秒数。

- 0.363151 s 看到 `T55: scpsys provider added`。`cam`、`isp`、`vcodec`、`disp` 均完成运行时关断。0.502258 至 0.505851 s，`mtk-iommu` 绑定四个 LARB。
- 0.510457 s 内核执行 ramdisk 的 `/init`。0.516219 s 出现 `T57: ENTER pid=1`，0.772407 s 出现 `LAYOUT confirmed=5`。探针已核对 `super` 容量、几何信息、主备元数据和五个 ext4 超级块。

探针对每个逻辑分区建立只读、限长、自动释放的 loop 映射，核对容量后用 `ro,noload,nodev,nosuid,noexec,nosymfollow,noatime` 挂载。五次均记录 `ro=1`，ext4 报告 `ro without journal`，五次 `UMOUNT` 均返回 `ret=0`。

| 分区 | 挂载时间 (s) | 容量 (B) | 512 B 扇区数 | `build.prop` | 卸载返回时间 (s) |
|---|---:|---:|---:|---:|---:|
| `system` | 0.777795 | 2,108,018,688 | 4,117,224 | 1 | 0.790417 |
| `vendor` | 0.796137 | 542,502,912 | 1,059,576 | 1 | 0.799677 |
| `product` | 0.804460 | 773,013,504 | 1,509,792 | 0 | 0.807110 |
| `system_ext` | 0.812100 | 446,107,648 | 871,304 | 0 | 0.814796 |
| `odm` | 0.819704 | 1,310,720 | 2,560 | 0 | 0.822280 |

表中时间取自 PID 1 的 `MOUNT` 和 `UMOUNT` 标记。以 `system` 为例，内核在 0.789023 s 记录 ext4 卸载事件，探针随后在 0.790417 s 报告 `UMOUNT system ret=0`。

`system` 挂载期间，0.784275 s 的 `INIT elf64=1` 表示 `system/bin/init` 的 ELF 魔数、位宽、字节序、架构和类型检查通过。0.787465 s 的 `INIT rc=1` 表示读到了 `system/etc/init/hw/init.rc` 的首字节。

表中 `build.prop` 的 1 表示读到普通文件首字节，0 表示该项检查未通过。探针在 `system` 挂载点下检查 `system/build.prop`，其余分区直接检查根目录的 `build.prop`，且禁止跟随符号链接。路径布局或符号链接均可能影响结果。仅凭 0 无法判定文件不存在或分区损坏。

## 诊断结束与复位风险

| 时间 (s) | 脱敏标记或事件 |
|---:|---|
| 0.823102 | `DONE mounted=5 init=1` |
| 0.823605 | `HOLD pid=1` |
| 2.824040 | `EXIT pid1 reason=diagnostic-complete after_s=2` |
| 2.824812 | `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000` |
| 2.843864 | panic 结束标记 |

从 `HOLD` 到 `EXIT` 相隔 2.000435 秒，符合诊断程序调用 `exit_group(0)` 的设计。本轮未见 Oops、BUG 或 ext4 错误。panic 尾部仍有 [T56 也出现过](26-t56-hardware-result.md)的 `pstore: backend (ramoops) writing error (-28)`，本轮活动控制台仍完整保留了探针结果。看门狗可能在 panic 后复位设备，只要 boot 里仍有候选镜像，就有重复启动风险。

## 本次授权、写入和恢复

用户单独确认“授权 T58 留证测试，我在场”，授权时列明了本轮候选的完整 SHA-256。写入前重新备份完整 boot，设备端与电脑端备份摘要一致。设备上暂存的候选也通过哈希核对。

| 本地文件 | 大小 | SHA-256 |
|---|---:|---|
| `out/pre-t58-boot.img` | 67,108,864 B | `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` |
| `out/boot-t58-system-ro-capture.img` | 11,091,968 B | `817b542e29278e6fa1b0acf4a9e388d1313bad319edab311a2b12b4582d4aec7` |
| `out/t58-init-capture.elf` | 8,376 B | `382c5dc98e1ef52d01c9b946903160a61a5738564074a195adffb92211bfd266` |
| `out/t58-system-ro-capture.cpio.gz` | 4,242 B | `6555b2112c569b4d20407d3b70507192c2d1b493eec7cc4138d0c08aa5f61784` |

默认配置重编的 T57 ELF 仍为 `e1f9090636e4d7a5953ef7896ef153f7e79c56c883155ac0a9c405d2a385a922`。两版的编译开关、镜像核对和 QEMU 回归见[构建记录](28-t58-evidence-capture.md)。

1. 本次仅覆盖 boot 前缀 5,416 个 2,048 B 块，`conv=fsync` 和 `sync` 均成功。回读前缀与候选 SHA-256 完全一致。保留原尾部的完整 boot 分区 SHA-256 为 `881011d02ef9f51607c2dc3a875b487abc5246f3f62a69b6ea2abb208bbbaff2`。recovery、vbmeta 摘要未变。
2. `adb reboot` 开始于 13:04:33.894（UTC+08:00），约 1.8 秒后断开。第 77.7 秒首次重新看到 ADB 时已在 recovery，当时 `/proc/uptime` 为 6.84 秒，`ro.bootmode=recovery`、`ro.bootreason=reboot_longkey`，与现场手动长按恢复相符。工具未连续观察每次复位，无法确定重启次数，也没有自动回滚或稳定自动恢复的证据。本轮没有单独的屏幕反馈。
3. 取回 expdb 后立即用本次完整备份恢复 boot。最终设备停在 recovery，按键可松开。下列回读摘要均与原厂基线一致。`super` 只核验了头部。

| 恢复后核验范围 | SHA-256 |
|---|---|
| boot 全分区 | `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` |
| recovery 全分区 | `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551` |
| vbmeta 全分区 | `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` |
| `super` 前 274,432 B | `bc28ab1303fc64b9356268c01dd9b195c7c35e26bd14b043689d8658c6ee7786` |

## 验证范围与下一步

本轮从驱动枚举推进到读取真实 Android 系统分区。探针没有写入 `userdata`、`metadata` 或 `cache`，也未验证 AVB、dm-verity、Android 用户态启动或显示。下一步需分析 Android first-stage init 如何准备根文件系统，核对 SELinux、Binder 和 device-mapper 等依赖。后续真机测试需重新授权。
