# T135 离线密钥来源探针候选：最终构建通过离线回归，尚未上真机或修复 FBE

**记录日期：** 2026-12-22（UTC+8）。**性质：** T135 只是**离线只读诊断内核候选**，用于补足 T134 后无法区分 vold 读 DE `version` 错字节究竟来自密钥代次不匹配还是算法路径的证据缺口。它**没有刷机，没有新硬件授权或真机试验，没有修复 FBE，也不是桌面**。手机仍保留 #118 纯 RAM 显示基线（SHA-256 `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`）与原 recovery，电量 93%；已消耗 marker（包括 T120/T131/T132/T133/T134 等）永久保留、永不复用。本页只公开安全摘要；原始日志、密钥、描述符、设备标识、私有草稿及构建/启动二进制均不提交。

## English abstract

T135 is an offline-only diagnostic kernel candidate, not a flash, a new hardware authorization, a repair for FBE, or a desktop. The final #135 build passed a QEMU TCG regression that proves only that the existing boot, timer, bounded RAM uplink, single recovery request and synthetic COW base-disk boundary still work; the synthetic init does not invoke real vold/fscrypt, and zero `T135K` runtime events were emitted. Host synthetic crypto checks passed 10/10, and QEMU TCG on the original T134 ARM64 kernel passed `xts-aes-ce` direct operations 10/10 and `blk-crypto-fallback` cases 3/3, but neither covers real silicon, a real device, or the actual wrong-byte cause. The probe logs non-secret key metadata and bounded path/write classes only. Code review and disassembly confirm the final UAF fix and caller-label whitelist; they do not prove field behavior. Any future phone work is a separate plan requiring new authorization, a fresh one-time identity and durable marker, original policy/enforcing, COW/read-only boundaries, and sufficient return margin; old consumed markers must never be reused.

## 1. 候选定位与不变量

- **T134 的证据缺口。** 真机日志已显示 vold 读取 DE `version` 时长度为一字节但内容不等于明文 `"1"`；XTS 无认证，错密钥材料/派生、nonce/tweak、旧密文或候选回退缺陷都可能无报错地产生错字节，现有日志无法唯一归因。T135 的目标是取得“本轮内核对象装载/复用、成功建钥及 vold 对密钥目录的写入类别”证据，辅助区分密钥代次与算法路径，不是预先判定某一根因。
- **只观测、不改语义。** 探针不修改密钥、IV、数据、返回值、密钥选择、密码学运算、计数器、文件系统写路径、SELinux、COW/只读保护、MMC guard、回程定时器或 tty 上行；也不自动删除、重建、伪造或回写真实 key/version。
- **日志最小化。** 只输出非秘密类别、数值元数据、启动内序号与布尔结果；不记录 key bytes、descriptor、identifier、hash、serial、内核地址、明文、密文或文件内容。`tag` 是本次开机内核对象装载序号，绝非从密钥材料派生。

## 2. 源码增量：四文件、三类非秘密事件

- **`fs/crypto/fscrypt_private.h` + `fs/crypto/keyring.c`：对象序号与 add/reuse。** 在 master-key 对象增加仅本次开机有效的小整数 `mk_t135_tag`。`key_add_call` 在调用添加路径前记录白名单 `caller`、`spec_type`、`hwwrapped`、`size`、`from_keyring`；`key_add_rc` 记录类别与 `rc`。新分配并发布的对象分配 boot-local tag 后输出 `key_new`（tag、caller、spec_type、hwwrapped、size）；命中已有对象则输出 `key_reuse`（tag、caller、spec_type）。`key_new` 只表示本轮新建内核对象，不证明材料是新生成的。
- **`fs/crypto/keysetup.c`：成功建钥的 `use`。** 仅当 per-inode 密钥建立成功，才在 **64 条**预算内记录白名单 `caller`、对象 `tag`、`hwwrapped`、`size`、`policy_v`。这是“inode 建钥成功”事件，不是每次文件读取，也不直接绑定 `version`；预算可能先被其他 inode 耗尽。
- **`fs/f2fs/file.c`：vold 密钥目录写入分类。** 仅观察 F2FS `write_iter` 返回后的结果。要求 EUID 0、当前可执行文件解析为 `/system/bin/vold`、写入路径在 `/data/misc/vold/user_keys/` 下、未 unlink 且 `boottime < 35 s`；仅匹配事件消耗 **512 条**预算。日志固定 `caller=vold`，记录 `kind`、`count`、`off`、`result`，不记录文件内容。
- **路径类别定义。** `kind=1` 为叶名 `version`；`2` 为 `encrypted_key`；`3` 为 `secdiscardable`；`4` 为 `keymaster_key_blob`；`5` 为路径名含 `.tmp`/`temp` 的临时名启发式；`6` 为其他符合受限前缀的文件。分类只用于线索，不是文件内容或加密语义判定。

## 3. 独立审查修正与最终产物

