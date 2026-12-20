# T59 · Android 用户态所需基础内核能力的真机探针通过（2026-12-20）

**这是内核基础能力的真机 PASS，不是 Android 已启动。** 在 Redmi 9A（`dandelion`，MT6762G）上，T59 承接 T56/T58 的 Linux 6.12 `#68` 已验证成果，启用内核基础能力后构建出 `#69`，并以与 [T58](29-t58-hardware-result.md) 相同的受控退出策略在真机留下新证据。真机确认：新内核启动；Binder/binderfs 可用；SELinux 默认活动且处于初始 permissive；内建 Device Mapper 控制接口存在。试验后已还原并核验原厂 `boot`，`recovery`、`vbmeta` 与 `super` 头部摘要保持原厂基线，设备留在原厂 recovery。

## 结论与证据边界

| 能力 | 真机证据 | 已证实 | 未证实或明确不在范围 |
|---|---|---|---|
| 新候选与诊断入口 | LK 加载长度与 ramdisk 大小、`#69` 内核 banner、私有新控制台 | 实际运行的是本轮 `#69` 与 4,939 B ramdisk，而不是旧快照 | 不以离线 QEMU 代替真机结论；不证明 Android 可启动 |
| Binder / binderfs | `FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1` | 内核 Binder 已初始化；binderfs 挂载成功，`binder-control`、`binder`、`hwbinder`、`vndbinder` 四个默认节点均存在，随后卸载 | 未运行 Android `servicemanager`、zygote 或任何 Binder 事务；这不是 Binder IPC 端到端验证 |
| SELinux | 启动日志 `LSM: initializing lsm=capability,selinux`、`SELinux: Initializing.`；`FOUNDATION selinuxfs=1 enforce=0` | SELinux 已编入、默认启用并初始化；selinuxfs 可挂载，`enforce` 的首字节为 `0`，即此时为初始 permissive | **没有加载 Android SELinux 策略，没有验证或启用 enforce**，也没有验证任何 Android 域的访问控制 |
| Device Mapper | 启动日志报告 DM ioctl 4.48.0 初始化；`FOUNDATION dm_control=1` | Device Mapper 已内建并初始化，`/dev/mapper/control` 存在（仅 `statx`） | 探针没有调用 DM ioctl、创建映射或读取映射表；`dm-verity` 仅编译链接进内核，未创建 dm-verity 映射，未验证 AVB 哈希树 |
| 加密与完整性基础 | 启动日志报告 `.fscrypt` 与 `fscrypt-provisioning` 密钥类型注册；`FS_ENCRYPTION=y`、`FS_VERITY=y` 及相应链接符号 | 相关内核代码已启用；fscrypt 密钥类型完成注册 | **没有执行 FBE 加密、解锁或真实加密数据验证，没有验证 fs-verity 文件，没有写外置存储** |
| Android 用户态 | `LAYOUT confirmed=5`、五个真实分区只读挂载/卸载、自有探针 PID 1 标记 | 仍能从真实 `super` 只读检查系统文件；T59 新增基础能力检查完成 | Android `init`、zygote、SurfaceFlinger/UI、framework 均未运行；未运行原厂 `init`，未完成完整 rootfs 或 Android 启动 |

**为什么只做受控探针。** 原厂 fstab 的静态审计发现 `/data`、`/metadata` 带 formattable 标记，并存在多处可写挂载，具备写入风险，因此不直接运行原厂 `init`。T59 只执行自写诊断 PID 1：共用部分仅只读挂载、读取和卸载真实分区；新增部分只操作内存中的伪文件系统与设备节点元数据。全过程不执行原厂代码，不写块设备。

## 配置：在 T56/T58 基线之上启用基础能力

| 项目 | 配置或结果 |
|---|---|
| T56 基线 | `out/t56.config`，SHA-256 `ce47ca260f26c2239a59f647e062153a1a463bfc9fca5e2926dfd9f6d36b7c65` |
| T59 最终配置 | `out/t59-android-foundations.config` 与 `out/t59.config`，SHA-256 同为 `7d0ea1cb3ebb4777bc316b627d5a882031071d746b90499dde82cca7ba4ce25d` |
| 配置差异 | 相对 T56 基线，30 行新增或变更，9 行删除或替换 |
| 入库来源 | [t59-android-foundations.config](../patches/t59-android-foundations.config)；在 T56 配置上应用该 fragment，再由 `olddefconfig` 补齐依赖 |

