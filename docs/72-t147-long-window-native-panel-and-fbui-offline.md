# Round3 工程报告：T147 长窗安全回程但早期日志丢失；scanout 仍仅 CPU 证据；纯 CPU UI 与原生点屏候选均离线

**记录日期：** 2026-12-23（UTC+8）。**性质：** ① T147 真机长窗试验及只读离线复算；② scanout 证据审计；③ T147-FBUI 纯 CPU 原型的离线编译/主机自测；④ NT36525B Xinli 原生 DRM/DSI 候选的离线编译/DTB 验证。四类证据等级严格分开。**结论：** T147 使用新 `DAND147SIGKEY`/新 guest、复用同一受保护 `#145` 内核，单次上机并在 `54.239025 s` 由独立 timer 按47,000 ms预算自动返回；主机、ADB与逐字节回滚均证实安全归位，但长窗 Android 日志淹没有界 printk 环，捕获声明196,520 B却只得到196,009 B、少511 B、CRC不通过，**本轮未保留 LKFB validated、simplefb registered、T147FB 或 PAINT_OK 行，不能把 T147 当新增 fb0 注册/绘制/驻留或 scanout 证据**。物理可见性仍为 **UNCONFIRMED**：没有目视或外部摄像记录。T146完整可验日志的 PAINT_OK到AUTO RETURN实际只有 **4.282017 s**，直接证明的是 CPU 向fb RAM写入并回读1152000像素零差异，不是面板仍扫描或肉眼可见；scanout审计明确不建议为可见性试验先做自制裸MMIO探针，因为时钟、复位、电源与寄存器语义不足以安全、独立定性。另交付的静态 **t147-fbui** 是30,224 B、纯CPU、四页、可复用接口的离线原型，9组主机合成测试通过；目标原始syscall/ioctl/逐行pwrite路径未在真机执行，既不是Android GUI，也不能称已运行硬件。最后，T146硬件ATAG guard唯一蕴含 bootloader提供的是 **NT36525B Xinli**而非HX83102D；新编译的native panel候选有离线 `Image.gz`/DTB及链接符号，但仅离线验证成功，PLL/刷新率矛盾、TPS/GPIO/电源时序、MTK DSI均未实测，默认背光0，**绝不可直接刷写、不可称已点亮**。手机已恢复原基线，T145/T146/T147新marker均已耗，目标仍未完成。

## English abstract

Round3 reports three separate evidence tiers. First, T147 is a fresh-identity, fresh-guest, long-window hardware trial on the same guarded-LKFB `#145` kernel. Its independent timer returned at 54.239025 s under a 47,000 ms budget; ADB observed automatic recovery, battery 93, and rollback matched the original boot byte-for-byte (`a5b482…07cc2`). However, the host capture declared 196,520 raw bytes but yielded only 196,009 bytes from valid even-length hex lines, a 511-byte deficit; CRC recomputation cannot match the declared beacon `98be2fbf`. The partial begins at 13.037961 s; Android logging flooded the bounded printk ring and early guarded-fb registration/paint rows did not survive. Thus T147 adds safe long-window execution and later Android failure observations, not paint residency or physical scanout. Second, an evidence audit of T146 confirms the CPU-only nature of the successful mmap/paint: PAINT_OK at 41.513355 s to kernel return at 45.795372 s is only 4.282017 s, with no visual witness; bare display MMIO reads are not recommended because clock/reset/power ownership and register semantics are unverified. Third, the T147-FBUI static AArch64 ELF (30,224 B, SHA-256 `353f1652…d09f3c`) implements four pure-CPU pages and bounded row-wise pwrite presentation; all nine host synthetic test groups pass (1,180,063 checks, or 1,180,085 with dumps), but its target syscall path has never run on hardware/QEMU and it is not Android GUI or a scanout confirmation. Fourth, the bootloader ATAG identity is narrowed by the T146 hardware guard to NT36525B Xinli; a newly compiled 487-line v6.12 panel driver, kernel gzip and DTB are verified only for build/link/DTB structure. Their clock/refresh mismatch and physical power/reset/PHY/panel-ID/backlight timing remain untested; default backlight is zero and the candidate is not flash-ready.

## 1. T147 长窗真机：安全回程成功，但捕获不是新的 paint/scanout 证据

