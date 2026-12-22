# Round6 工程报告：原生 panel v5 闭合 F6 锁约定并经独立复核；真机自动恢复兜底仍缺；stock Android composer 自带 fbdev 回退成为下一离线 P0 线索

**记录日期：** 2026-12-23（UTC+8）。**证据性质：** ① 原生 NT36525B panel v5 属作者用户态源码 mock、保存的离线重编译产物及独立只读复核，**未刷任何手机、未运行真机 v5**；② LK recovery 路由属从当前原厂 recovery 的只读采样和离线 ARM32 静态反汇编，**不是 WDT/复位动态试验**；③ Android fb0 路线属本地已解包 A13 镜像的只读逆向，**不是运行时兼容性、实现完成或真机桌面**。**结论：** v5 只改 `nt36525b_enable()` 的锁路径：保留 `ctx->lock` 内 `prepared && powered && outp_on && outn_on` 守卫，不满足即零事件返回 `-EIO`；满足则**先释放 ctx 锁**，调用核心 `backlight_update_status(ctx->backlight)`，由核心持 `bd->update_lock` 调驱动回调，再在回调内取 `ctx->lock` 写硬件，核心返回后 v5 重取 `ctx->lock` 复验四条件。唯一嵌套方向为 `update_lock→ctx->lock`，没有反向 ABBA，也不在驱动内自取核心锁。作者真实源码 harness 得 `RESULT failures=0`、`update_status_entries=76 / unlocked_props_reads=0 / recursive_updates=0`；未改 v4 原件对照得 `failures=9 / unlocked_props_reads=18`；静态 **61 PASS、0失败**，并实际离线重编出 **`Image.gz` 11,585,995 B SHA-256 `11fec9ef1cfd638ed1f7502bcc5a8ae34bf145ac4f77c826165b6fa6ab5d43ca`**。独立复核只读重跑 harness-v5 并确认 **F6 确定闭合、F5/F1–F3/轨道修复未退化、无新确定死锁或软件bug**；末尾“后验解锁返回到核心置 enabled”的几指令 TOCTOU 是真实但受正常 DRM modeset/commit 串行契约约束的固有残留，**不外推为任意恶意并发下形式化无竞争**。因果上这只是离线软件正确性改进：仍无独立已验证自动回 recovery 兜底，真实供电、复位、DCS、D-PHY/PLL、刷新与 DDP 路径未测，**仍不可刷原生 v5，真机 No-Go 不变**。更深的原厂 LK 静态审计证实其确有启动命令比较和 crash/WDT 原因分类，但只证明分类为内存 reason 文本、比较后置内存状态等局部；未闭合最终加载 recovery、命令清除/一次性与实际复位可达链，**仍无证据布防硬件 WDT/BCB 自动回原厂 recovery，不写 WDT/PMIC/misc/para**。Android 图形路线虽仍无 SwiftShader/ANGLE/Mesa/llvmpipe 可用成品，却在实际 A13 vendor 镜像确认 **stock `composer@2.1-service` 自带 HWC 加载失败→legacy `gralloc.default` fb0→`HWC2OnFbAdapter` 回退**，两个配套库确实存在并可导出/反汇编，不是空壳；但它仅是单缓冲呈现桥，不是完整软件合成器或桌面。**最值得下一步先做零硬件 P0：离线核对 gralloc.default 的 open/ioctl/flush/格式与 simplefb 兼容及 hw_get_module variant 选择；之后才考虑 RAM-only/私有 namespace 新身份探针。截至归档仅有 `t153-analysis/hwc-fbdev/evidence` 的只读反汇编原始证据，无 P0 最终报告，不能写成已实现、已验证兼容或真机结果。Android 可操作桌面目标仍未达。**

## English abstract

