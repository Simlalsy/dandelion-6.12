# T61 · 五个规范只读根目录同时挂载与 chroot 子进程真机通过；APEX 与动态 toybox 尚未完成（2026-12-20）

**T61 真机部分成功：规范只读根目录与受控子进程控制流通过，但 APEX 打开失败，动态 toybox 没有加载成功，仍不是 Android 已启动。** 在复用的 Linux 6.12 `#69` 内核上，自写只读诊断 PID 1 把当前手机的真实分区经五个独立 loop 设备挂到 `/newroot` 及其子目录；随后启动子进程、`chroot` 成功并尝试执行 `/system/bin/toybox true`。执行器返回 `-2`（ENOENT），子进程以 127 退出。APEX 准备阶段则在 `apex_open err=-2` 明确停止，未伪报挂载成功。清理与受控退出完成，所有真实逻辑分区始终只读，没有写入。

## 结论一览：哪些通过，哪些没有

| 项目 | 真机实际证据 | 结论与边界 |
|---|---|---|
| 五个规范只读根 | 五条 `t61_mount` 均 `ok=1 err=0`，`mounts` 从 1 增至 5；`system`、`vendor`、`product`、`system_ext`、`odm` 分别挂到 `/newroot` 及对应子目录 | **真机 PASS**：五个独立 loop 的只读挂载可同时存在，构成规范根目录；不等于 Android 可启动 |
| 子进程与 chroot | `T61: CHROOT pid=115 ret=0`；父进程 `wait4` 收到 `exited=1 code=127 signal=0` | **控制流 PASS**：子进程确实运行、进入新根并被父进程等待回收；不是 toybox 执行成功 |
| 动态 toybox | `T61: EXEC name=toybox pid=115` 后 `T61: EXEC ret=-2`；退出码 127 | **未完成 / 未验证**：只是尝试执行失败，程序、解释器、运行时或依赖路径可能未解析；不能断言永久缺失或损坏 |
| APEX | 在已挂载五个规范根后输出 `STAGE t61_apex mounted=0 stage=apex_open err=-2 mounts=5` | **失败、如实记录**：预期路径严格只读打开返回 ENOENT；未进入 loop5 的 APEX 挂载成功状态，没有伪报成功 |
| 清理与退出 | `apex_tmpfs` 与五个规范根按反向顺序全部 `ret=0`；约 2.929 s PID 1 按设计退出并触发预期 panic | **清理与受控留证 PASS**；无新 Oops，不推断自动回滚或稳定常驻 |
| Android 整体 | 仅自写诊断程序读取/组装挂载点并尝试子进程 | 未运行真实 Android `init`、zygote 或 SELinux 策略；未写 `super`、`userdata`、`metadata`；未证明动态加载或完整 Android 可启动 |

**后续方向：** T61b 将另行以只读方式发现当前 Android 13 实机上的目录、符号链接与可读性，定位真实 runtime APEX 与 toybox 的运行时位置。本轮 ENOENT 只描述本次路径解析结果，不替代这项发现，也不把尚未返回的 T61b 结果写入本报告。

## 测试约定与本轮状态：遵照更新，不恢复 boot

| 项目 | 记录 |
|---|---|
| 用户已更新约定 | “我这台机子目前没有其他任何重要数据，可放心大胆的继续，且每次测试完不需要恢复boot。”自该明确更新起，在该测试机获授权后可继续更大胆实验，测试完无需恢复 `boot`，可保留测试 `boot` 便于连续实验 |
| 仍然保留的边界 | 只写 `boot`，不格式化、不写其他分区；保留私有备份、SHA-256 核对与回滚路线。约定只适用这台测试机，不外推；历史 T57–T60 的恢复记录不被改写 |
| T61 的执行 | **T61 是更新约定后按“不恢复 boot”执行的一轮。** 写入前设备在 recovery、`boot` 为测试前基线；取证与恢复检查后未把 `boot` 写回，最终整分区 `adb` 回读仍为 T61 候选的完整哈希 |
| 当前保留状态 | `boot` 保留 T61 测试镜像，`recovery`、`vbmeta` 未被写入；取证观察时设备停在可用 recovery。保留测试镜像不等于其能启动 Android，也不保证看门狗不会重复触发候选 |

## 离线实现与产物摘要

T61 在 [`scripts/user-storage-init.c`](../scripts/user-storage-init.c) 中新增默认关闭的编译期宏 `T61_CANONICAL_ROOT`；只有显式启用时才编入新分支，旧默认、T58、T59、T60 路径不受改动。T61 ELF、cpio/gzip ramdisk、boot 候选及原始日志均为私有产物，下列只列摘要，不发布二进制或路径。