### 1.1 身份、产物与证据质量

- T147由已验证T145 guest派生独立新身份 **DAND147SIGKEY / T147**、新gadget路径与新的一次性主机marker；不是重放T146。离线产物独立只读重算：新监督器 `t147-device/t147hw-init` **90,072 B**，SHA-256 `11adf1fe06b5b83eba7ec666721a6d2e3df259e0c1931f22274a0a8995bc0ae8`；新ramdisk **36,731 B**，SHA-256 `9d32e6dac4c239c284aaf14b97320f408191970d3ebaea8bdab1d3dc20668f31`；新boot候选 `out/t147-lkfb/t147-lkfb-boot.img` **11,732,992 B**，SHA-256 `6d7039136fc066e5a403ef9416ec43f42747bc7e0d803a53cf2cfdd3e2d95a46`。其内核**仍是T145的a048e602…b3cb943/#145**，不是原生DRM候选；本轮新增的是新身份、新guest标识及约47秒的预算，不是新的显示驱动成果。
- 真实写后回读、预测与设备报告均 **`07fdb31e4f64744a485f84d5a0be70c12f529be0d761ab56c1807c1ab0bb7dea`**；实际 `post-write-t147-readback.img` 前11,732,992 B哈希等于新T147候选，尾55,375,872 B与写前备份逐字节相同。备份为 **`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`**。
- **上行完整性失败。** `capture-integrity.json`、`flash-record.json` 与原始私有ASCII独立复算相符：捕获392,844 B、SHA-256 `a98ae846e8daa45cf14ee99798271145764bb3cccc34152690a825f292597e84`，两个合法帧界 `T134 LOG_BEGIN/END 196520 98be2fbf`；实得766条数据行中764条×512 hex、一条×514、一条×336，共392,018个合法偶长hex字符。解码仅 **196,009 B**，比声明少 **511 B**；对实得字节算原始CRC寄存器 `0x6c4af2cd`（标准zlib最终值`0x93b50d32`），不等于声明 `0x98be2fbf`。这是实得payload不完整导致不能验证原帧，不是证明设备算错原CRC。离线保存 `decoded-t147-partial.bin` 与实得payload逐字节相同，SHA-256 `a1a997236628fa1ff513e7775c7f79bce747032f3a00b1dd0c94cd489e324dcc`。
- **丢失的是关键时间层。** 该partial共1,593条解码行，实际从 `[13.037961]` 的早段nvdata挂载成功延续到 `[54.239025]` timer。取证摘要的`first_salvaged_line≈14.224567 T141L`是最早关键探针摘录，不是partial文件首行。全量检查partial中 `T147FB`、`PAINT_OK`、`LKFB: validated`、`simplefb registered` 均为0条。长窗期间内核有界printk环被大量Android logd/探针日志覆盖；这些早期行确未保留在本轮捕获内，**不能推断它们未执行，也不能据T146成功替代成T147成功**。T147的PAINT_OK时刻、实际驻留秒数未有本轮实证。

### 1.2 单次真机、47000 ms timer、自动回recovery与精确回滚

| 本地2026-12-23时间（UTC+8，来自主机UTC跟踪） | 事件 | 记录 |
|---|---|---|
| 02:00:39.383 | `session_start` | 等待新DAND147实例，COM25 |
| 02:00:41.058 | 单次reboot触发 | 新T147候选，单次运行；不重放旧marker |
| 02:00:54.104–.144 | 解析USB、打开COM25、有效READY | `identity_rechecked`@.215；一次身份校验 |
| 02:00:54.250 / .257 | `marker_committed`；`go_sent_once` | 新DAND147独占持久化后唯一GO；文件中标量1 B、仅看元数据/不回显内容 |
| 02:00:54.281 | `accept_valid` | stdout `T147: accepted; consumed.`；一次匹配接受 |
| 02:01:41.908–.910 | `uplink_capture bytes=392844 complete=True elapsed_ms=47615`；`uplink_end_seen=True` | 旧host完成标志仅说明看到LOG_END，**不认证CRC** |