Round6 advances three separate evidence lines without converting any into a device success. Offline native panel v5 closes the deterministic F6 backlight locking/API issue: after the guarded four-condition precheck under `ctx->lock`, it releases that lock, calls core `backlight_update_status()` which holds `update_lock` while invoking the driver callback, then reacquires `ctx->lock` for a postcheck; no inverse lock order is present. The author's real-source userland harness reports zero failures with 76 core entries and zero unlocked prop reads, versus nine failures and 18 unlocked reads on unchanged v4; 61 saved static checks pass and a rebuilt offline `Image.gz` hashes to `11fec9ef…d43ca`. Independent read-only review reran the v5 harness, confirmed F6 closure and F1–F5 regressions intact, and bounded the remaining final-instruction TOCTOU as inherent under DRM serialization rather than a formal arbitrary-concurrency proof. Hardware remains No-Go: no independent recovery fallback and no actual electrical/PHY/DCS/display validation. A deeper read-only audit of the actual factory LK reduces unknowns: it maps watchdog/crash types to bootreason text and contains recovery/fastboot command comparisons, but command source, clear/one-shot timing and final recovery loading are not closed, and the explicit misc write found is boot-fastboot. No WDT/BCB auto-recovery trial is justified. Finally, static audit of the local Android 13 vendor tree finds no complete software GPU stack, but discovers that the stock composer service itself can fall back to the existing legacy fbdev `gralloc.default` and `HWC2OnFbAdapter` when HWC loading fails. This is a lightweight buffer-forwarding path, not a software rasterizer/desktop; gralloc ioctl/path/format compatibility with simplefb is untested. P0 is an offline compatibility and variant-selection audit before any RAM-only private-namespace probe; only raw read-only disassembly evidence exists, no final P0 report. The device remains at its verified baseline; Android desktop is still not achieved.

## 1. 原生 v5：F6 锁修复的源码、mock 反证、离线产物与独立复核

### 1.1 修复对象与唯一变动

Round5冻结的v4已由独立审查确认闭合F5（早期prepare失败回滚后enable假成功），但发现中低风险 **F6**：v4成功路径在持`ctx->lock`时直接`backlight_get_brightness(ctx->backlight)`并自调`nt36525b_write_brightness()`，绕开了正常经`backlight_update_status()`取得的背光核心`update_lock`，也没有按核心对`props`读取的锁约定保护，属确定的数据竞争/API偏离；预期副作用是sysfs并发亮度时旧值或重复写，不是“首亮必挂”或已证电气损坏。

v5由作者在全新隔离树 `/root/src/ack-6.12-t152-native` 从冻结v4复制，只修改panel驱动`nt36525b_enable()`（`v4-to-v5.diff`共61行，未沿用T151草稿；v5为**585行、16,828 B**），未使用T151草稿、未覆盖v1–v4源码/报告/产物。报告所述执行顺序可由diff直接核对：

1. 取`ctx->lock`，保留v4的四项prepared/powered/outp_on/outn_on守卫。任一项不满足，解锁并`dev_warn`，返回 **`-EIO`**，不调用背光核心、不执行GPIO/DCS/regulator事件。故F5的未准备硬件不会被核心标成enabled。
2. 四项通过后**先解锁ctx**，不在持ctx时调用会再取内层锁的核心入口；只调用 `backlight_update_status(ctx->backlight)`。真实T152核心内联逻辑先取得`bd->update_lock`，若`.update_status`存在则持该锁调用驱动回调。驱动 `nt36525b_bl_update_status()` 此时才读 `backlight_get_brightness()`，再在回调内取`ctx->lock`应用硬件更新并释放；亮度写入及GPIO/DCS规则沿用v3/v4的安全失败语义。v5 enable自身不再直接读props，不自行取核心锁，也不直接调硬件助手。
3. 核心调用返回非负后，v5重新取得`ctx->lock`复验同一四条件；若期间已unprepare/断电/残轨/失配，则返回`-EIO`，核心不得因先前的0 no-op而标enabled。保存成功才返回0，core可按契约置enabled。正亮度DCS失败仍强制背光低、清使能缓存并返回负，保留后续重试；亮度0但已正常上电初始化允许panel enabled/backlight dark。

**锁序结论。** 唯一新增/既有嵌套方向是 `bd->update_lock → nt36525b_bl_update_status → ctx->lock`；核心sysfs亮度路径更外层`ops_lock→update_lock→ctx`由核心负责。v5 enable的pre/post ctx区段都在调用核心前/后已解锁，不持ctx再取update_lock；prepare原本也先释放ctx再调核心；disable/unprepare只取ctx。故静态调用图没有 `ctx→update_lock` 反序边，不引入ABBA，也未发现新的确定死锁/递归更新。以上是核心头文件契约、diff与保存mock输出支持的源码结论；**没有真实内核lockdep/KCSAN或SMP压力运行**。

