# T61d 真机里程碑 · Android 13 真实动态 toybox 在 ACK Linux 6.12 上加载并正常退出（2026-12-20）

**真机已运行真实的动态链接 Android 程序并正常退出。** 在 Redmi 9A（`dandelion`，MT6762G）的 ACK Linux 6.12 `#69` 内核上，T61d 用自写只读诊断 PID 1 建立五个规范只读根、以只读 bind 暴露当前 Android 13 的 exploded runtime APEX，然后由子进程 `execve` 真实 `/system/bin/toybox true`。父进程实际记录 `T61: WAIT pid=114 exited=1 code=0 signal=0`：**正常退出，成功码 0**。运行时 linker 只报告缺少生成的 linker configuration 并回退的警告。这不是 toybox 自述，也不是只读到 ELF 头；是在真机上由 Android runtime linker 加载真实动态程序、解析依赖并完成执行的可核对结果。

**严格边界：这不是完整 Android 启动。** T61d 没有运行 Android `init`、zygote、UI、服务或 SELinux 策略；没有加载策略或验证 enforcing，没有 AVB/dm-verity 验证，也没有写 `super`、`userdata`、`metadata` 或其他真实分区。`toybox true` 没有应用业务输出，仅捕获到 linker 的一条警告。设备按最新测试约定保留 T61d 测试 `boot`，未恢复，不能据此写成 UI、显示或 Android framework 已启动。

## 里程碑结论与证据边界

| 结论 | 真机直接证据 | 能说明什么 | 不能说明什么 |
|---|---|---|---|
| 真实 Android 13 动态 toybox 已加载并正常退出 | T61d `DUP kmsg=3 fd1=1 fd2=2`、`CHROOT pid=114 ret=0`、`EXEC name=toybox pid=114`、随后无 `EXEC ret`，最终 `WAIT pid=114 exited=1 code=0 signal=0` | `execve` 已成功替换子进程映像；真实 `/system/bin/toybox`（当前实机 501,744 B）经 runtime linker 完成动态加载、依赖解析及 `true`，以成功码 0 正常退出 | 不是 Android `init` 或框架启动；未验证 Binder 服务、zygote、策略、显示、挂载之外的系统服务或完整 rootfs 启动 |
| 只读规范根与真实 runtime 布局可用 | T61d 五个规范只读根仍 `mounts=5`，`exploded_bind` 成功 `ro=1`；`/system/bin/linker64`、`libc.so` 等在 T61b/c 已观察到指向 `/apex/com.android.runtime/…` | 真实实机采用 exploded APEX 目录并可经只读 bind 放进规范根，供真实动态程序使用；不是下载旧固件推断 | 不等于 Android APEX 标准压缩 `.apex` 文件流程已在真机成功；exploded bind 是当前非原厂系统的适配路线 |
| linker 警告有界且程序最终成功 | T61d 经 kmsg 捕获到 `linker: Warning: failed to find generated linker configuration from "/linkerconfig/ld.config.txt"`，随后正常退出 0 | 缺少该生成配置时 linker 给出警告并回退，最终仍完成加载与执行；没有证据显示该警告导致失败 | 只捕获到这一项 linker 警告，不等于证明无其他运行时问题；`/linkerconfig/ld.config.txt` 生成/完整性、回退配置完整性与正式 Android init 的配置准备仍待推进 |
| 最终组合成功，不把 T61c 的 SIGABRT 草率归因 | T61c 已越过 exec，但 `WAIT pid=113 exited=0 code=0 signal=6`，由 SIGABRT 终止；T61d 正常退出 0 | T61c 不是成功退出；T61d 最终组合修复或绕过了失败条件 | T61d 同时加入 stdout/stderr 捕获与 proc/sysfs/devtmpfs 诊断挂载，且 T61c 当时未捕获 stderr；不能唯一归因于某一项、不能说已单独隔离哪一个修复 |
| 设备与测试约定 | T61b/c/d 连续真机运行均保留 boot；最终 T61d boot 回读 `d99bf25a…eea0`，未恢复 | 用户恢复真机操作后的连续实验确实执行；T61d 证据链、清理与保留状态一致 | 不把保留测试 boot 写成自动恢复、稳定常驻或 Android 已启动；本发布任务本身未运行 ADB |