- **内核独立timer正常。** 解码末行 `<0>[   54.239025] T133: KERNEL_RETURN timeout_ms=47000`，与记录 `budget_ms=47000`、主机耗时47,615 ms一致。这里的54.24 s是boot起算含启动/原Android活动，不是色条可见54秒；没有T147 PAINT时间，不能计算本轮驻留。长窗给Android更多时间运行，也消耗了环日志容量。
- **手机实际恢复。** `timer.adb_reached_recovery_automatically=true`，`rollback-record.json`记自动回recovery、电量93。主代理随后另行恢复并回读；本报告独立读私有回滚镜像：整67,108,864 B与写前备份完全一致、SHA-256 `a5b482…07cc2`；`recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606`保护未变、暂存移清、新T147 marker已耗保留。**不是用户态崩溃正常重启，不是长窗成功后仍运行在Android；也不是内核自动恢复boot，恢复为另步证据。** T147的自动回程安全机制再次成立，但不能抵消取证与目视缺口。

### 1.3 长窗幸存的原Android活动：已知vendor故障仍在

partial中解码出的脱敏原生记录（不列hex）表明，启用guarded LKFB的同一环境并未变成Android图形桌面：

- 早段vold/Keystore仍见已知`generateKey ... -67`（如14.224688 s）等早段日志；随后框架服务启动。T141L id190（继承探针标签，tgid303/tid303、exe=hwc）在 **21.512752 s** hex解码出原始libc通知 `Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 118 (android.hardwar), pid 118 (android.hardwar).`；id189（tgid406/tid406、exe=omx）在 **22.134648 s** 解码出tid218/pid218同类通知。它们均是同轮原Android进程在长窗中的故障通知，不是Android桌面成功。
- 随后的init收割：`vendor.media.omx (pid 218) received signal 6` @22.746153 s；`vendor.hwcomposer-2-1 (pid 118) received signal 6` @23.754063 s；`vold (pid 37) received signal 6` @23.977757 s；`reboot_on_failure` shutdown @23.982519 s，`Got shutdown_command 'reboot,vold-failed'` @23.989950 s；24.251952 s还见`vtservice_hidl (pid124) received signal 6`。这再次印证T144定位的vendor HWC等原路线故障未被simplefb/LKFB修复；具体栈仍以T144独立取证的报告为准，不能用本轮普通日志替代。之后用户态关机，最终独立timer在54.239025 s返回，说明本次仍受控；设备未证明Android启动完成或用户可操作。
- **物理可见性结论：UNCONFIRMED。** 目标是把绘制后的静态色条窗口延长供现场目视/外置摄像；实际未收到任何用户目视或摄像记录。更长timer只完成安全实验，不把无视觉证据变成阳性，也不能以缺早期日志反证实际从未显示。按审计矩阵：如整个窗口旧画面/黑屏/未见色条，应停止此路线而非盲刷；如看到另述。目前不能报告“屏幕已亮／肉眼已见八色条”。

## 2. scanout证据审计：CPU回读只到RAM；不建议裸MMIO