| T61 私有产物 | 大小 (B) | SHA-256 |
|---|---:|---|
| T61 诊断 ELF | 27,864 | `1b56ce4b5cb6953dfa5491e712834214a5d32d26ecc951b6a2611adb7186a6e0` |
| newc cpio | 28,220 | `f0b0649a3150695f0e0954c6ae8792db9f940c582ce9b2de6db080c5c6b6f308` |
| 确定性 gzip ramdisk | 11,331 | `8965e69bc63e0b366865a910834358c48a189d3486d243a4e256deac9d0df2cd` |
| T61 boot v2 候选 | 11,347,968（5,541 × 2,048） | `c24be9099478336a2692237813fe35800540ef4013a0802211279d0153899017` |

内核仍是 T59 `#69` 的同一份 `Image.gz`：11,202,845 B，SHA-256 `e9409886be0d99c0fbbac7b4e8b1ec23a87b28c9720986e2fcaf9a799100f8cb`；ramdisk 是新构建的 11,331 B。通用 [`scripts/verify-boot-ramdisk.py`](../scripts/verify-boot-ramdisk.py) 对 T61 候选实际 **11 项全部 PASS**：内核载荷与 gzip 相同且模板内核保留、ramdisk 已替换并与新 gzip 相同、加载地址、cmdline、头部保留字段、v2 ID 和尾部 DTB/data 均符合预期。核对定义见 [T59 离线记录](30-t59-android-foundations.md)。

旧路径同样由相同源码与工具链重编核对，摘要逐一与已上机版本相同，说明新分支默认关闭且未改变旧字节：

| 旧路径重建 | SHA-256 | 结果 |
|---|---|---|
| T57 默认路径 | `e1f9090636e4d7a5953ef7896ef153f7e79c56c883155ac0a9c405d2a385a922` | 与原 T57 相同 |
| T58 取证路径 | `382c5dc98e1ef52d01c9b946903160a61a5738564074a195adffb92211bfd266` | 与已上机 T58 相同 |
| T59 基础能力路径 | `dad3cd1b9ad94a9a53a1d2e117cfa53c5521e7e12e69e46aa273717139670c55` | 与已上机 T59 相同 |
| T60 当前系统审计路径 | `fa8c7a7813e2ed135f0abbc5b472169cf0ac7600ad50d46ca2e1755e9abc862c` | 与已上机 T60 相同 |

## T61 设计：规范根目录、APEX 预期路径与受控子进程

T61 仍是自己的静态诊断 PID 1，不执行厂商文件；新增分支只在既有只读检查后运行。它只读挂载当前手机真实分区、在内存中构造挂载树并执行自有探针代码，没有向这些分区或 `super` 写入。

| 阶段 | 设计行为 | T61 真机实际到达情况 |
|---|---|---|
| 五个规范根 | 用独立 `/dev/loop0`…`/dev/loop4` 承载五个分区，全部以只读、自动释放方式配置；逐个用 `BLKROGET`、`BLKGETSIZE64` 与 `LOOP_GET_STATUS64` 验证只读、大小、偏移等后，再以 ext4 `ro,noload,nodev,nosuid,noatime` 挂载，允许执行（不设 `NOEXEC`） | **全部到达并成功**，路径为 `/newroot`、`/newroot/vendor`、`/newroot/product`、`/newroot/system_ext`、`/newroot/odm` |
| runtime APEX 准备 | 为 `/newroot/apex` 准备内存 tmpfs 父挂载；预期从 `/newroot/system/apex/com.android.runtime.apex` 严格只读打开常规文件。若打开成功，设计上扫描 ZIP 本地头，只接受 stored（method 0）的 `apex_payload.img`，拒绝加密、非 stored、越界或尺寸异常；验证载荷 ext4 magic 后由只读 `/dev/loop5` 挂到 `/newroot/apex/com.android.runtime` | **提前失败**：tmpfs 父挂载已准备，但预期 APEX 文件在 `apex_open` 阶段返回 `-2`；后续 ZIP/payload/ext4/loop5 挂载代码没有在真机成功执行，不能计作已验证能力 |
| 受控子进程 | 静态 16 KiB、16 字节对齐栈上使用 `SIGCHLD` 的 raw clone；子进程 `chroot("/newroot")`、切换根目录 `/`，以设定的 `PATH`、`LD_LIBRARY_PATH` 调用 `execve("/system/bin/toybox", ["toybox","true"])`；父进程 `wait4` 回收并由 PID 1 清理 | **clone/chroot/wait 控制流到达**：子进程 PID 115，`chroot ret=0`，`execve` 返回 `-2`，等待结果退出码 127；动态程序未加载成功 |
| 反向清理 | 失败不跳过清理：先撤 APEX 准备内容，再按 `odm → system_ext → product → vendor → system` 反向卸载，递减挂载计数并关闭 loop/后端描述符 | **全部 `ret=0`**，`mounts` 从 5 递减到 0；随后 PID 1 按既有受控退出留证，由看门狗决定后续复位 |