### 1.2 作者故障注入与 v4 反证：结果能区分什么

- **v5作者harness（真实编译驱动C函数，x86_64用户态mock内核/背光）。** 最终`v5-harness-output.txt`记：`LOCK_EVIDENCE update_status_entries=76 unlocked_props_reads=0 recursive_updates=0 pending_pre_hook=0 pending_post_hook=0`；`RESULT failures=0`。`update_lock`由mock布尔持有状态记账：在核心锁外读props即累计unlocked，正常成功路径须经核心入口一次，重复进入记recursive。除既有串行生命周期、F1–F3/F5、轨道退避、五类早prepare失败→enable拒绝→清障恢复等回归全部通过外，新增两类确定性并发钩子：
  - **交错A（核心取update_lock后、回调前）**：钩子同步执行unprepare，驱动回调见unprepared按契约返回0 no-op；核心调用返回后v5重验见状态丢失，enable返回`-EIO`，核心enabled=false、ctx/轨道/背光/reset全部关，未持锁props读取仍0。F5不再经no-op假成功复活。
  - **交错B（回调完成/释放ctx后、核心调用返回前）**：钩子执行unprepare并下电；即便核心调用返回0，v5后验返回`-EIO`，核心保持disabled、硬件已关。清钩子后同一ctx重新prepare/亮度100 enable成功，trace仍为DCS `51 0048`后GPIO154高。
- **未改v4原件对照。** 同一新harness源直接包含冻结v4导出panel源运行，输出 `RESULT failures=9`、`LOCK_EVIDENCE update_status_entries=56 unlocked_props_reads=18 ...`；因v4不经过核心包装，钩子未插入，出现`unlocked_props_reads=18`及并发下`ret=0 core_en=1 prep=1 bl=1 gpio=1`等失败。对照组说明测试确实能识别v4绕核心锁的F6；不是只放宽v5断言。
- **有限性。** 这些是用户态锁约定/确定性交错模型，不是pthread/SMP压力、内核内存模型工具或面板实测。它足以确认绕锁的确定API问题已从代码路径消除及回归，不足以声称所有真实并发、IRQ或异常调度均被形式化证明。

### 1.3 独立复核：F6闭合，前序修复保持，TOCTOU不夸大

`E:\9a\work\t152-analysis\native-v5-independent-review.md`是独立只读复核：核对WSL实际树内源与导出源同哈希，读取diff、保存harness/对照输出，**只读复跑既有`harness-v5`**，得到 `update_status_entries=76 / unlocked_props_reads=0 / recursive_updates=0 / pending_pre_hook=0 / pending_post_hook=0`、`RESULT failures=0`；v4对照的9失败/18绕锁读仅核对作者保存输出，未另行重跑v4二进制。复核者未重编译、未刷机、未触手机、未改源码/产物，也没有真实内核锁工具结果。其结论分三层：

1. **F6确定闭合。** v5成功路径已回到核心回调契约：所有props读取发生在`backlight_update_status()`持`update_lock`调用驱动回调时，硬件写有`ctx->lock`串行；未发现反序ABBA、递归更新或新确定状态bug。调用核心入口是提供的驱动用法，非绕开`ops_lock`或自造锁。
2. **F5及F1–F3与regulator退避不退化。** pre-guard仍拒绝未完全就绪/失配并零事件`-EIO`；DCS失败仍保持核心disabled并安全灭背光；v3的teardown、轨道残态和退避逻辑保持。A/B两处交错由后验转为负返回，不再把已下电硬件标enabled。
3. **最终TOCTOU残留。** v5后验完成后解锁并返回0，到DRM `drm_panel_enable()`在核心写`enabled=true`之间仍有极短抢占窗口；若另一个真正unprepare在此间运行，驱动已返回无法撤回。这是所有局部驱动后验无法消除的固有边界，正常补丁不改变它。受支持调用中，同一CRTC的DRM KMS modeset/commit atomic路径串行，普通sysfs并发亮度只走核心update_lock→ctx而不调用unprepare，因此审查判定为**可接受、非本次新引入且不阻断状态机冻结的残留**。它既不能被写成“已经证明任意并发完全安全”，也无证据称会阻断正常KMS bring-up或导致永久风险；若未来要主张恶意/无锁直调面板回调安全，须另做核心级锁/KCSAN证明。

