# T134 运行时候选与 keystore2 退出链：Bliss linker64 高置信映射，尚非现机逐字节认证

**记录日期：** 2026-12-22（UTC+8）。**性质：** 对本地 ROM 候选与已取得的 T117 取证进行**离线只读**复盘；没有 ADB、接触设备、联网或修改 Android。**结论：** 此前基于旧 Android 13 提取偏移的“无法映射”只是保守判断，不能再用于真机归因。现在 Bliss v16.9.6 是最强候选；在该候选前提下，T117 五帧全部真实对齐其 `linker64`，**高置信**重建出“致命信号处理路径的 debuggerd 伪线程失败 → linker `fatal` → `exit_group(1)`”这一后备退出链。但尚无 T134 `dm0/system` 实际哈希逐字节认证，不能称为数学上确定的同一安装。T135 探针仅完成编译/独立审查/QEMU 启动回归，功能探针尚未运行验证；仍未修复 FBE、未解锁、未到桌面，手机仍保留 #118 纯 RAM 显示安全基线（SHA-256 `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`）。本页不提交任何提取 ELF、ZIP、稀疏镜像、日志或密钥。

## English abstract

Offline read-only reconstruction of a local Bliss v16.9.6 ROM candidate yields an ext4 image whose four file sizes match real T57 `statx` observations and whose init rc name is explicitly present in T134 logs. This is a high-confidence candidate, not proof of the installed system: no T134 `dm0/system` hash has been bound to it. Against this candidate's `linker64`, all five T117 frames resolve to real instruction boundaries. They form the fallback chain in which a debuggerd pseudo-thread on the linker fatal-signal path fails to open `/dev/null`, calls `fatal_errno` → `fatal` → `__dl__exit(1)` → `exit_group(1)`. Thus init's status 1 is the result of this fallback, not an observed normal keystore2 logic return. The original fatal signal number/thread and the `open` errno are not recorded and cannot be assigned directly to SELinux or a HAL. T135 remains an offline candidate only: its functional probe has not been exercised, and no hardware test or FBE repair occurred. Any future read-only logd or signal tracing is a separate authorization plan.

## 1. 候选如何得到，以及为什么只是高置信候选

- **离线重建。** 本地候选 ZIP 不是完整磁盘镜像；对其 `system.new.dat.br` 流式 Brotli 解码，再按 `system.transfer.list` 的区间重建纯离线稀疏 ext4 候选，用只读 `debugfs` 查看少量 ELF。过程未挂载或改写真实 Android、未提取/提交待公开镜像。真实候选 `keystore2`、`linker64`、`vold` 已导出用于离线分析，三者二进制本身不随报告公开。
- **安装线索。** T134 日志明确出现 `/system_ext/etc/init/init.bliss-system_ext.rc` 的解析与执行；Bliss v16.9.6 本地 ZIP 是极强匹配候选。文件大小只能筛候选，不能代替内容摘要认证。

| 镜像内文件 | T57 真机 `statx` 大小 | Bliss 候选 | 旧 Android 13 提取 |
|---|---:|---:|---:|
| `/system/bin/toybox` | 501744 | **501744** | 699704，不匹配 |
| `/system/bin/init` | 2483928 | **2483928** | 2678776，不匹配 |
| runtime APEX `bin/linker64` | 1831112 | **1831112** | 2310712，不匹配 |
| runtime APEX `lib64/bionic/libc.so` | 1386440 | **1386440** | 占位，不匹配 |

- **置信度边界。** 四个大小全部命中，加上 Bliss init rc 的实际日志特征，足以把 Bliss 列为高置信候选并据此做离线路径取证；但没有 T134 真实 `dm-0`/system 分区的哈希可与该 ZIP 逐字节绑定。不能把候选分析写成“已经确定就是现机安装”。

## 2. 真实 Bliss 候选 ELF：已导出对象与静态可见性

| 候选 ELF | 字节数 | SHA-256 |
|---|---:|---|
| `keystore2` | 1634568 | `b3abc6047e8782303099b34fce637a2eb9a86daa9a87c0462b2361c1e21da6fa` |
| `linker64` | 1831112 | `a6e5f7f9c8f322c634df703740f55899477939e4492d08c0bed4d1863819850d` |
| `vold` | 960616 | `1dfdadcce8440b7043e1c0da5c9e886794e271949513f11ece23eecbcb6565e4` |