| 类别 | 显式设置 |
|---|---|
| Device Mapper | `CONFIG_BLK_DEV_DM=y`，`CONFIG_DM_VERITY=y` |
| Binder | `CONFIG_ANDROID_BINDER_IPC=y`，`CONFIG_ANDROID_BINDERFS=y`，`CONFIG_ANDROID_BINDER_DEVICES="binder,hwbinder,vndbinder"` |
| 文件加密与完整性 | `CONFIG_FS_ENCRYPTION=y`，`CONFIG_FS_VERITY=y` |
| SELinux / LSM | `CONFIG_SECURITY_NETWORK=y`，`CONFIG_SECURITY_SELINUX=y`，`CONFIG_SECURITY_SELINUX_BOOTPARAM=y`，`CONFIG_SECURITY_SELINUX_DEVELOP=y`，`CONFIG_DEFAULT_SECURITY_SELINUX=y`；`CONFIG_DEFAULT_SECURITY_DAC` 未设置；`CONFIG_LSM="landlock,lockdown,yama,loadpin,safesetid,selinux,ipe,bpf"` |

`olddefconfig` 自动补齐了 `NETWORK_SECMARK`、`DM_BUFIO`、`FS_ENCRYPTION_ALGS`、SELinux stats 等依赖。`SECURITY_SELINUX_DEVELOP=y` 与默认 SELinux 只说明内核在策略加载前采用初始 permissive 的开发配置，**不是强制策略已通过验证**。

本轮明确未启用：`DM_CRYPT`、`DM_INIT`、snapshot、FEC、verity roothash signatures、`FS_VERITY_BUILTIN_SIGNATURES`、`BLK_INLINE_ENCRYPTION`、`FS_ENCRYPTION_INLINE_CRYPT`、`EROFS`、`DRM`。因此不能从本轮 PASS 推断加密映射、签名验证、inline crypto 或显示能力。

## 构建产物与静态验收

在 WSL 中以 `make ARCH=arm64 LLVM=1 -j16 Image.gz` 构建，退出码 0。内核版本字符串为 `6.12.97-gf9211ef4472f-dirty ... #69 SMP PREEMPT Sun Dec 20 13:29:31 CST 2026`。以下产物只保存在私有 `out/`，入库的是源码、配置 fragment、探针、验证器与本报告，不发布二进制或原始日志。

| 私有构建产物 | 大小 (B) | SHA-256 |
|---|---:|---|
| `out/t56.config`（基线） | — | `ce47ca260f26c2239a59f647e062153a1a463bfc9fca5e2926dfd9f6d36b7c65` |
| `out/Image-t59-android-foundations.gz` | 11,202,845 | `e9409886be0d99c0fbbac7b4e8b1ec23a87b28c9720986e2fcaf9a799100f8cb` |
| 解压后的 `Image` | 31,432,712 | `e99c9662cc817f4fc10ad692e39d721464d3dade9a44902678e8e390e2fc040d` |
| `out/vmlinux-t59` | 324,542,328 | `3f1632971bd92bc11395e184d3319c4d60089153dc7b3927b4cadf67fb839e4a` |
| `out/System.map` | — | `2916669f8310d06e4b009ede8d9a4a35cffb2ffa8a2699773a7507b1016e5b23` |
| `out/t59-android-foundations.config`、`out/t59.config`（最终） | — | `7d0ea1cb3ebb4777bc316b627d5a882031071d746b90499dde82cca7ba4ce25d` |

运行 [`scripts/verify-kernel-image.py`](../scripts/verify-kernel-image.py) 的 `good-dtb out/dandelion-t56-override.dtb` 检查为 **PASS**：`vmlinux` 与解压后的 `Image` 中各内嵌一份 32,157 B 的 good DTB，boot header 的 bundle 与镜像一致。