### 1.4 真实离线重编译产物与冻结范围

作者报告与实际保存日志记Clang/LLVM离线构建成功（`IMAGE_V5_RC=0`、`DTB_V5_RC=0`）；独立复核沿用作者编译记录/产物，没有自行重编译或重扫vmlinux。本报告独立读取并重算`t152-analysis/native-panel-v5/artifacts-v5`：

| v5归档文件（私有证据，不提交源码正文或二进制） | 大小 | SHA-256 |
|---|---:|---|
| `Image.gz` | 11,585,995 B | `11fec9ef1cfd638ed1f7502bcc5a8ae34bf145ac4f77c826165b6fa6ab5d43ca` |
| `panel-dandelion-nt36525b-xinli.c`（585行） | 16,828 B | `84988096aec465d0d5b41ece7a84e8f846a926beb6cfadbefaee10448e29f0bf` |
| `dandelion.dtb`（DTS未改） | 33,194 B | `90f9e9db6184629e76589d31e2f3fe61d5680465fd1847b9b70d8130bf4e9aea` |
| `kernel.config` | 243,386 B | `b7bd137882ed5b7871aa4958ccdd1d0388c2cb56c30c9990c4982d9dcb8c57f8` |

保存的构建版本记录另记v5 `Image` 32,311,304 B SHA-256 `65b6f47002ee5a5c13b43751f4b60adb5c770d16485275557ecdc7cc907fd70a`，`vmlinux` SHA-256 `43633da67719fd46ea6667c36936a0b5f8be6fcfce55e6ddf75d8247f07ecf4f`。本报告从保存的UTF-16文本读到**61行PASS、0 FAIL、`STATIC_RESULT failures=0`**，包含真实vmlinux符号、DTB/配置和v1–v4不可变核对。独立重算冻结v4仍为panel源`05b17807…041cb`、`Image.gz` 11,586,303 B `4006cd90…b781`、v4报告SHA-256 `e282561a79087155ccfc7e391a56f64e8daccb2fe5701df82705a99c2f9677e5`，未被v5覆盖。

**v5仍只是离线软件/锁约定改进。** 最终native config仍启用`DRM_FBDEV_EMULATION=y`/`FRAMEBUFFER_CONSOLE=y`、未设`FB_SIMPLE`，已编掉已验证guarded-LKFB回退，静态检查也确认旧guard不在vmlinux；用户态mock里的恢复对象不是可启动救援路径。实际I2C6 ACK、TPS65132两轨约5.9 V与GPIO178、GPIO45/154/168/173极性和上下电波形、DCS读回、D-PHY/PLL/4lane/SSC/约554 Mbit/s lane及63.75 Hz与vendor口径矛盾、真实DRM bind/DDP/RDMA/CMDQ/IRQ/vblank/关屏恢复均无验证。**v5不可刷，原生真机仍No-Go；本轮没有将它写到手机。**

## 2. LK恢复路由只读审计：证实存在原因分类与命令比较，仍无证据支持 WDT/BCB 自动兜底

`E:\9a\work\t152-analysis\lk-recovery-routing\report.md`是对原厂recovery当前状态的一次深层只读审计。取证只经ADB `exec-out`读取与本地原厂包对照，未重启、未写寄存器/分区/配置，未运行调试串口或合成引导。原始副本留在私有`evidence/`；本报告只引用脱敏技术结论，**不公开设备标识、fingerprint/序列、分区原始字节或dump**。