## 真机时间线与恢复操作

用户此前因另一台手机排查要求完全不要碰 ADB，相关文档一度只记录 T61b/T62 离线进展。其后用户说“好了”，真机操作恢复，T61b 首先在真机只读运行并验证离线发现/回退设计；随后 T61c、T61d 连续迭代。三次均为单独真实运行，均保留测试 boot，没有恢复为测试前镜像。

| 阶段 | 代码与运行时状态 | 重启与回到 recovery 的观察 | boot 保留结果 |
|---|---|---|---|
| T61b | 提交 `9b6dc88c3a74ac008b119663a9583b2f2c28bfe8`；验证受限目录、链接、严格常规文件发现，确认实际是 exploded APEX 布局；runtime 未挂载，toybox 仍 ENOENT | `adb reboot` 于 2026-12-20 16:18:42.514（UTC+08:00），约 2.3 s 后断开；首次重新看到为启动后 76.2 s，停在 recovery | 保留 T61b boot；整分区回读 `b65c8664895706ad27009ed88e31b617efa60272ac4cfdfb3ab065d0f3452924`，`recovery`、`vbmeta` 保持基线 |
| T61c | 提交 `2d2680979d37fabc927eeeb34a3f1c40f189d95f`；新增 `T61_EXPLODED_APEX`，只读 bind 真实 exploded runtime，子进程越过 exec，但被 SIGABRT 终止 | `adb reboot` 于 16:25:53.485（UTC+08:00）；首次重新看到为启动后 84.4 s，停在 recovery | 保留 T61c boot；整分区回读 `f07bbcd85210c86f58059852a99c3ca1c7ee2c184ab558e3895494477c478c83` |
| T61d | 提交 `b9d5e311b31a3a4be33a2a15a4a42818750602ff`（+73 行）；新增 `T61_EXEC_DIAGNOSTICS`：子进程 `dup3` 将 kmsg 通道接到 fd1/fd2 捕获 stdout/stderr，并在规范根内挂 proc/sysfs/devtmpfs 诊断；真实动态 toybox 正常退出 0 | `adb reboot` 于 16:32:50.094（UTC+08:00），约 2.3 s 后断开；首次重新看到为启动后 80.4 s，停在 recovery | **最终保留 T61d boot**：预测与整分区实际回读均为 `d99bf25a2d2832b73bd26b883594d376b540b90f199e3ef4d962253f0f79eea0`；`recovery`=`4d39e59f…bd551`、`vbmeta`=`0038b749…6a606` 原基线未改 |

观察到重新出现于 recovery 的时间只作实际记录；工具未连续观察中间重启次数，不推断复位次数、自动回滚或稳定恢复。T61b/c/d 的最终保留是遵照用户“测试完不需要恢复 boot”的约定，并非恢复失败。

## 代码演进与离线产物摘要

T61_ROOT_DISCOVERY、T61_EXPLODED_APEX、T61_EXEC_DIAGNOSTICS 均为条件编译宏；相关提交已推送并合入 `main`，本轮发布不含代码改动。内核始终复用 T59 `#69` 的同一份 gzip 载荷（11,202,845 B，SHA-256 `e9409886be0d99c0fbbac7b4e8b1ec23a87b28c9720986e2fcaf9a799100f8cb`），DTB 与尾部保持；每轮只更新诊断 ELF、ramdisk 与 boot 候选。旧默认/T57–T61 ELF 同源重编哈希保持逐字节一致，新宏不改变旧路径。