System.map 中确认存在下列已链接符号；这是静态符号证据，不等于对应运行时功能全部经过测试。

| 子系统 | System.map 中的符号 | 静态证据的意义 |
|---|---|---|
| Binder | `binder_init`、`init_binderfs` | Binder 与 binderfs 已内建；启用 binderfs 时不预先创建 `/dev/binder`，首次挂载 binderfs 才创建默认设备 |
| SELinux | `selinux_init`、`init_sel_fs`、`sel_write_enforce` | SELinux 初始化、selinuxfs 与 enforce 接口已编入 |
| Device Mapper | `dm_init`、`dm_interface_init`、`dm_verity_init` | DM 与 dm-verity 目标已编译链接；**dm-verity 仅有离线符号证据，运行时不据此宣称映射或校验成功** |
| 加密与完整性 | `fscrypt_init`、`fsverity_init` | 基础设施已链接；不等于做过 FBE 或文件级 fs-verity 实测 |

## 探针设计：三组基础能力，共用受控退出

真机使用同时定义 `T59_ANDROID_FOUNDATIONS` 与 `T58_CAPTURE_EXIT` 的静态 ELF。在 [`scripts/user-storage-init.c`](../scripts/user-storage-init.c) 中，只有定义 `T59_ANDROID_FOUNDATIONS` 时，才在既有检查打印 `DONE` 之后、`HOLD` 之前调用 `probe_foundations()`；`T58_CAPTURE_EXIT` 仍独立控制是否在等待后退出。日志继续使用 `T57:` 前缀以标明共用代码，新增 `FOUNDATION` 标记用于严格判别。

| 顺序 | 探测对象 | 具体行为 | 期望成功标记 | 说明 |
|---:|---|---|---|---|
| 1 | Binderfs | 创建 `/binderfs` 并挂载 binder（`nosuid,nodev,noexec`）；以 `statx` 确认 `binder-control`、`binder`、`hwbinder`、`vndbinder`；随后卸载 | `T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1` | `binderfs=1` 为挂载成功，其余四项各为对应节点存在；并未打开或调用 Binder 驱动执行事务 |
| 2 | SELinuxfs | 创建 `/selinuxfs` 并挂载 selinuxfs；只读打开 `enforce`，读取一个字节；随后卸载 | `T57: FOUNDATION selinuxfs=1 enforce=0` | `enforce=0` 来自读到的字符 `0`，不是根据配置推断；只读该值，没有写 enforce |
| 3 | Device Mapper 控制节点 | 对 `/dev/mapper/control` 做 `statx` | `T57: FOUNDATION dm_control=1` | 仅确认内建控制节点存在；没有打开控制节点、没有 DM ioctl、没有映射或块写 |

挂载失败或卸载错误会留下诊断，其中 `ret=` 记录负 errno；节点缺失或 `enforce` 读取异常会表现为相应字段为 `0` 或 `-1`。QEMU 检查与真机控制台校验要求精确命中三条成功标记，并与 `T58_CAPTURE_EXIT` 的退出链共同核对，缺项或错误不能被当作通过。

## 离线回归：ELF 路径隔离、ramdisk 与 boot v2 候选

使用 Ubuntu clang 18 与 ACK 导出的 UAPI 头文件编译。先用不同编译开关重建共用路径，证明既有代码字节未变，再生成带 T59 分支的独立 ELF 与最小 ramdisk。

| 编译目标 | 编译期开关 | SHA-256 | 回归结论 |
|---|---|---|---|
| 原 T57 默认路径重建 | 无 T58/T59 宏 | `e1f9090636e4d7a5953ef7896ef153f7e79c56c883155ac0a9c405d2a385a922` | 与已发布 T57 ELF 逐字节相同 |
| T58 取证路径重建 | 仅 `-DT58_CAPTURE_EXIT` | `382c5dc98e1ef52d01c9b946903160a61a5738564074a195adffb92211bfd266` | 与已上机 T58 ELF 逐字节相同；默认路径与 T58 路径的代码字节均未变 |
| T59 新 ELF | `-DT59_ANDROID_FOUNDATIONS` 与 `-DT58_CAPTURE_EXIT` | `dad3cd1b9ad94a9a53a1d2e117cfa53c5521e7e12e69e46aa273717139670c55` | `out/t59-android-foundations.elf`，10,712 B，ELF64 little-endian AArch64 EXEC，`llvm-nm -u` 无未定义符号 |