- **分析对象确实是本机原厂LK。** 审阅的ARM32/Thumb-2 MTK原厂LK与实机两个LK槽的实质性映像匹配（前984,576 B按512 B块一致，槽尾为零填充）；因此不是拿通用U-Boot/AOSP文档类比。源码/反汇编为人工导向静态分析，未做全固件符号执行；preloader只做识别/签名与搜索，未反编译完整控制流。
- **看门狗/ crash原因处理器仅形成reason文本。** 所审复位原因函数把`wdt`、`wdt_sw`、`wdt_hw`、`Watchdog`、`lk_crash`等不同输入映射成`androidboot.bootreason=...`等运行时内存字符串，函数内没有写`boot-recovery`或选择待加载镜像的分支。当前实机快照同时是原厂recovery且报告 `ro.boot.mode=recovery / ro.boot.bootreason=lk_crash`；这是**单个状态快照**，不能区分由本轮人工/此前启动路径、BCB残留还是LK crash策略造成，更不是“硬件看门狗会进recovery”的实验证据。没有观察到真实WDT复位后再取原态的动态序列。
- **存在真实恢复/快速启动命令比较，但端到端未闭合。** LK另有函数读取/复制缓冲区并`strcmp` `boot-recovery`、`boot-fastboot`，命中后向运行时全局写状态码。仍未证明：底层读的是`misc`、`para`、RAM还是环境后端；是否清除命令、何时清、是否一次性；命中后的哪些最终分支真正加载recovery.img；cold reset后该路径是否必定可达。因此只能定“有消费启动命令的代码迹象”，不能当已证自动回程。
- **找到的显式misc写入是`boot-fastboot`。** 一个初始化`boot-fastboot`缓冲后以名称`misc`调用写入例程的路径有明确的RECOVERY标签日志形态，唯一直接调用点位于带前置命令分支的处理函数中；它不是`boot-recovery`或独立失败计数/兜底。未发现ASCII `bootonce`/`boot-once`/`boot_once`/`bootonce-bootloader`等标记（不排除运行时拼接，不能绝对说全固件不存在）；未对所有分支做符号执行，也不把“没有别的写”写成数学不存在。
- **不能套标准AOSP BCB偏移。** 当前Linux recovery的by-name视图没有`misc`节点，只见`para`/`boot_para`等；其采样不像已知Android BCB命令头，不能假定全零`misc.img`布局或AOSP `command[32]`偏移直接适用。LK有自己的GPT/分区名解析并不矛盾，但产品定制、遗留路径或真实清除行为未明。
- **安全判定不变。** 目前无证据支持“布防硬件WDT/BCB→自动回到原厂recovery”，不得做真机看门狗/PMIC/misc/para写入或借当前`lk_crash`现象启动高风险原生候选。即使命令路径真有效，预写`boot-recovery`只可能让下一次先启动recovery，不可能同时先运行实验内核又仅在它挂死时自动改选，且命令被消费后无法保护再下一次坏启动。下一步仅可离线继续状态机/加载调用点，需另行明确授权且最好同型原厂调试串口/恰当仿真器在纯合成盘观察；通用QEMU/U-Boot或USB重枚举不证明MTK preloader/TOPRGU/电源时序。没有新的硬件实证替代此前缺口。

## 3. Android fb0 路线新线索：stock vendor composer 自带 fbdev 回退，但只是未验证的单缓冲桥

### 3.1 软件 GPU 成品仍缺，漏掉的是既有 vendor 回退链

`t152-analysis/android-fb0-desktop-audit/report.md`只读审本地实际解包A13运行镜像树：6,388普通文件、约2.36 GB，未连接设备、未运行目标ELF、未改系统。全树文件名/ELF依赖/字符串/符号与焦点反汇编均未发现可用的SwiftShader、ANGLE、Mesa/llvmpipe/lavapipe/softpipe/swrast成品库或独立CPU Vulkan ICD。`libvulkan.so`是系统loader，`vulkan.mt6765.so`/`libEGL_mtk`/`libGLESv2_mtk`接PowerVR/MTK硬件；`libGLES_meow.so`依赖MTK运行环境，不能因名字或未直接列某库就认作纯CPU后端；`libhwui`/`surfaceflinger`里的SwiftShader/Mesa/llvmpipe字样是驱动标识/格式化字符串，不是随附实现。没有在镜像找到不等同证明所有外部世界不存在，因此若只找软件GPU会继续陷入缺件；新线索是**无需先重写完整HWC，stock composer二进制自身有legacy fbdev回退路径**。

### 3.2 已由实际反汇编确认的回退控制流与现成库