## QEMU 离线回归：预期失败也是被验证的控制流

QEMU 只使用临时合成盘、合成挂载点和合成文件，不接触真机，也不能证明当前手机具备哪些文件。T61 叠加四组 `clean`、`metadata`、`ext4`、`device` 全部 PASS；旧 T58、T59、T60 各四组也保持 PASS。这里的 PASS 指日志/退出符合各用例的预期，**不是 T61 在合成盘上完成了真实 Android 根目录或动态加载**。

| QEMU 合成 T61 `clean` 阶段 | 实际记录 | 说明 |
|---|---|---|
| 挂载已有合成对象 | 仅 `system` 成功，规范根累计 `mounts=1` | 合成盘刻意不提供其余真实挂载点 |
| 准备其余目标目录 | `mkdir err=-30` | 合成只读环境无法建出其余根目录，分支按阶段报告而非伪报成功 |
| APEX tmpfs 父目录 | `tmpfs_mkdir err=-30` | 缺少真实父目录时在该阶段失败并记录错误 |
| clone / chroot | `ret=0` | 子进程路径仍被实际走到 |
| 执行 toybox | `exec toybox ret=-2` | 合成盘没有真实运行时，按设计进入失败处理 |
| 等待子进程 | `exited=1 code=127 signal=0` | 对应 exec 失败后的子进程退出路径 |
| 清理与收尾 | 清理 `ret=0`，随后预期 panic | 验证错误路径不漏清理、不挂死 |

因此，离线 `clean` 的“通过”恰恰包含挂载点/APEX/toybox 缺失时的清晰失败；它不能冒充真机五挂载成功。真机上五挂载确实成功，而 APEX 打开与 toybox 执行仍失败，两者须分开陈述。

## 真机写入、回读与保留状态