| T59 ramdisk 产物 | 大小 (B) | SHA-256 | 内容或性质 |
|---|---:|---|---|
| `out/t59-android-foundations.cpio` | 11,068 | `418a755853205381886ab7be668a9619c01216a6af7028debddc9c312d30876a` | newc 仅含 `dev`（空目录）、`init`（上述 ELF，权限 0755）与 `TRAILER` |
| 确定性 gzip ramdisk | 4,939 | `628d2874af7cfb45d5b5d13dfef2f98b53067ed61a447efaa9ebc07023e6e1d9` | 由上述 newc 确定性压缩，长度供 LK 新鲜度核对 |

经 `pack-boot-v2` 与 `pack-miniuser-boot` 打包得到下表候选。新的通用验证器 [`scripts/verify-boot-ramdisk.py`](../scripts/verify-boot-ramdisk.py) 以同内核中间模板、候选镜像、`Image.gz` 与 gzip ramdisk 为输入，**实际 11 项全部 PASS**。

| boot 候选构成 | 值 |
|---|---|
| 私有候选 | `out/boot-t59-android-foundations.img`，11,341,824 B（5,538 × 2,048 B），SHA-256 `91f2be0e673209be47d4e40eadcbcbdb57b28556bbcf099fc6f3ca97cafabad0` |
| 内核载荷 | 11,202,845 B，加载地址 `0x40080000` |
| ramdisk 载荷 | 4,939 B，加载地址 `0x51b00000` |
| 原厂尾部 | 135,168 B，原样保留 |

| # | `verify-boot-ramdisk.py` 校验内容 | 结果 |
|---:|---|---|
| 1 | Android boot v2、页大小 2,048 B | PASS |
| 2 | 模板与候选头部的内核大小均等于 `Image.gz` 长度 | PASS |
| 3 | 候选内核载荷逐字节等于 `Image.gz` | PASS |
| 4 | 候选与模板的内核载荷相同 | PASS |
| 5 | 候选 ramdisk 载荷逐字节等于新 gzip ramdisk | PASS |
| 6 | 模板 ramdisk 已替换，不是沿用旧载荷 | PASS |
| 7 | 内核与 ramdisk 加载地址均保持 `0x40080000` / `0x51b00000` | PASS |
| 8 | `second` 与 `recovery_dtbo` 阶段均未使用 | PASS |
| 9 | cmdline 与头部字段 608..1631 未改 | PASS |
| 10 | boot v2 ID 摘要等于 `SHA1(kernel + ramdisk + second)`，本轮 `second` 为空 | PASS |
| 11 | 模板与候选的尾部 DTB/data 相同，原厂区域未改 | PASS |

## 真机前离线 QEMU：四组 T59 用例和向后兼容

在 WSL 中以临时的 QEMU virt 镜像与合成 ext4 测试，不触碰真机分区：

```sh
python3 -B scripts/qemu-t57.py --capture-exit --android-foundations out/boot-t59-android-foundations.img out/t57-lp-head.bin
```

| 用例 | 存储结果 | 受控退出链 | T59 基础能力标记 | 整组判定 |
|---|---|---|---|---|
| `clean` | `mounted=5 init=1` | `HOLD → EXIT → 预期 PANIC` | 三条期望标记全部命中 | PASS `FOUNDATIONS` |
| `metadata` | `mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | 三条期望标记全部命中 | PASS `FOUNDATIONS` |
| `ext4` | `mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | 三条期望标记全部命中 | PASS `FOUNDATIONS` |
| `device` | `mounted=0 init=0` | `HOLD → EXIT → 预期 PANIC` | 三条期望标记全部命中 | PASS `FOUNDATIONS` |

四组实际均命中以下三条期望输出：