- **stock服务。** `vendor/bin/hw/android.hardware.graphics.composer@2.1-service` 为AArch64 PIE 89,904 B，SHA-256 **`0333df9641282ebcaad251462e07543095f361bc50c3b29b6f834da2545c0493`**；动态依赖真实包含`libhwc2onfbadapter.so`、`libhardware.so`等，导入`hw_get_module`、`HWC2OnFbAdapter(framebuffer_device_t*)`、`HWC2On1Adapter`。入口附近反汇编显示：先`hw_get_module("hwcomposer")`；失败后走日志`falling back to gralloc module`，再`hw_get_module("gralloc")`；若取到模块且其id为`gralloc`，调用该模块`methods->open(module,"fb0",&dev)`，返回0成功才构造`HWC2OnFbAdapter`并继续以其HIDL入口注册`android.hardware.graphics.composer@2.1::IComposer`。这是实际stock代码内建分支，非报告设想的全新代理服务。
- **legacy gralloc。** `vendor/lib64/hw/gralloc.default.so`（以及32位对应文件）为AArch64 ET_DYN **20,072 B**，SHA-256 **`b1f78d44b8ab30fe1613376c91887d096ae4c205a90728d9bb59208288b65e23`**；只依赖基础库，动态导出`HMI`、`fb_device_open`、`mapFrameBufferLocked`及传统gralloc注册/映射接口。实际字符串含`gralloc`、`/dev/graphics/fb%u`、`/dev/fb%u`、`FBIOPUT_VSCREENINFO...page flipping`、mmap/错误分支及ashmem等，确为旧式fbdev/ashmem gralloc实现。它*有可能*是stock fallback要求的模块，但当前`ro.hardware`等属性下`hw_get_module("gralloc")`究竟选`gralloc.default.so`还是硬件耦合的`gralloc.rogue.so`、是否必须先做隔离variant安排，尚未动态证实；`gralloc.rogue`依赖PVR/ION/GED，不能换名当CPU allocator。
- **呈现桥。** `vendor/lib64/libhwc2onfbadapter.so`为AArch64 ET_DYN **32,744 B**，SHA-256 **`be7d0bfe57eeee7e34b893af4d33a9a59bece725c52ac70e04757ec1d0f66c36`**；NEEDED仅日志、sync、C++/C运行库等。导出`HWC2OnFbAdapter`构造及HWC2接口，实际`setBuffer`保存传入buffer handle，`postBuffer`把handle经底层`framebuffer_device_t`的post回调提交并返回结果。反汇编没有自主软件光栅、混合循环或调用GPU gralloc的证据；它是把调用方准备好的单/有限buffer交给legacy framebuffer HAL的轻量呈现适配器，不是通用GPU或CPU合成器。HWC2On1适配器则是另一条HWC1路径，不等于该fbdev桥已可承担全部Android合成。

### 3.3 为什么不能称为完整软件合成/桌面

即使stock composer进程不再在vendor HWC的静态构造处abort，也仅越过HAL服务初始化这一关。Android SurfaceFlinger/RenderEngine通常仍需EGL/GLES、格式/栅格化/同步；该bridge报告自身能力可能只允许有限客户端合成，底层gralloc的ashmem/PVR私有handle约定也不保证适合每个客户端buffer。`gralloc.default`的open接受的是`"fb0"`还是按名字拼path、它先找`/dev/graphics/fb0`还是`/dev/fb0`、simplefb只暴露后者时是否需要私有dev树等价节点、`FBIOPUT_VSCREENINFO`/mmap/page-flip/flush/格式/stride/缓存语义哪些返回成功，全部**未实测**。当前T150已证的是纯CPU fbui写simplefb并报告105帧，不等于stock gralloc.default或HWC2OnFbAdapter实际运行；vendor `gralloc.rogue`/MTK GPU也未证明可供该fallback用。故本线索是**先于重写HWC的可证伪切入点**，不是现有桌面实现，也不是物理scanout或Android可操作性的新证据。

### 3.4 下一步 P0：先零硬件离线兼容核对，再谈 RAM-only 私有 namespace 探针