| 真机轮次 | 诊断 ELF 大小 (B) 与 SHA-256 | gzip ramdisk 大小 (B) 与 SHA-256 | boot 候选大小 (B) 与 SHA-256 |
|---|---|---|---|
| T61b | 34,848；`418d9e7d74c4021642d0189f65d23adc27d591b185cff641cadd7f0124a07941` | 14,242；`060463c76c3514ae1ee07dc6639ea2ebda7cc2a4b936d8eeb43526d38de3c550` | 11,350,016；`13ee464d56178ac2b7e7d182269ea3dab9e8da15995649eab246dbd85db8d8cd` |
| T61c | 39,432；`07d951baaab47a3529f2df2160ce6ae7e29499df1ab2232f62067bbc500b4ca8` | 15,366；`0f18a27bd65e62fb15cd96843ebdf1e744cef7a5f25d69673b95b77f1834356e` | 11,352,064；`7de590b67da2880c45f55af36712446a01d1a3e017171585e74ed4a61c1bc805` |
| T61d | 41,544；`c593b2c19c7f47b5bfe461689e010f4a55baae12f9b5541795c3d5ebb67daf13` | 16,088；`4ba75f946c5bc469af0e845bfadb8e3ea9666f21c1282106cb4b1eee358aff9e` | 11,352,064；`95866aa5020eeb842d999d36fc14c4d35ed820c97fa3ae69bcb0283f72957af8` |

T61d 通用 `verify-boot-ramdisk` 实际 **11 项全部 PASS**；T61b 先前也经该项核验。每轮完整读取 64 MiB boot 分区的预测/实际摘要一致，T61b/c/d 分别为 `b65c8664…452924`、`f07bbcd8…478c83`、`d99bf25a…79eea0`（完整值见上下表）。原始 ELF、ramdisk、boot、控制台均私有、不发布。

## T61b 真机：实际布局是 exploded APEX，发现已上机验证

T61b 的离线候选与会话前的暂停状态见历史报告 [docs/33](33-offline-t61b-and-t62-display-foundation.md)；用户恢复操作后，该候选在真机成功运行，旧的“仅离线、未上机”只描述当时，已被本节实机证据更新。

| T61b 实际审计项 | 真机读数 | 解释 |
|---|---|---|
| APEX 目录枚举 | `/system/apex` 有 26 项，全部没有 `.apex` 后缀（包括 `com.android.btservices`、`com.android.runtime`、`com.android.wifi` 等）；`match=none total=26 shown=26` | 当前非原厂 Android 13 的系统采用 exploded APEX 目录布局，不是旧假设的标准压缩 `*.apex` 文件；这解释旧精确文件路径/版本化回退为什么没有找到可打开文件 |
| `lib64` 筛选目录 | 筛得 `bootstrap`、`libbase.so`、`libc++.so`、`libc.so`、`libdl.so`、`libm.so` | 受限只读观察到的实际名称；不等于这些路径全是可直接打开的普通文件 |
| 关键符号链接 | `/system/bin/linker64 → /apex/com.android.runtime/bin/linker64`（目标长 38）；linker 链接到运行时的 `bin/linker`（36）；`/system/lib64/libc.so → /apex/com.android.runtime/lib64/bionic/libc.so`（46）；libm 同长 46；libdl 的 bionic 目标长 47 | T61b 只观察链接，不跟随到新根外执行；真实依赖指向 APEX runtime，而非旧固件的静态假设 |
| 普通文件形态 | `bootstrap/linker64`、`libbase`、`libc++` 为普通文件，不是符号链接 | 运行时提供混合布局：部分入口/库为实际文件，部分系统路径为运行时符号链接 |
| 严格常规文件探测 | `/system/bin/toybox` **501,744 B**、`init` 2,483,928 B、`bootstrap/linker64` 1,831,744 B、`libbase` 263,432 B、`libc++` 716,784 B、`build.prop` 7,052 B 可直接读取为常规文件；`linker64`、`libc`、`libm`、`libdl` 返回 `-ELOOP`（`-40`） | `-ELOOP` 是严格 `NO_SYMLINKS` 下遇到上述链接的结果，不是永久缺失或损坏；T61b 如实保留发现，不把 `-40` 当作“不存在” |
| 执行结果 | toybox exec 仍 `ENOENT`、退出127，原因当时 runtime 未挂入新根 | T61b 只验证发现与真实布局；动态程序尚未成功，无新 kernel Oops |