```text
T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1
T57: FOUNDATION selinuxfs=1 enforce=0
T57: FOUNDATION dm_control=1
```

回归同时确认开关没有污染旧路径：不带 `--android-foundations` 运行旧 T58 候选，四组仍全部 PASS，`clean` 为 `mounted=5 init=1`、其余三组为 `mounted=0 init=0`，均有 `HOLD EXIT PANIC` 且**没有** `FOUNDATIONS`；[`scripts/t57-console.py`](../scripts/t57-console.py) 对旧 T58 日志默认仍 PASS，加上 `--android-foundations` 会因缺少 `FOUNDATION` 而正确拒绝。QEMU 只是上机前的离线模拟，其结论已被后续真机证据超越。

## 真机授权、写入与回滚边界

用户明确选择“**授权 T59 真机测试，我在场可手动恢复**”，并单独授权了本轮候选的完整 SHA-256。历史 T58 授权不覆盖 T59；本次是独立测试。

| 阶段 | 实际操作与核对 |
|---|---|
| 测试前环境 | recovery 内为 root、uid 0；重新从设备读取完整 64 MiB（67,108,864 B）到私有 `out/pre-t59-boot.img`，SHA-256 与原厂 boot `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` 一致 |
| 暂存候选 | 设备端 `/tmp/t59-boot.img` 的哈希与本轮候选 `91f2be0e673209be47d4e40eadcbcbdb57b28556bbcf099fc6f3ca97cafabad0` 一致 |
| 唯一写入 | 仅覆盖 `boot` 前缀：`dd bs=2048 count=5538 conv=fsync`，返回 0，随后 `sync`；即只写候选的 5,538 个 2,048 B 块（11,341,824 B） |
| 写入后回读 | 完整 boot 分区 SHA-256 为 `baccc9296c507e4cd00a27cd96def0d0c41d8d8c889e8c2633e24632cb3f542f`，与本地“以候选替换本次备份前缀、保留原尾部”的预测一致；`recovery`、`vbmeta` 摘要未变 |
| 未做的事 | 没有格式化，没有写其他分区；没有把测试镜像写入 `recovery` |

### 启动观察与证据取回

`adb reboot` 仅发起一次，时间为 2026-12-20 13:38:18.234（UTC+08:00）。约 2.3 秒后设备从工具视野消失；工具首次重新看到设备时已是 `adb reboot` 后第 78.1 秒，停在 recovery，`/proc/uptime` 为 7.50 秒，`ro.bootmode=recovery`、`ro.bootreason=reboot_longkey`，`/sys/fs/pstore` 为空。**工具没有连续观测中间重启次数，不推断自动回滚或稳定恢复**；可核对的事实是最终原厂 recovery 可操作，且取回的控制台是新 T59 证据。

取回证据前先核对 boot 仍为测试哈希，再抓取 expdb。私有原厂备份、原始 expdb 与新控制台均未上传。

| 私有证据或核对项 | 大小与行数 | SHA-256 |
|---|---|---|
| `out/expdb-after-t59.bin` | 20,971,520 B | `5a0348d0f6a5a35947505189841a67eca9adf7d7135650e5a48f2d4ed72dec20` |
| `out/t59-console.bin` | 36,697 B，457 行 | `1f359148f155d001d616f7581a490048b7b00b2be998c74524d5fda976abd7f4` |
| T59 boot 候选（回读前核对设备哈希） | 11,341,824 B | `91f2be0e673209be47d4e40eadcbcbdb57b28556bbcf099fc6f3ca97cafabad0` |

以 `--capture-exit --android-foundations --save-local out/t59-console.bin` 运行 [`scripts/t57-console.py`](../scripts/t57-console.py)，退出码 0，输出 **PASS**。本文只保留脱敏标记、时间与摘要，不粘贴原始日志。

## 真机证据：确认加载并执行了本轮新候选