- **初版确有 UAF 风险，最终已改。** 早期草稿在 `add_new_master_key` 将对象挂入 hlist 并解锁后，再解引用 `mk` 的探针字段，存在真实的生命周期/并发风险。最终代码在发布**之前**用 `atomic_inc_return` 取号、写入对象字段，同时把 tag、`hwwrapped`、`size` 保存到局部变量；解锁后只打印局部值。最终 `vmlinux` 反汇编确认解锁后不再解引用该对象。早期草稿或中间调试构建的哈希、PASS 与日志都不是最终结论，本页不把它们列为最终产物。
- **输出归属已白名单化。** 原始任务 `comm` 不再直接输出；keyring/use 只回报 `vold`、`init`、`other` 三个字面类别，`key_write` 在验证可执行路径后才固定输出 `caller=vold`。最终独立审查认为 UAF 修复有效、白名单化未引入新缺陷，**无剩余必修阻断**；这属于源码审查与反汇编结论，不是运行时安全性证明。
- **构建与身份。** 以最终 T134 树为基线，编译命令为 `make -s -j12 ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=135 Image.gz`，返回 0、约 23.5 s、无编译输出。启动 banner 为 Linux `6.12.97`、`#135 SMP PREEMPT Tue Dec 22 20:22:42 CST 2026`；解压后的 raw Image 中六种 `T135K` 格式（`key_add_call`、`key_add_rc`、`key_new`、`key_reuse`、`use`、`key_write`）各出现一次，证明格式已编入最终镜像，不等于已运行。
- **最终哈希。** 只以下列最终审查后产物为准；原始二进制、系统映射与私有证据不进入 Git，公开的 `T135K` 文件名仅指向源码增量，不是二进制发布。

| 最终产物 | 字节数 | SHA-256 |
|---|---:|---|
| `Image.gz` | 11577329 | `650fdf7b78fbf683a7766b33124153e4b73e04f434733feb9118f65921efe781` |
| 解压 raw `Image` | 32311304 | `9079abb4ad63026d292867ac4101825a9996d596c4dba82785b5fc2af6e66fe7` |
| `vmlinux` | 337869640 | `3ffc08aff35cdd3fa03fc4a3ebb39edf99de07bcc46005efdfa548e14291d7a3` |
| `System.map` | 6938880 | `936074def67c6dffeba70e5622c6dda55d3c6d673e13798493a0e90d1523de9a` |
| `.config`（与最终 T134 相同） | 243344 | `ca461d6c50a2a5166c48687ca47c05d32f2d4202eb4c1acedaf6147de936f794` |
| `t135-keytrace-wip.patch`（公开文本） | 5690 | `96282ea52c259caf7e40d37e889a35d4b8e7ff951274900a15b8edd07b831441` |

## 4. 离线验证结果与各自边界

### 4.1 最终 T135 镜像：QEMU/TCG 启动回归 PASS

- **环境与身份。** 用上表最终 `Image.gz`（SHA-256 `650fdf7b…efe781`）实际启动 QEMU 8.2.2、纯软件 TCG、`cortex-a53` 单核、512 MiB RAM、无网络、无真实盘；合成桩载入最终 raw Image，最终运行只写临时合成基盘。这是离线替身回归，不是 MTK 真机、不是硬件启动。
- **既有路径未回归。** 观察到 T133 timer `KERNEL_RETURN armed timeout_ms=5000`、`REAL_INIT_START`，隔离子进程替身正常退出 status 0；`T119Q: PASS … snapshots=8 RAM=8`，八路合成 COW 读写验证通过。日志只有一次 recovery 请求，合成 COW base disk 前后 SHA-256 均为 `6a8d7df6c052a89ba7f2f38fd182a01dcce72d468f72691bb91a791f7f18fb83`。相对 T134 未发现新增 WARN/Oops，亦无 Kernel panic/BUG 等新告警。
- **纯 RAM 上行仍被独立校验。** 最终 #135 的 QEMU 帧为 **30453 B**；日志内核侧 `crc32=b140ba04` 与主机独立 `zlib.crc32` 的 `0x4ebf45fb` 按位取反一致，帧 BEGIN/END、长度及传输确认均通过。该长度是本次 QEMU 合成运行的上行量，不是真机 T134 的 140724 B。
- **PASS 的严格上限。** 合成的 `enforced-virtual-init` 不加载原厂 SELinux 策略，不运行真实 Android init/vold/Keystore，不调用真实 fscrypt、F2FS 用户数据解密或密钥服务。最终运行中 `T135K` 探针输出为 **0 条**：不是探针失败，也不是隐私/并发安全验证，而是替身没有走被观测路径。它只证明最终二进制未破坏既有启动/计时/上行/recovery，**探针代码路径未在真机或实际 vold 上验证，不证明 UAF 测试之外各字段安全，更不能证明能修复或解释真机错字节**。

### 4.2 主机合成 v1 KDF/AES-XTS/AF_ALG：10/10 通过，但不覆盖目标内核