## T61c 真机：只读 bind exploded runtime，越过 exec 但 SIGABRT

T61c 根据真机发现改用 `T61_EXPLODED_APEX`：不再只沿标准压缩 APEX 文件流程，而是观察 exploded runtime，经只读 bind 把真实目录放进规范根，再由受控子进程尝试执行。该轮证明执行入口已替换成功，但程序**没有正常退出**。

| T61c 实际观察 | 真机读数或脱敏日志 | 含义 |
|---|---|---|
| 真实 exploded runtime | `/system/apex/com.android.runtime` 是目录，顶层含 `apex_pubkey`、`etc`、`apex_manifest.pb`、`lib`、`bin`、`lib64` | 当前 runtime 已是展开目录，不是可直接 loop 挂载的 `apex_payload.img` 文件 |
| 可读实体 | 严格常规可读：`bin/linker64` 1,831,112 B、`bin/linker` 1,309,680 B、`lib64/bionic/libc.so` 1,386,440 B、`apex_manifest.pb` 49 B；`apex_payload.img` 与 `apex_info.pb` 返回 `-ENOENT` | 实际 runtime 入口和库存在可读；exploded 目录本来不按旧 zip payload 文件布局，不能把 `apex_payload.img` ENOENT 写成 runtime 缺失 |
| 只读 bind | payload 方案未成立（`payload=0`）；对真实 exploded runtime 完成只读 bind，映射到 `/newroot/apex/com.android.runtime`，`STAGE t61_apex mounted=1 source=exploded_bind ro=1 mounts=5` | 不是可写覆盖、不是 loop5 压缩 APEX 挂载；只读 bind 成功，五个规范根同时在位 |
| 子进程与 exec | `T61: CHROOT pid=113 ret=0`、`T61: EXEC name=toybox pid=113`，之后没有 `EXEC ret` | `execve` 已成功替换子进程，真实 toybox 已进入运行；不能说 toybox 没有启动 |
| 最终等待结果 | `T61: WAIT pid=113 exited=0 code=0 signal=6` | `exited=0` 表示不是正常退出；`signal=6` 为 SIGABRT。**T61c 是被 SIGABRT 终止，不能写成成功退出 0** |
| 原因边界 | T61c 未捕获子进程 stdout/stderr，故无法定位当时 abort 的具体原因 | 不把 SIGABRT 草率归因于 linkerconfig、权限、缺 proc 或任一单因；只记录已越过 exec 但异常终止 |
| 清理 | 后续清理所有挂载 `ret=0`，无新 kernel Oops | 失败路径未漏清理；保留 boot 供下一轮改进 |

## T61d 真机：捕获 stderr 并准备最小诊断环境，真实 toybox 正常退出 0

T61d 在 T61c 的 exploded read-only bind 之上新增 `T61_EXEC_DIAGNOSTICS`：子进程用 `dup3` 将 kernel log 通道复制到 stdout/stderr（`T61: DUP kmsg=3 fd1=1 fd2=2`），从而把动态 linker 的 stderr 作为普通 kmsg 行读回；并在新根内挂 proc、sysfs、devtmpfs 诊断文件系统，随后仍保持 runtime 只读 bind 与规范根只读。这些是诊断与运行环境准备，不是启动 Android init。