| 证据层 | 本轮观察 | 判断 |
|---|---|---|
| LK 加载记录 | `kernel real kernel_sz=0x00aaf11d`；`booting linux @ 0x40080000, ramdisk @ 0x51b00000 (4939)` | `0x00aaf11d` 正是 T59 `Image.gz` 的 11,202,845 B；4,939 B 正是新 ramdisk。此前 T58 的 ramdisk 为 4,242 B，因此这次不是把旧快照误认作新结果 |
| 内核 banner | `6.12.97-gf9211ef4472f-dirty ... #69 SMP PREEMPT Sun Dec 20 13:29:31 CST 2026` | 与 WSL 构建的新 `#69` 一致，区别于 T56/T58 的 `#68` |
| 设备树与诊断入口 | T47FDT 正常展开内嵌的 32,157 B 主线 FDT；0.517433 s 执行 ramdisk 的 `/init` | 诊断 PID 1 确实进入执行阶段；它不是 Android `init` |
| 用户态标记与私有新控制台 | `LAYOUT confirmed=5`、三条 `FOUNDATION` 成功标记、`DONE`→`HOLD`→`EXIT` | 仅新 ELF 具备 T59 检查分支，旧 T58 日志不能通过带 `--android-foundations` 的严格校验 |

## 真机结果：启动日志与基础能力探针

以下时间为内核启动后的秒数，内容为经过筛选的启动日志；不发布整份控制台。

| 内核时间 (s) | 脱敏日志 | 证据意义 |
|---:|---|---|
| 0.006324 | `LSM: initializing lsm=capability,selinux` | 本次启动的活跃 LSM 初始化包含 SELinux |
| 0.007029 | `SELinux: Initializing.` | SELinux 框架实际初始化 |
| 0.451121 | `device-mapper: ioctl: 4.48.0-ioctl (2023-03-01) initialised` | 内建 Device Mapper 的 ioctl 层完成初始化 |
| 0.489190 | `Key type .fscrypt registered` | fscrypt 密钥类型注册 |
| 0.490386 | `Key type fscrypt-provisioning registered` | fscrypt provision key 类型注册；仅基础设施日志，不是 FBE 实际启用证明 |

### 既有用户态检查仍通过

[`scripts/user-storage-init.c`](../scripts/user-storage-init.c) 先完成 T58 共用检查，再进入 T59 分支。0.523071 s 出现 `T57: ENTER pid1`，0.779279 s `LAYOUT confirmed=5`，随后五个真实逻辑分区均只读挂载并成功卸载，`ret=0`；0.830462 s 输出 `T57: DONE mounted=5 init=1`。

| 分区 | 只读挂载并卸载（`ret=0`） | T58 共用文件检查结果 |
|---|---|---|
| `system` | 成功 | `INIT elf64=1`、`INIT rc=1`，`build.prop` 首字节检查为 `1` |
| `vendor` | 成功 | 所查根路径 `build.prop` 首字节为 `1` |
| `product` | 成功 | 所选根路径 `build.prop` 首字节检查为 `0` |
| `system_ext` | 成功 | 所选根路径 `build.prop` 首字节检查为 `0` |
| `odm` | 成功 | 所选根路径 `build.prop` 首字节检查为 `0` |

`INIT elf64=1` 仅表示 `system/bin/init` 的文件头检查通过，`INIT rc=1` 仅表示读到 `init.rc` 首字节；两者都没有执行 Android 代码。`build.prop=0` 只表示探针所选直接路径未读到首字节，符号链接或路径布局都可能影响，**不推断文件不存在或分区损坏**，边界与 T58 相同。

### T59 基础探针的三条实际输出

| 用户态时间 (s) | 实际脱敏标记 | 对应结果 |
|---:|---|---|
| 0.831123 | `T57: FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1` | binderfs 挂载成功；控制节点与三个默认设备节点全部经 `statx` 确认为存在；随后卸载，无错误标记 |
| 0.832218 | `T57: FOUNDATION selinuxfs=1 enforce=0` | selinuxfs 挂载成功；只读打开 `enforce` 并读到 `0`，说明内核此时为初始 permissive；随后卸载，无错误标记 |
| 0.832918 | `T57: FOUNDATION dm_control=1` | `/dev/mapper/control` 存在；到此为止，没有执行任何 DM ioctl 或映射操作 |