使用公开合成种子的 x86_64 主机用户态测试（OpenSSL/内核 AF_ALG 软件实现），KDF、AES-XTS、合成 version 加解密与错误输入观察共 10 项通过。测试未用真实密钥/密文、未运行编译后的目标 `fs/crypto`、F2FS 镜像或整个块层 fallback 路径。它说明通用算法与字节转换可以自洽，也展示 XTS 无认证时正确输入恢复 `"1"`、错误密钥/nonce/tweak/密文可静默产生随机样字节；**主机 10/10 不能代替目标 ARM64 或真机结果，不能解释本次真机错字节来自哪一项。**

### 4.3 QEMU ARM64 原 T134 内核：CE 直调 10/10、fallback 3/3，仅 TCG 排除性证据

- 实际启动的是**原 T134 ARM64 镜像**而非 T135 候选。QEMU TCG 中 `xts(aes)` 解析到 `xts-aes-ce`：直接内核接口的 5 个 4 KiB 单元（不同合成键/DUN）加密、解密操作 **10/10** 通过；`blk-crypto-fallback` 的 4 KiB、8 KiB（DUN 7→8）与 4 KiB 单测共 **3/3** 通过，覆盖写入、无密钥原始回读密文与带加密上下文回读解密，原始密文与独立期望一致。
- 向量是固定、公开、自生成的合成 key/明文/tweak，经主机 OpenSSL/AF_ALG 交叉核对，不是真机密文或官方向量。QEMU TCG 软件模拟 CE 指令，不等同真机硅片、真实 Cortex-A53、真实 F2FS/vold 路径或硬件 inline keyslot。结果仅排除“该内核编译出的软件 CE 路径/fallback 对正确输入与正确 DUN 必然算错”，**不能证明真机错误字节的根因，也不能覆盖真机密钥来源、实际 nonce/密文或驱动时序**。

## 5. 已知限制与缺日志的正确读法

- **`tag` 不是密钥新鲜度证明。** `key_new` 只说明本轮新建了内核对象并取得开机内装载序号；即使 vold 重新装载同一持久密钥也会得到新序号。要判断是否新生成/轮换，必须结合写入类别与 `key_add/reuse/use`，且受下列路径盲区限制。
- **`use` 不是读取次数。** 它只在 per-inode 成功建钥后记一次，不覆盖每次读取，不绑定 `version`，且 64 条预算可被更早的 inode 耗尽；缺少 `use` 不能断言密钥未使用。
- **`key_write` 视野有限。** 只跟 F2FS `write_iter` 的一个入口，限 EUID 0、解析后 exe 为 `/system/bin/vold`、位于指定密钥前缀、`boottime < 35 s`、匹配至多 512 条。它不覆盖 `mmap`、`O_TMPFILE`、`mkdir`、`unlink`、`truncate`、rename 置换等路径；rename 可绕过终名记录或只留下临时名。缓冲写返回正数也不等于已落盘、持久化或 COW 下原盘已改。
- **`kind=5` 只是命名启发式。** `.tmp`/`temp` 子串可能漏报或误收非典型叶名，其他 kind 也只是受限目录内的文件名分类；都不能替代真实内容、密钥来源或密码学校验。**无某类日志不等于未使用、未写入或未发生**；T135 仍是非干预观测，不修 FBE、不解锁、未到桌面。

## 6. 取证校准、剩余未知与下一步

- **旧提取件偏移不可当真实运行时地图。** 本地旧 Android 13 提取的 `vold`、`keystore2` 及若干 linker/lib 与 T57 真机 `statx` 大小不一致，旧提取并非当前设备系统分区副本。因此早期仅按本地偏移给出的函数/地址解释只能参考；T134 对 `Version mismatch` 的语义仍由真实日志支持，最终 T135 探针基于内核通用路径与日志所证路径，不依赖这些旧偏移，也没有用其决定挂钩点。
- **`keystore2` 自身退出原因仍未解决。** T117/init 只能确认其线程组主动调用 `exit_group(1)`、不是直接信号/OOM；真正错误文本位于 logd 的用户态缓冲，不在内核纯 RAM 上行中。缺失/不匹配运行时库的静态推测不等于实证：后续需在另行授权范围内取得真实 `dm-0`/system 的只读副本做校准，或获准读取 logd 缓冲；本次未读取、未解决。
- **后续仅是计划，不是授权或修复。** 若继续真机诊断，必须重新取得独立授权，使用新的一次性身份与新耐久 marker，绝不重用旧已消耗 marker；保持原策略/enforcing、COW 与物理存储只读边界，不改删真实 key/version，不用配置或探针冒充修复。还要按实测约 27.6 s 延时预留足够回程余量。T135 是离线候选，没有新硬件事实可报告。

## 7. 公开增量补丁

[`patches/t135-keytrace-wip.patch`](../patches/t135-keytrace-wip.patch) 是本次公开的文本增量，SHA-256 见最终产物表。它仅适用于 **T134 最终 bring-up 树**，四个源码文件为 `fs/crypto/fscrypt_private.h`、`fs/crypto/keyring.c`、`fs/crypto/keysetup.c`、`fs/f2fs/file.c`；不是可独立应用到上游 Linux 的通用补丁，也没有随它发布任何内核镜像、`vmlinux`、原始日志或私有取证报告。