- **直接真机观察的时间。** 已发布且CRC完整验证的T146记录：[T145–T146报告](71-t145-t146-hardware-guarded-lkfb-fb0-paint.md)中 `PAINT_OK` 在 **41.513355 s**，独立timer `KERNEL_RETURN timeout_ms=5000` 在 **45.795372 s**，差 **4.282017 s**。这只说明CPU通过真实fb0映射写完色条并读到相同内容，随后窗口受控结束；无人在此窗口目击。T147尝试加长，但早段未保留且仍无目击，故不能更新为更长可见驻留。
- **simplefb的职责。** 源码补丁只向平台注册保留RAM资源与fb0，CPU侧mmap访问RAM；它不编程DISP/RDMA/DSI扫描控制器。因此“CPU读到自己的色条”和“显示控制器按正确时序读取同一RAM并驱动面板发光”是两个独立命题；前者不自动推出后者。
- **DRM实际运行到什么程度。** 审计读取T146完整日志，约0.424654–0.433454 s COLOR/CCORR/AAL/GAMMA组件被枚举且空bind回调返回，但随后 `Not creating crtc 0 because component 36 is disabled or missing`、`Need at least one OVL device`、`adev bind failed: -19`，没有成功CRTC/modeset/帧提交的实证。不能把早期bind成功说成全显示栈已运行；也不能因候选disabled就套到真机，实际T146日志为准。该日志还带 `clk_ignore_unused pd_ignore_unused regulator_ignore_unused` 且T55 scpsys日志记dpy/disp上电，所以也不能假定Linux启动必然把显示电关掉；电域开不代表RDMA/DSI/MIPI_TX每个时钟、复位、PHY都已就绪。
- **寄存器目录不是安全探针。** 离线审计列出MT6765显示块：MMSYS `0x14000000`、OVL0 `0x1400b000`、OVL0_2L `0x1400c000`、RDMA0 `0x1400d000`、DSI0 `0x14014000`、MIPI_TX `0x11c80000`等，以及候选OVL_EN/RUN、RDMA地址/尺寸/计数、DSI mode、MMSYS路由位。它们只属离线候选表，未真机采样。原因：①配置/使能位断电停钟后可能保留旧值，读到“合理值”不能证仍在扫描；②锁存中断与计数器语义未清，计数变化至多说明某层搬运，不能证MIPI锁相/发光；③vendor MT6765与mainline DSI/PHY位域存在已记录冲突，不能照搬upstream定义；④若相应块时钟、复位或安全域未保活，对未就绪MMIO执行load也可能总线挂死、oops、返回假值，进而阻断init或独立timer回程。**“只读”并不等于此环境下低风险。**
- **现有软件旁证有限。** 没有已探明可用的成功DRM debugfs；通用clk/regulator摘要即便存在也仅辅助说明供电/时钟策略，不证像素，不能为得到它们而盲扫regmap/`/dev/mem`。结论：**不建议为这项可见性实验先做裸MMIO探针**。若另立研究，应取得合法owner的被动只读快照，先证明对应块可安全访问，并有停止扫描负对照/活跃正对照；它不替代更直接的目视验收。T147已说明长窗本身不解决无人目击与日志预算问题。

## 3. T147-FBUI：纯CPU静态AArch64原型，仅离线编译与主机合成测试

- **产物核验。** `E:\9a\work\t147-fbui\out\t147-fbui` 为 **30,224 B**，SHA-256 `353f165212f07a963455e8e84f300fbae4428d74fbc224d21461b28151d09f3c`。本报告独立读取ELF头/程序头/字串：魔数ELF、64位小端、`EXEC`、AArch64；4个程序头无`PT_INTERP`、无`PT_DYNAMIC`，含`GNU_STACK`；查见检查提示串 `not-a-scanout-verification`及UI字串。README记录使用NDK r29 Clang/LLD21、`-Wall -Wextra -Werror -Wl,--fatal-warnings`构建，静态无libc且BSS含4,608,000 B帧暂存区。它是独立离线原型，**未集成guest/内核、未运行于T145/T146/T147实机、未在QEMU或任何`/dev/fb0`执行**；图片预览只是主机合成渲染PNG，不是屏幕照片或scanout证据。
- **四页UI与输出设计。** 页面①STATUS：KERNEL6.12/FB0 ALIVE/FRAME反弹色块等状态；②COLOR BARS：七色彩条、移动探针与checker；③MOTION GRID：滚动棋盘、RGB靶；④HEARTBEAT：脉动柱。64个16×32位图字形、卡通整数帧状态机，无GPU/第三方运行时；默认约180帧、15fps、12,000ms、每页45帧，无输入自动轮播正常退出；可选只读evdev按EV_KEY切页，缺输入只降级轮播。这里“FB0 ALIVE”等只是待渲染文字/离线原型，不表示真机fb0/scanout已确认。
- **主机验证的确切覆盖。** README实际记录9组全部PASS：无dump **1,180,063** 次检查，带dump **1,180,085**（多22次输出检查）。覆盖几何白名单、XRGB字节序/padding毒化不越写、字体、四页动画、180帧自动播放、deadline/帧数上限、可选输入、错误传播、短写立即停止等。例如PASS计数/相邻帧像素变化证明主机渲染像素在变而非静态内存图。**ASan/UBSan未完成**（WSL缺Clang sanitizer运行库），不能写已sanitizer通过。所有测试在x86_64主机合成缓冲/模拟时钟/模拟sink上，未执行`target.c`原始svc入口。
- **目标路径与硬件边界。** 目标接口只接受精确720×1600、stride2944、32bpp XRGB位域/offset0、smem≥4,710,400的profile；用GET ioctl后以 `pwrite64` 逐行提交每帧1600次、每次2880 B、偏移`y*2944`，排除每行64 B padding；短写/错误即停、有界默认预算及硬上限，无重试/补写/无限等待。它**不采用已硬件验证的mmap路径**；真机仅证明过mmap写入可见区，simplefb/fbdev是否接受这些偏移的`pwrite64`未验证，不能当已通过设备ABI。即便将来目标返回成功，也只证明该环境接受open/ioctl/pwrite，不证明无撕裂、vblank同步、双缓冲或原子显示。它是轻量CPU framebuffer UI/诊断支线，**不是Android GUI/SurfaceFlinger/HWC替代，不修T144根因，不确认scanout**。复用前应另设计受控guest集成、人工审入口栈/系统调用和失败回退，由新授权硬件验证；本报告不下发任何刷机或执行授权。