- 候选 `keystore2` 是真实 ELF64 AArch64 PIE，入口 `0x168cc4`，`.interp=/system/bin/linker64`，有 13 项 `NEEDED`；对应实体均存在于该候选 ROM（11 项在 `system/lib64`，`libc`/`libm` 在 runtime APEX）。因此在该候选材料中**未发现简单的“缺一个 NEEDED 库文件”**，但没有逐库核对全部符号、ABI、版本与命名空间解析，不能扩大为所有加载条件均满足。
- 候选 `vold` 已提取并记录摘要，但其代码不在本报告展开；T134 日志对 `Version mismatch` 的语义不因本报告改变。旧 Android 13 提取与真实候选并非同一构建，旧偏移不再用于真机归因。

## 3. T117 五帧如何对齐 Bliss 候选 `linker64`

以下均为对**上述摘要的 Bliss 候选 `linker64`** 的静态映射；每一槽都落在真实指令边界，五帧串成一条连贯路径，而不是把任意字节硬套到符号附近。

| T117 槽 | 候选 `linker64` 虚偏移 | 匹配符号与指令语义 |
|---:|---:|---|
| 0 | `0x116304` | `__dl__exit`：`svc #0`，`x8=0x5e=94=__NR_exit_group`，即实际发起整组退出系统调用。 |
| 1 | `0x58090` | `__dl__fatalPKcz`：`bl __dl__exit`；紧前 `0x5808c` 处 `w0=1`，把退出码一设为直接参数，准备路径使用 fatal 日志格式化。 |
| 2 | `0x57a84` | `__dl__fatal_errnoPKcz`：`bl __dl__fatalPKcz`，进入最终 fatal/退出路径。 |
| 3 | `0x58184` | `debuggerd_dispatch_pseudothread`：`bl fatal_errno`，对应 linker 内的错误串 `failed to open /dev/null`（位于 `0x48db`）；这是伪线程处理致命错误的分派帧。 |
| 4 | `0xfc620` | `__dl___start_thread+0x40`：`blr x20`，为 linker 创建该线程时的线程入口帧。 |

## 4. 即时退出链：`exit_group(1)` 是后备路径结果

- **静态路径。** linker 为处理致命信号启动 debuggerd 伪线程；该路径关闭旧文件描述符后调用 `open("/dev/null", O_RDWR)`。若返回值为 -1，且 `errno` 不是 `EINTR`，就走 `fatal_errno("failed to open /dev/null", errno)` → `fatal` → `__dl__exit(1)` → `exit_group(1)`。五帧正好分别对应线程入口、伪线程分派、errno fatal 调用、退出包装与实际 syscall。
- **这对 T134 的含义。** T117 捕获并由 init 记录 `keystore2` 以 status 1 退出，是这次主动 `exit_group(1)` 的**后备致命路径终点**，不是看到了 Keystore 正常业务逻辑返回 1，也不表示日志已经给出 Rust/Keystore 内部错误。此前据旧提取件对槽位含义的猜测应弃用，以真实 Bliss 候选映射为准。

## 5. 归因边界与下一步：仍不把假说写成根因

- **原发信号未知。** T117 记录的是最终主动退出轨迹；它没有给出最初送达 `keystore2` 的致命信号编号、发送者或来源线程。伪线程属于 linker 的致命信号处理路径，说明此前存在需要该路径处置的致命错误；Rust panic/abort、SIGABRT、SIGSEGV 等只能是待查可能，不能选一个写为根因。`/dev/null` 打开失败的 `errno` 也未记录，不能区分具体错误，更不能直接归罪 SELinux、Keymaster HAL、seccomp 或命名空间；这些都需要独立证据。
- **先做纯离线取证。** 已有 Bliss 候选 `keystore2`/`linker64` 可继续静态核对调用与错误路径，不需设备、密钥、内存转储或修改任何文件。它提供高置信候选解释，仍不等同真机时现场证明。若另行获准真机诊断，最有价值的是**只读**取得 logd 用户态缓冲中 `keystore2` 的 Rust panic/abort 与 linker `Fatal libc: failed to open /dev/null` 之前的日志；内核侧可考虑仅记录发给 `keystore2` 的致命信号编号与目标线程。后者只是未来方案，本次未实现、未测试、未获新硬件授权，且不应要求读取密钥、改策略或转储内存。
- **当前事实不升级。** T135 功能探针尚未运行；目前只有编译、独立审查/QEMU 启动回归与离线密码学结果，不能写成已现场验证或已修复 FBE。用户 0 仍未解锁、无桌面证据，手机仍在 #118 安全基线；后续任何真机步骤仍须独立授权、新一次性身份与新 marker，绝不重用已消耗 marker。