| 阶段 | T61 实际操作与结果 |
|---|---|
| 写入前 | 设备在 recovery，`boot` 为测试前基线 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`；私有备份与摘要保留 |
| 唯一硬件写入 | 只写 `boot` 前缀：`dd bs=2048 count=5541 conv=fsync`，返回 0，随后 `sync`；覆盖 5,541 × 2,048 = 11,347,968 B，即候选 `c24be9099478336a2692237813fe35800540ef4013a0802211279d0153899017`。`recovery`、`vbmeta` 未写、摘要未变 |
| 整分区实际回读 | 完整 boot 分区 SHA-256 为 `a35b8661d56ae207197b766405b3e24900718982923670a5f02693e479f01667`（64 MiB）。另拉回整 64 MiB 逐字节核对：候选前缀与候选镜像零差异，尾部与原测试前备份一致，符合在原备份上原地替换前缀的结果 |
| 启动观察 | `adb reboot` 仅发起一次，时间 2026-12-20 15:56:51.568（UTC+08:00）；约 2.3 秒后从工具视野消失，首次重新看到为启动后 82.3 秒，停在 recovery；`/proc/uptime=10.14` s、`ro.bootreason=reboot_longkey`、`/sys/fs/pstore` 为空 |
| 不作的推断 | 未连续观察中间复位次数，不推断中间复位次数、自动回滚或自动稳定恢复；只报告实际捕获的活动控制台与最终回读 |
| 取证后状态 | **遵照最新约定未恢复。** 最终 `adb` 回读完整 boot 仍是 `a35b8661d56ae207197b766405b3e24900718982923670a5f02693e479f01667`，即保留 T61 测试镜像；`recovery`、`vbmeta` 仍是基线。此状态不是 Android 已启动，也不是自动恢复的证据 |

## 私有取证摘要与脱敏时间线

原始 expdb、活动控制台、boot 回读与二进制均为私有原始证据，绝不随报告发布。下列只保留 SHA-256、大小与脱敏标记。

| 私有取证项 | 大小与行数 | SHA-256 |
|---|---|---|
| T61 后取回的 `expdb` 快照 | 20,971,520 B | `e88b89a8dc5ce43b9a5aa1ce6669df370822742f71aca4e0b8a71a3a7bd33427` |
| T61 活动控制台 | 39,955 B，497 行 | `0ce15cd199fa4782176b0e2da53328cd25429f8bc353da46d9b1d9a3129cb19a` |
| 最终 boot 回读文件 | 完整 67,108,864 B | `a35b8661d56ae207197b766405b3e24900718982923670a5f02693e479f01667` |

旧前缀解析器只打印 `T57:` 行，但同一份完整原始控制台还包含原生的 `T57: STAGE t61_*` 与 `T61:` 行；本报告据这些实际行核对结果，不把旧解析器的显示范围当作全部证据，也不声称 T61 成功分支已被旧的 T57 专用检查覆盖。

| 真机事件（内核启动后秒数或实际顺序） | 脱敏标记或结果 | 说明 |
|---|---|---|
| 既有检查阶段 | T60 只读审计重现同值 | 当前实机 Android 13 / SDK 33、动态 ELF64 init 与策略/库可读性结论延续；未用旧固件替代现系统 |
| 约 0.870 s | `T57: STAGE t61_begin mounts=0 apex=0 legacy=5` | 开始 T61 新分支；既有检查已报告五次 legacy 挂载/读取阶段，T61 的独立规范根计数从 0 开始 |
| 随后 | `T57: STAGE t61_mount … ok=1 err=0 mounts=1` 至 `mounts=5` | 五个规范只读根全部成功，详见下表 |
| 随后 | `T57: STAGE t61_apex mounted=0 stage=apex_open err=-2 mounts=5` | **明确失败点：预期 APEX 路径打不开，未挂载 runtime APEX** |
| 随后 | `T61: CHROOT pid=115 ret=0`；`T61: EXEC name=toybox pid=115`；`T61: EXEC ret=-2`；`T61: WAIT pid=115 exited=1 code=127 signal=0` | 子进程确实进入新根，toybox exec 失败，父进程回收得到127 |
| 清理阶段 | `t61_umount`：`apex_tmpfs`、`odm`、`system_ext`、`product`、`vendor`、`system` 全部 `ret=0` | APEX 实际 ext4 未挂载，故没有成功卸载 `apex` 的记录；清理的是已存在的 tmpfs 父挂载与五个规范根 |
| 约 2.929 s | PID 1 按设计退出，预期 `Attempted to kill init` panic；无新 Oops | 受控退出用于留证，是预期行为，不是新故障；看门狗可能复位仍留在 boot 的 T61 候选，但不据此声称自动回滚或稳定 |

## 真机成功部分：五个规范只读根同时挂载

五条实际标记分别成功；目标路径由 T61 代码映射，`loop0`…`loop4` 每分区一个独立 loop，计数逐次递增到 5。`bytes` 字段与既有 T57 实测的各分区长度一致。

| 分区 | loop | 规范挂载点 | 真机结果 | 累计规范根挂载数 |
|---|---|---|---|---:|
| `system` | `loop0` | `/newroot` | `ok=1 err=0 bytes=`同 T57 | 1 |
| `vendor` | `loop1` | `/newroot/vendor` | `ok=1 err=0 bytes=`同 T57 | 2 |
| `product` | `loop2` | `/newroot/product` | `ok=1 err=0 bytes=`同 T57 | 3 |
| `system_ext` | `loop3` | `/newroot/system_ext` | `ok=1 err=0 bytes=`同 T57 | 4 |
| `odm` | `loop4` | `/newroot/odm` | `ok=1 err=0 bytes=`同 T57 | 5 |

这证明既有 T57–T60 的顺序只读读取/旧挂载路线之外，新的规范根目录路线也能在当前手机上把五个真实分区同时只读挂载到预定层级，且每个 loop 的只读与几何检查均通过。它仍只是挂载与自有探针对新根的控制流验证，不是 Android first-stage init 的挂载语义已完整复现。

## 真机明确失败点：APEX 尚未挂载

| 检查项 | 本轮结论 |
|---|---|
| 预期文件 | `/newroot/system/apex/com.android.runtime.apex`，以严格只读 `openat2`（不越界、不跟符号链接、不跨挂载）寻找常规文件 |
| 实际输出 | `T57: STAGE t61_apex mounted=0 stage=apex_open err=-2 mounts=5` |
| 返回码 | `-2` 即 `-ENOENT`；发生在打开预期 APEX 文件时，此时五个规范根已挂载成功 |
| 实际完成到哪一步 | 已准备 `/newroot/apex` 的内存 tmpfs；随后在打开预期 APEX 文件时失败。释放阶段 `apex_tmpfs ret=0` 是卸载这个父挂载，不是成功挂载过 APEX |
| 未在真机执行到的设计 | ZIP 本地头扫描、stored `apex_payload.img` 检查、加密/非 stored/越界/尺寸拒绝路径、payload ext4 magic、`loop5` 只读挂载均未获真机成功证据；不得报告为 APEX 已挂载或验证通过 |
| 正确解释 | 仅说明本轮所选路径在该严格只读条件下打不开；不等于 runtime APEX 在真实运行布局中不存在、损坏或不可用。当前系统挂载布局可能有其他位置/链接/提供方式，须由 T61b 的只读发现回答 |

## 真机受控子进程：chroot 成功，但动态 toybox 没有加载成功

| 实际 T61 原生行（脱敏） | 含义 |
|---|---|
| `T61: CHROOT pid=115 ret=0` | 新子进程确实获得 PID 115 并在新规范根上完成 `chroot`；这是子进程控制流成功证据 |
| `T61: EXEC name=toybox pid=115` | 探针到达尝试执行 toybox 的步骤，只是尝试记录，不是成功回显 |
| `T61: EXEC ret=-2` | `execve("/system/bin/toybox", ["toybox","true"], env)` 返回 ENOENT；既没有进入 toybox 的 `true` 分支，也没有证明 bootstrap linker、动态库解析或运行时加载成功 |
| `T61: WAIT pid=115 exited=1 code=127 signal=0` | 父进程实际 `wait4` 回收了子进程；子进程在 exec 失败后按设计以 127 退出，无信号终止。这验证失败路径及父进程回收，不是 toybox 返回成功 |

`ENOENT` 只能说明这次执行路径不能完成：可能是程序、解释器或所需依赖/运行时路径没有解析出来。特别是 APEX 尚未挂载，预期运行时依赖可能不在新根指定位置；但不能据此直接断言 `/system/bin/toybox` 永久缺失、文件损坏或 Android 本来不能启动。**本轮动态 toybox 加载与执行均未完成、未验证；不得写成动态加载成功。**

## 真机清理与最终判定

| 清理顺序 | 对象 | 实际返回 | 结果 |
|---:|---|---|---|
| 1 | `/newroot/apex` 上的 tmpfs 父挂载 | `ret=0` | 已撤销准备阶段的内存挂载；没有 APEX ext4 被卸载 |
| 2 | `odm`（`/newroot/odm`） | `ret=0` | 成功撤销，规范根计数递减 |
| 3 | `system_ext` | `ret=0` | 成功撤销，计数继续递减 |
| 4 | `product` | `ret=0` | 成功撤销，计数继续递减 |
| 5 | `vendor` | `ret=0` | 成功撤销，计数继续递减 |
| 6 | `system`（`/newroot`） | `ret=0` | 成功撤销，计数降到 0；随后关闭 loop 与后端 |

本轮真机的诚实结论是：**五个规范只读根目录同时挂载、独立只读 loop 校验、自有子进程 clone/chroot/wait 及反向清理均通过；runtime APEX 未挂载，动态 toybox 未加载成功。** 受控 panic 后设备仍保留 T61 测试 `boot`（按新约定未恢复），并未观察到 Android `init`、zygote、UI 或 SELinux 策略被运行，也没有写入 `super`、`userdata` 或 `metadata`。

## 下一步

| 已有依据 | T61b 与后续待解决 |
|---|---|
| 当前 Android 13 实机上的动态 ELF64 init、策略/库可读性已定位；T61 已证明五个真实只读分区可在 `/newroot` 下构成同时挂载的规范根，并能启动自有 chroot 子进程、报告错误和完整清理 | T61b 先做只读目录、符号链接与可读性发现，寻找当前非原厂 Android 13 实际 runtime APEX 与 toybox 的运行时位置，解释本轮 ENOENT；随后才可能改进 APEX/运行时准备与动态依赖解析，再推进受控真实 `init` 第二阶段、策略加载及 rootfs namespace。未取得 T61b 新证据前，不把 APEX、bootstrap linker、libc 或完整 Android 启动列为已验证 |

后续真机实验继续遵循用户 2026-12-20 的更新约定：可更大胆并在测试后保留 boot 便于连续实验，但仍只改 boot、保留私有备份和回滚路线；每次新实现须先有可核对的离线证据，再按其单独授权进入真机。