三条标记与上节内核初始化日志互相印证，并经严格真机控制台校验。它们证明的是内核接口和默认状态，不是 Android 用户态已经使用这些接口。

## 受控退出、预期 panic 与错误观察

| 时间 (s) | 脱敏标记或事件 | 说明 |
|---:|---|---|
| 0.830462 | `T57: DONE mounted=5 init=1` | T58 共用存储检查完成 |
| 0.831123–0.832918 | 三条 `T57: FOUNDATION ...` | T59 新增探针完成并全部成功 |
| 0.833429 | `T57: HOLD pid=1` | 所有检查完成，进入留证等待 |
| 2.833865 | `T57: EXIT pid1 reason=diagnostic-complete after_s=2` | PID 1 按设计主动 `exit_group(0)`；距 `HOLD` 约 2.000436 秒 |
| 2.834636 | `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000` | 受控退出触发预期 panic，以保留本轮活动控制台证据 |
| 2.853811 | panic 结束标记 | 证据链完整 |

该 panic 是留证设计的一部分，不是新故障；看门狗仍可能因此复位候选，不据此声称自动回滚或稳定运行。校验器结果中 FATAL 项已排除 Oops、BUG 与 WARNING，本轮无 EXT4 错误。`socinfo` 的 `-ENOENT`、`sound` 的 `no of_node`、`musb dr_mode -22`、ramoops 已初始化后第二 probe 的 `-22`、`pstore` 写入错误 `-28` 等属于既有可选基线，与 T58 同类；除预期的诊断退出 panic 外，未观察到新的 T59 错误。

## 恢复：首次暂存丢失未写数据，重新推送后完整还原

重启清空了 recovery 的 `/tmp`，因此首次恢复尝试不可用；如实记录如下，不把失败尝试算作成功，也不夸大其影响。

| 恢复步骤 | 实际结果 |
|---|---|
| 首次从 recovery 暂存恢复 | 原 `/tmp/pre-t59-boot.img` 已不存在；恢复脚本 `restore_rc=1`，未写入任何数据，恢复未成功 |
| 重新推送原厂备份 | 从 PC 把测试前本次完整备份推送至 `/tmp/restore-original-boot.img`，设备端哈希与原厂备份 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` 核对一致 |
| 完整还原 boot | `dd bs=4M conv=fsync` 写回完整 64 MiB，返回 0，随后 `sync` |
| 最终状态 | 回读分区摘要全部等于测试前原厂基线；设备 mode 为 recovery，原厂 recovery 可操作 |

| 最终回读范围 | SHA-256 | 核对 |
|---|---|---|
| `boot` 全分区 | `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721` | 等于测试前本次备份与原厂基线 |
| `recovery` 全分区 | `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551` | 等于测试前原厂值 |
| `vbmeta` 全分区 | `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606` | 等于测试前原厂值 |
| `super` 前 274,432 B | `bc28ab1303fc64b9356268c01dd9b195c7c35e26bd14b043689d8658c6ee7786` | 等于测试前原厂头部摘要 |

恢复目标是原厂 `boot`、`recovery` 与 `vbmeta` 等基线，不把候选留在设备上。**没有在恢复后再次重启去确认 Android 正常启动**；最终停在原厂 recovery，不能宣称 Android 已启动或可日常使用。

## 本轮推进与后续工作

| 已推进 | 仍待完成 |
|---|---|
| 从 T58 的五个分区只读检查，推进到在真机验证 Android 用户态所依赖的 Binder/binderfs、SELinux 初始状态和 Device Mapper 控制接口；确认是 `#69` 新内核执行了新探针 | 完整根文件系统准备与 first-stage `init`；Android SELinux 策略加载和 enforce；Binder 实际服务与 IPC；dm-verity 真实映射、AVB 哈希树验证；FBE/文件完整性实测；显示、zygote、SurfaceFlinger/UI 与 framework |

任何后续真机测试仍需要单独授权、独立备份和现场手动恢复方案。本轮没有引入通用刷机步骤，也不把一次探针 PASS 扩展为对其他设备、常驻模式或完整 Android 启动的保证。