## 4. NT36525B原生DRM/DSI候选：硬件ATAG收紧身份，离线能编译，但绝不可直接刷

### 4.1 从硬件guard到真实面板线索

- T146真机CRC完整验证日志中的 `LKFB: validated one-frame device supplied` 不是任意simplefb回报。T145 guard要求incoming `/chosen`的`atag,videolfb`总长52 B、名称域30个可见字符的 **`nt36525b_vdo_hdp_boe_xinli_drv`加显式/隐式双NUL**、base `0x7ec50000`、size `0xfb0000`、enabled1、FPS6070或6089全部精确匹配，才创建平台帧设备。因此硬件bootloader实际提供的是 **NT36525B Xinli ATAG，不是HX83102D Xinli**。这确认bootloader所报面板身份及保留RAM事实，不等于Linux原生DSI能亮，也不是像素输出的独立证明；控制器最终身份仍可日后用只读ID佐证，不能把ATAG自报写成已达桌面。
- 旧树 `/root/src/dandelion-4.19`缺少该NT Xinli驱动，不能拿名称相似的HX或NT其他变体初始化表硬套。离线报告定位到 `/root/src/dandelion-4.19-purity/drivers/misc/mediatek/lcm/nt36525b_vdo_hdp_boe_xinli/nt36525b_vdo_hdp_boe_xinli.c` 为603行、14,963 B，SHA-256 `9cb47b63896834097b073b8fa6ef6bfb960583abd52ffece0eaf351bb6ec4bab`；另有同族blossom副本。该v3 fork同时列多候选LCM，**不能仅凭文件存在证其就是该机出厂commit**；须以真机ATAG/后续可读控制器身份减小不确定性，不混用HX表。

### 4.2 离线产物与已验证范围

| 候选产物（私有归档，不提交二进制/源码正文） | 大小 | 独立重算 SHA-256 |
|---|---:|---|
| `artifacts/Image.gz`，banner `#147`原生候选 | 11,585,854 B | `9f7af980b70fc65626f73cab477e27fcdf2d39386609113a14f66938c82e5008` |
| `artifacts/dandelion.dtb` | 33,194 B | `90f9e9db6184629e76589d31e2f3fe61d5680465fd1847b9b70d8130bf4e9aea` |
| `artifacts/panel-dandelion-nt36525b-xinli.c` | 13,392 B / **487行** | `da0e3aa5c274c7bfe91cf17b161932ed451a8166ffc21f465d6b0ed119c37564` |
| `artifacts/kernel.config` | 243,386 B | `b7bd137882ed5b7871aa4958ccdd1d0388c2cb56c30c9990c4982d9dcb8c57f8` |

- 该候选在隔离树离线`make ... Image.gz`与DTB目标均返回0。报告记录最终vmlinux实际含 `nt36525b_*` probe/prepare/enable/disable/unprepare/power_on/power_off/checks等符号及`nt36525b_dsi_driver`、mode/init表，不是未链接`.o`；反编译DTB确认supply/endpoint phandles、I2C6/DSI节点和GPIO数值可解析。实际config独立检查 `CONFIG_DRM_MEDIATEK=y`、`CONFIG_DRM_MIPI_DSI=y`、`CONFIG_DRM_FBDEV_EMULATION=y`，明确`# CONFIG_FB_SIMPLE is not set`；vmlinux旧`dandelion_lkfb_init`与guard字符串计数0，与切换原生fbdev、关闭旧guard回退相符。这仅说明源码可编译、符号链接、DTB结构/引用通过；**没有证明任何硬件寄存器/probe或屏幕成功**。
- **改动边界。** 新增487行板级panel驱动只处理drm_panel/mipi_dsi_driver绑定，修改panel Kconfig/Makefile、dandelion DTS及config；报告明确未改`mtk_dsi.c`/`mtk_crtc.c`等vendor定制主线路径、TPS主线或安全策略，未关enforcing/校验/签名。候选关闭了T145已验证guard回退且不能再回退到simplefb路线；这是纯离线设计，不可直接替换到手机。