1. **P0离线预检（最值得先做，不碰手机）。** 继续反汇编/源码级核对`gralloc.default`的`HMI`初始化、`fb_device_open`/`gralloc_device_open`、实际打开路径/名称及FBIO*/mmap/page-flip/flush/format行为，与已验证guarded-LKFB simplefb/内核驱动对照；核对`libhardware.so`在当前属性下如何选gralloc variant并读取相关配置。用宿主/QEMU单测把可接受`"fb0"`、路径选择、ioctl期望、失败返回做成断言，但不把宿主单测当设备兼容结果。若需自定义HAL适配，只能另立明确范围，不以空壳stub冒充。
2. **之后才可能做的小步真机探针。** 在另行明确授权、全新隔离身份/marker和已验证的guarded-LKFB安全框架下，只在RAM/私有mount namespace使stock mt6765 composer加载失败而保留其stock通用服务，让其进入自带fallback；若预检发现simplefb只供`/dev/fb0`而gralloc找`/dev/graphics/fb0`，可考虑RAM私有dev树等价节点/variant安排。不写vendor/物理分区、不绕enforcing/签名/校验，保留独立timer与精确回滚；不得调用/激活未验证硬件DSI原生候选。失败仅说明旧fb HAL/适配器与该环境不兼容，先记录精确errno/ioctl，而非直接扩成自写整个HWC。
3. **逐级可证伪判据。** **P1服务层：** stock composer不再以原vendor HWC静态构造abort，日志显示HWC加载失败后进入gralloc回退，gralloc默认库打开fb0成功并注册IComposer；否则记录open/ioctl失败源。**P2呈现层：** 最小HWC客户端/受控buffer经`gralloc.default`分配/映射、`HWC2OnFbAdapter`提交后，从fb0主机或内核侧回读看到预期像素变化；仅服务存活而无帧变化仍P2 fail。**P3框架层：** 原SurfaceFlinger跨过HWC到RenderEngine/EGL等后续初始化；即便P1/P2通过，EGL/软件合成或格式仍可能卡住，那只是独立下一门槛，不能称桌面。只有真实Android窗口持续可合成、有输入且稳定才谈可操作桌面。
4. **当前状态与证据等级。** 截至本报告归档，T152审计只交付了静态结论/派生反汇编；P0实现代理尚无最终报告。`E:\9a\work\t153-analysis\hwc-fbdev\evidence`目前只读清点到反汇编/脚本类原始证据（包括gralloc、service、adapter、libhardware及simplefb相关摘录），**没有最终报告、构建成功、兼容测试通过、guest集成、探针运行或真机P1/P2/P3结果**。这些原始文件只是待分析材料，不能写成已实现P0、已证明compat或已执行探针。

## 4. Round6 证据矩阵与最终边界

| 路线/命题 | 本轮证据 | 可下结论 |
|---|---|---|
| 原生v5 F6是否修复 | diff、作者真实源mock（v5 fail0/76 entries/0绕锁读；v4 fail9/18绕锁读）、独立只读复跑与静态61 PASS、离线产物重算 | **F6确定闭合，F5/F1–F3/轨道未退化；**限于源码/锁约定/mock，非任意并发形式证明。 |
| v5能否真机刷写/点亮 | 新隔离离线Image.gz，无硬件试验；TOCTOU受契约残留；无独立恢复fallback；电气/DSI/刷新全未测 | **不可刷，真机No-Go。**本轮没有将它上机，更非Android桌面。 |
| LK能否兜底自动recovery | 真正原厂LK静态分类/命令比较局部；最终加载、清除、可达、动态复位均未闭合；不写WDT/BCB | **仍无已证独立恢复兜底，禁止布防试验。** |
| 本地有无现成CPU GPU栈 | 全树静态扫描无SwiftShader/ANGLE/Mesa成品；硬件vendor链不能当CPU | **没有找到；**不等于证明外部不存在。 |
| fbdev回退新线索 | stock composer实际反汇编分支，gralloc.default/adapter真实库及导出/内容 | **静态可达性成立，是新P0候选；**未运行、兼容未知、不是完整合成器/桌面。 |
| P0探针进展 | 只有`t153-analysis/hwc-fbdev/evidence`原始只读资料，无最终报告 | **尚未验证；**不能把计划/反汇编写成实现或真机结果。 |

**下一步排序：** ① Android线先做纯离线P0的gralloc.default/simplefb协议与variant选择，把兼容性/路径/ioctl断言摆清；仅在明确授权、新隔离身份、RAM-only私有namespace且可精确回滚下，才考虑stock composer fallback最小探针，以P1/P2/P3分层判失败点；不重入高风险原生DSI盲刷。② 原生v5维持离线候选快照，不再因同一层软件审查把其上机；仍需独立外部恢复路径、真实供电/时序/PHY/DCS与DRM输出实证及新授权。③ LK只可继续离线状态机/加载调用点研究，任何真实复位/合成盘之外的动态试验须另立授权且有可恢复范围。手机/Android桌面目标本轮仍未达；Git仅发布本脱敏报告，不提交任何raw分区、设备标识、源码正文、镜像、ELF或marker内容。
