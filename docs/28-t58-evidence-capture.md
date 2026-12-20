# T58 取证退出变体 · 检查完成后主动留下内核证据

> **2026-12-20 真机更新**　[T58 真机报告](29-t58-hardware-result.md)记录了本轮单独授权后的测试结果。五个真实 Android 逻辑分区均只读挂载并成功卸载，init 的 ELF64 头检查通过，主动退出留下了新控制台证据。已恢复原厂 boot。以下保留真机刷入前的设计、离线验收与测试计划。

## 为什么需要变体

T57 的常驻实现和四组 QEMU 验收通过，但唯一一次 T57 真机取回的 6.12 控制台与 T56 逐字节相同，没有 T57 标记；无法判断是正常驻留的日志没有被手动恢复保留，还是候选未实际运行。直接重复 T57 不能填补这个证据缺口。T58 复用同一只读存储检查，只改变结束时使用的持久化策略：**所有检查完成后，在日志留下明确标记，再有界退出 PID 1，让内核走已知的 panic / 看门狗复位路径，以迫使新一轮控制台进入 expdb。** 这不是常驻模式真机成功的替代证据；它用来回答同一个探针能否在手机上真正执行五次只读挂载。

## 代码与默认 T57 隔离

- `scripts/user-storage-init.c` 新增编译期宏 `T58_CAPTURE_EXIT`。未定义时保留 T57 原路径：`DONE → HOLD → sleep2s → ALIVE seconds=2 → sleep33s → ALIVE seconds=35 → 无限休眠`。定义后仅将尾部换为 `DONE → HOLD → sleep2s → T57: EXIT pid1 reason=diagnostic-complete after_s=2 → exit_group(0)`；`_start` 声明 noreturn，`__builtin_unreachable()` 告知编译器系统调用不返回。只读挂载、布局核验、文件读取与拒绝路径完全相同，没有增加任何写存储、执行 Android 代码或改内核的动作。
- 两种 ELF 都由 Ubuntu clang18 以同一组 `-Os -std=gnu11 -Wall -Wextra -Werror -ffreestanding ... -nostdlib -static -fuse-ld=lld` 编译。默认重建 `out/t57-init-regression.elf` 的 SHA-256 `e1f9090636e4d7a5953ef7896ef153f7e79c56c883155ac0a9c405d2a385a922` **与已发布 T57 ELF 逐字节相同**；原 T57 boot `df5be93a…fdd71aad` 未改。`llvm-nm -u` 对 T58 ELF 未列出外部符号。
- T58 取证 ELF `out/t58-init-capture.elf`：8,376 B，SHA-256 `382c5dc98e1ef52d01c9b946903160a61a5738564074a195adffb92211bfd266`，ELF64 little-endian AArch64 EXEC。newc 归档 8,732 B（dev、init、TRAILER），gzip 4,242 B SHA-256 `6555b2112c569b4d20407d3b70507192c2d1b493eec7cc4138d0c08aa5f61784`，`out/t58-system-ro-capture.cpio.gz`。

## 候选构建与静态验收

- `out/boot-t58-system-ro-capture.img`：11,091,968 B（5,416 ×2,048），SHA-256 `817b542e29278e6fa1b0acf4a9e388d1313bad319edab311a2b12b4582d4aec7`。模板仍为 T56 `f50d19a0…9c40c61d4`，不是用 QEMU 的 virt 内核或 DTB 改成的。`pack-miniuser-boot.py` 输出内核保留、DTB 保留；额外逐字节核对 header 中除 ramdisk 长度和 v2 ID 外未改，命令行、内核载荷、vendor DTB 与尾部全部与 T56 相同。gzip 解压后的 newc 三个 entry 的模式、长度、对齐与嵌入 ELF 均通过，无调试文件或原始日志进入二进制。
- 沿用 T56 `#68` 内核（gzip 10,954,039 B、`0x00a72537`、sha `dd15a16c…d5ab808f9`），内嵌板级 DTB 32,157 B sha `add781e1…435540d0`，swiotlb=force、其他诊断配置不变。文件头为 Android boot v2，`kernel_addr=0x40080000`、`ramdisk_addr=0x51b00000`，新 ramdisk 载荷偏移 10,956,800，尾部 135,168 B sha `9539abbf…1d9454bf`。
- 按现有原厂备份 `out/pre-t57-boot.img` 推算，如果原厂尾部不变，写入该候选后完整 64 MiB boot 分区应为 SHA-256 `881011d02ef9f51607c2dc3a875b487abc5246f3f62a69b6ea2abb208bbbaff2`。真机写入前仍必须重新只读核验设备并创建本次独立备份，不能只用推算值代替。

## 离线 QEMU 结果

从仓库根目录运行：

```sh
python3 -B scripts/qemu-t57.py --capture-exit out/boot-t58-system-ro-capture.img out/t57-lp-head.bin
```

测试仍用临时的 QEMU virt 图像和合成 ext4，永不触碰真机分区。实际四组全部通过：

| 用例 | QEMU 结果 |
|---|---|
| `clean` | 五个分区依次挂载只读、读 init ELF/init.rc/build.prop、全部卸载；`DONE mounted=5 init=1`，`HOLD pid=1`，2 秒后显式 `EXIT`，随即仅出现预期的 `Attempted to kill init! exitcode=0x00000000` panic |
| `metadata` | 损坏主备元数据之一，零挂载；`DONE mounted=0 init=0`、`HOLD`、2 秒后 `EXIT`，仅预期 panic |
| `ext4` | 清洁标志被改为需要 journal recovery，零挂载后同样有界退出 |
| `device` | 无 super 块设备，明确拒绝后同样有界退出 |

修改后的回归脚本还重跑原 T57 默认候选四组，原驻留模式全部通过（正常组五个挂载，三拒绝组零挂载，`HOLD ALIVE`），说明新增开关没有改变默认行为。`scripts/t57-console.py --capture-exit` 对合成正确日志接受（要求五组挂载/卸载、ELF、`DONE mounted=5 init=1`、`HOLD`、唯一 `EXIT …after_s=2` 及仅预期 panic）；常驻模式解析器会拒绝这份 panic 日志；缺失 EXIT 或混入其他 panic 时取证模式也拒绝。以上为离线模拟，不是硬件结果。

## 真机测试边界与观察点

- 需要单独的用户授权和现场手动恢复。若获准，先创建新的 `pre-t58-boot.img` 并验证；暂存候选与设备哈希一致；只写 boot 前缀 5,416 块并回读核对。启动后预期第 2 秒左右诊断完成并主动退出，内核 panic，随后硬件看门狗复位；T55/T56 的观察是可能反复重启，需用户在观察后长按音量上+电源回到 recovery，立即抓取新 expdb、还原完整原厂 boot 并核对保护分区。
- 若新取证得到 `T57: ENTER…MOUNT…DONE mounted=5 init=1…HOLD…EXIT` 的新鲜控制台，即可确认 T57 只读检查在真机完成；这是通过受控退出强制取证，不是证明常驻成功。若再次只有 T56 旧日志，则不能继续假定问题只在日志恢复策略，需要更早的内核/ramdisk 可观测性。认证 AVB/dm-verity、执行 Android init、rootfs 完整启动仍不在本探针范围。