### 4.3 未验证风险：为何不能称点亮或可刷

1. **时钟与刷新率账面不一致。** 驱动从vendor源提取4-lane RGB888 sync-pulse视频720×1600，porch HSA4/HBP85/HFP85、VSA2/VBP8/VFP10，PLL_CLOCK277；静态推得PLL277×2=554 Mbit/s/lane、DRM pixel clock约92,333 kHz、名义约63.75 Hz。这与vendor声明66及硬件ATAG所示6070/6089不一致，尚未用实测像素时钟/驱动寄存器写入澄清。该矛盾未解决不能称稳定显示配置。候选默认背光亮度为0；即使prepare成功也不会自动亮，首次若进入硬件验证须受控极低亮度而非直接高亮或反复盲试。
2. **TPS65132供电、复位与上电时序未实测。** 5.9 V等映射仅来自vendor源代码/regmap语义；I2C错误处理和时序与vendor原始写序列不完全相同。电源使能GPIO178通常需bootloader保持高、候选不拥有它；GPIO45 reset、GPIO154背光及相关GPIO168/173只经源码/DTS映射，TPS电压/时序、I2C6实际ACK及ATF/secure路径未测。不能先把供电/ACK失败当DSI时序错，更不可在未知所有权下任意翻转电源脚。
3. **DSI/PHY与读回保护未验证。** 定制MTK DSI host/RX、PHY时序、CMD传输、时钟及背光集成未真机检验。候选在准备阶段通过 `mipi_dsi_dcs_read(ctx,0x04,...)` 预读ID以防错屏是保护设计，但主线此路径是否成功/返回何值未知；预期ID不是实测结果，读取失败也可能使prepare中止，绝不能为“点起来”停用保护硬推。
4. **结论。** native候选状态是**已离线编译但未硬件测试、未点亮、不可直接刷机的待审查输入**，不是本轮成果中的“可见输出”。手机本轮运行的是T145已证guarded simplefb，不是此native映像；不能把两份内核哈希、启动日志或成功证据混用。报告没有刷写、运行新镜像、改手机或改原T145树，也没有新授权。

## 5. 归位状态与下一步授权门

- **设备与发布边界。** 手机已由主代理核验回基线recovery、电量93，逐字节恢复`a5b482…07cc2`；T145、T146、T147三轮新身份/marker均已消耗，下一轮必须全新身份（DAND148或更高）与未用marker，旧授权不延用。Git仅发布本脱敏工程报告/哈希，原始日志/源码正文/hex/镜像/ELF/DTB/ramdisk/marker秘密与私有预览均不提交。
- **工程下一步，不是成功宣告。** ① 物理可见性先等真实目视/外部记录；若未见指定色条，不继续盲刷长窗或把CPU回读包装成scanout；fb0只作有界显示内存素材。② FBUI可继续作为离线原型审计/受控集成输入，但需新身份、新guest、独立timer/回滚与先验证目标open/ioctl/pwrite ABI；即使运行成功仍非Android GUI/scanout确证。③ 原生panel候选需独立工程审查PLL/刷新矛盾、TPS上电时序/GPIO所有权、I2C6及mtk_dsi RX，设计只读、可证伪且安全回程的仪表轮次；默认背光0，不可直接刷候选。④ Android可操作桌面目标未完成；T147没有改变此状态。

**最终判定：** T147长窗运行与独立回程安全成立、早期日志被环覆盖且无人目击，不是新paint/scanout证据；T146直接硬件证据仍限CPU可写回读，实际绘制后窗口4.282017 s。scanout不宜裸MMIO；fbui只有主机合成PASS；native NT36525B候选只有离线构建/结构成功，风险未清。手机归位基线，未见物理显示成功，未到Android桌面。