| 顺序 | T61d 实际脱敏证据 | 解释 |
|---|---|---|
| 发现与 runtime 只读可用 | `DISC exploded_reg` 列出 `bin/linker64`、`linker`、`libc`、`libm`（233,376）、`libdl`（13,728）等可读；`apex_payload.img` 不存在 | 仍从当前实机 exploded runtime 读取，不把它误报成压缩 payload |
| runtime bind | bind 成功，`source=/system/apex/com.android.runtime ro=1 mounts=5` | 真实 runtime 进入规范根，仍只读；五个规范根同时在位 |
| 诊断伪文件系统 | `DISC diag`：proc、sys、dev 的 `mkdir=-17`（EEXIST）、`mount=0`、`mounted=1` 全部成功 | 三个诊断挂载到位；`-17` 是目录已存在，后续挂载成功。它们服务运行时诊断，不是 Android 策略/服务已启动 |
| 捕获通道 | `T61: DUP kmsg=3 fd1=1 fd2=2` | stdout/stderr 接到受控日志通道，本轮首次能读到 linker 的 stderr；不是应用正常输出 |
| 进入新根与替换映像 | `T61: CHROOT pid=114 ret=0`；`T61: EXEC name=toybox pid=114`；**没有 `EXEC ret`** | `execve` 返回只会在失败时打；缺该项结合后续成功等待，说明真实动态映像已成功开始执行 |
| 运行与等待 | 执行阶段约在 0.982 s 开始；等待期间内核约在 4.4605 s 输出 `random: crng init done` | 真实动态程序/运行时在真机执行过程中等待了熵初始化；不把等待或启动耗时用于宣称性能 |
| 捕获到的全部关键 stderr | `linker: Warning: failed to find generated linker configuration from "/linkerconfig/ld.config.txt"`（仅同一 linker 警告，可能分行显示） | 真实 Android linker 被实际调用并识别缺失的生成配置；警告后采用回退，程序未因此终止。没有捕获到其他 linker/应用输出 |
| 最终父进程等待 | `[4.560390] T61: WAIT pid=114 exited=1 code=0 signal=0` | **决定性成功标记：`exited=1` 表示正常退出，`code=0` 为成功码，`signal=0` 未被信号终止。这是动态 toybox 真正完成 `true` 的正常退出 0，不是 T61c 的 SIGABRT** |
| 清理与退出 | `STAGE t61_umount apex ret=0`、`apex_tmpfs ret=0`、`diag_umount` 的 dev/sys/proc 全 `ret=0`，五个规范分区卸载全 0；`HOLD` 后 3.009 s `EXIT` 并按设计预期 panic，无新 Oops/BUG/EXT4 error | 子进程已回收且早于清理结束；父 PID 1 最终受控退出用于留证，是设计行为，不是新故障 |

## T61b → T61c → T61d 的判定对照

| 轮次 | runtime 准备 | exec 是否成功替换 | 子进程最终等待 | 诚实判定 |
|---|---|---|---|---|
| T61b | 只在真实目录发现，预期文件/回退未挂入 runtime | 否，`EXEC ret=-2`（ENOENT） | `code=127 signal=0`，正常退出但为程序未找到的失败码 | 发现/布局实机验证成功；动态执行未成立 |
| T61c | exploded runtime 只读 bind 成功 `source=exploded_bind ro=1` | **是**，到达真实 toybox，无 `EXEC ret` | `exited=0 code=0 signal=6`：SIGABRT 异常终止 | 越过 exec，但**不能写正常退出或动态执行成功**；原因未定位 |
| T61d | 在只读 bind 上增加 kmsg stdout/stderr 捕获与 proc/sysfs/dev 诊断环境 | **是**，真实 linker warning 被捕获，无 `EXEC ret` | **`exited=1 code=0 signal=0`：正常退出，成功码 0** | **最终组合确证真实 Android 13 动态 toybox 正常执行完成；仅一条 linkerconfig 警告** |

**归因纪律：** T61d 比 T61c 同时多出 stderr 捕获与三个诊断伪文件系统等内容，两轮环境并非仅差单一变量；T61c 又没有 stderr，因此不能宣称已单独隔离哪一个修复、不能唯一归因 T61c SIGABRT。证据确定的是：T61c 已越过 exec 但异常终止，T61d 的最终组合在真机由 runtime linker 加载 toybox 并正常退出 0。

## 为什么这是重要的动态用户态里程碑

| 已由真机证实的跨越 | 仍需完成，不得外推 |
|---|---|
| 从 T60 “读到动态 ELF64 依赖”、T61 “规范只读根、chroot 与 exec 尝试 ENOENT”，推进到 T61d 真实 Android linker 被加载并输出诊断，真实动态链接 toybox 解析标准库等依赖、完成 `true`、父进程收到成功码 0。证明自写 rootfs/只读 bind 路线可以让当前实机 Android 13 的动态 ELF 在 ACK 6.12 上真正运行到正常结束，而不仅是文件可读或静态探针退出 | **仍未运行真实 Android `init`、first-stage/第二阶段 init、zygote、servicemanager、SurfaceFlinger、UI 或任何 Android 服务/框架；不是完整 Android 启动，不能称 Android 已启动。** 未加载 SELinux 策略或进入 enforcing；未验证 AVB/dm-verity；未写 `super`/`userdata`/`metadata`/其他真实分区。动态 toybox 只是最小受控程序，不能替代对 init 入口、属性系统、挂载命名空间/策略、服务启动、图形显示与稳定常驻的完整验证 |

## 后续方向与真机状态

| 后续项 | 当前边界 |
|---|---|
| linkerconfig | T61d 唯一捕获的警告是缺少生成 linker configuration（`/linkerconfig/ld.config.txt`）及回退。后续需理解/生成或提供与真实 Android 13 runtime 相符的 linkerconfig，并核对回退下依赖解析是否覆盖更复杂程序；不把仅 toybox true 成功扩展为任意动态程序均已验证 |
| init 与服务/策略 | T61c/d 已证明越过 exec 并能正常退出；下一步仍需真实 Android init 所需 rootfs namespace、属性/linker 环境、服务/SELinux 策略加载与 enforcing 等分阶段验证；T61d 未运行 init/zygote/UI、未加载策略 |
| 显示与托管 | T62 MT6765 显示基础仍仅离线编译/链接，未点亮；仍需选择性集成 DRM 核心、CMDQ 与面板/背光，并待实际硬件验证。[T61b/T62 离线历史报告](33-offline-t61b-and-t62-display-foundation.md)保留离线阶段证据，其 T61b “未上机”状态已被本报告真机结果更新；T62 部分仍有效 |
| 设备与约定 | 设备最终保留 T61d boot（整分区回读 `d99bf25a…eea0`），是用户 2026-12-20 更新“测试完无需恢复 boot、便于连续实验”的持续执行；仍只改 boot、保留私有备份/摘要/回滚路线。本报告未调用 ADB，所有结论取自已完成真机轮次与私有证据的脱敏摘要 |

原始控制台与私有取证不发布；以下仅供摘要核对，不代替现场原始证据。

| 真机轮次 | 私有取证快照大小与 SHA-256 | 活动控制台大小、行数与 SHA-256 |
|---|---|---|
| T61b | `expdb` 20,971,520 B，`df6c03aa38b190d1d643c111fcb9df9be4c479dee43e9907543787fd51f55148` | 43,839 B、556 行，`72cf1377f9d6210b0814f609ff5c083cda18631dc6c0b54b978bc61b876f3edc` |
| T61c | `expdb` 20,971,520 B，`ca57f9092e582532b5fd4dcdc41eeb4165392103ab224693749f244bb03f9583` | 44,931 B、571 行，`bd5bcb9abc5198b0da307b2bab793546458c05a255e9515cfd5c27d507687a83` |
| T61d | `expdb` 20,971,520 B，`48c48d4bbb6bbe2e13aa55429f175a280d598f6328b2b5b781e07700fb10967f` | 45,994 B，`90a6f7bc860d4bfb7303ec250902778b10c33495bad3a18daffcf86165205182` |
