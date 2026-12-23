# Round4 工程报告：watchdog 与原生候选 No-Go；T148 真机捕获 dup3 集成缺陷；T149 修正后纯 CPU /fbui 有界运行并正常完成

**记录日期：** 2026-12-23（UTC+8）。**性质：** ① 独立 watchdog/自动恢复审计与原生 NT36525B panel 驱动 v1 审查、作者 v2 mock/离线复编译；② T148、T149 两轮完整 CRC 上行验证的真机试验。**证据等级严格分开：** 独立审计、作者用户态测试、编译产物、真实设备日志不可互相替代。**结论：** Round4 **没有刷入原生点屏候选**。独立 watchdog 审计认为，当前没有已证独立于 Linux 软件、能对每次高风险试验保证返回原厂 recovery 的兜底；独立 review 对 v1 判 **No-Go**，发现 prepare/unprepare/背光失败路径的确定性状态机缺陷。作者在真实驱动源码的用户态 mock 中，v1 得 `failures=6`，修改后的 v2 得 `failures=0`，静态47项通过，并离线重编译出 v2 `Image.gz`；这些仅证明该 mock 范围内回归与离线构建，v2 未获独立复核或真机验证，**仍不可刷**。另一方面，同一已验证 guarded-LKFB `#145` 路线上，T148 与全新身份修正后的 T149 均取得**完整 CRC 上行**、真实 fb0 CPU 写入/回读 `PAINT_OK` 和精确基线回滚。T148 的集成启动器把 `dup3` 成功返回的正 fd 值1/2误判为失败，导致 `/fbui` 在 exec 前退出125，但原 fresh-mkfs 与 timer 未被阻断；T149 修正后在真机实际执行纯CPU `/fbui`，受自身7秒预算约束运行约6.946秒并以 `exit=0` 正常完成，随后 fresh `make_f2fs` 成功、真实 init 继续、独立 timer 自动回程。**这证明的是有界纯CPU用户态目标路径确已运行且未报写出错，不是 Android 桌面、不是 panel scanout/肉眼可见，也未修复 vendor HWC。**

## English abstract

Round4 did not flash the native panel candidate. Independent watchdog and recovery audits find no proven software-independent guarantee that every risky trial returns to stock recovery, and an independent review of native driver v1 is No-Go because deterministic failure paths leave prepare/unprepare/backlight software and hardware state inconsistent. The author's x86_64 userland mock of real driver code reports six failures for v1 and zero for v2, with 47 static checks passing and a newly rebuilt offline `Image.gz` (11,586,219 B, SHA-256 `cfbdefba…0e82c2`); this is author mock/offline evidence only, not independent v2 approval or hardware proof, and v2 remains non-flashable. In contrast, two CRC-complete real-device runs used the previously verified guarded LKFB `#145` kernel, never the native candidate. T148 proved eight-bar CPU paint on fb0 (1,152,000 pixels, 4,608,000 bytes, zero mismatches), but its launcher treated successful positive `dup3` return values as failure; the child exited 125 before executing `/fbui`. The nonblocking design was exercised: fresh mkfs and the independent 12,000 ms timer continued, followed by automatic recovery and exact rollback. T149 rebuilt a fresh identity with corrected descriptor checks, verified complete CRC again, repeated PAINT_OK, and for the first time on hardware executed bounded pure-CPU `/fbui` with `WAIT status=0, exited timeout=0, elapsed_ms=6946`, confirming exec through the CLOEXEC pipe and normal `exit=0`. The child's stdout was intentionally discarded, so exact presented frames are unknown and no visual witness or physical scanout is claimed. Fresh mkfs succeeded, real init continued, the timer returned, and rollback matched baseline byte-for-byte. An ADB/USB re-enumeration race during T149 rollback caused only a failed first push with no write; fresh observation and stable retry completed safely. Neither the vendor HWC failures nor Android desktop bring-up were resolved.

## 1. 原生点屏路线为何停在授权门外：独立审计、No-Go 与作者 v2 的准确等级

### 1.1 独立 watchdog/recovery 审计：没有已证兜底

`t148-analysis/watchdog-recovery/report.md` 只读审查内核与恢复路径，未接触手机。其门禁结论是：**目前没有已证实、独立于 Linux 内核软件、并且每次试验都保证返回原厂 recovery 的自动兜底。** 因而不得无人值守启动新的高风险原生 DSI/panel 候选；先要离线或确切证明引导/恢复行为。

- **硬件看门狗是复位执行器，不是恢复入口选择器。** 审计所查 vendor MTK WDT 超时上限约31 s、驱动可配 `nowayout=false`，但重启回调忽略 kernel restart 的命令/原因且没有写 BCB/misc 选择 recovery；PSCI restart 路径也不把本次内核内的 `kernel_restart("recovery")` 转为持久恢复意图。WDT 自动复位只保证（若硬件与时钟正常）“能重启”，不保证 bootloader 下次选 recovery；不能倒推现有 LK/preloader 会如此选择。
- **T133 软件 timer 的已证范围仅限内核正常调度。** T145/T146/T147等正常返回证明其所用路径有效，不证明 panic、irq 关闭、早期 probe 挂起或硬件总线卡死时还能执行；只要调度、时钟、workqueue 或内核自身失效，到点回调就无保证。RAMCOW 保护的是存储隔离，不是复位命令或回 recovery 策略。PMIC/按键长按/看门狗等硬件动作若仅产生普通 reset，也不能冒充已有 recovery-command 证明。
- **BCB/bootonce 不能靠命名假设。** Android BCB/bootonce 若要真正生效，需要 vendor LK/preloader依据本机未证实的 misc/para 布局选择下一轮。单次烧录命令不可能既让下一次普通启动进入试验内核，又在试验中途挂死时自动保证改选 recovery；没有证据支持该 bootloader 路径。USB 重枚举只是主机观察，不是复位或恢复选择的证明。

因此这是**证据缺失下的工程 No-Go**，没有把“未知 bootloader 行为”写成“绝不可能恢复”；也不是本报告对手机下发任何新试验授权。

### 1.2 独立 v1 审查：No-Go，问题在出错后的提交状态

`t148-analysis/native-panel-review/report.md` 独立审查的是 T147离线原生产物 v1：panel源码 SHA `da0e3aa5c274c7bfe91cf17b161932ed451a8166ffc21f465d6b0ed119c37564`。结论 **No-Go：当前不可上真机点屏**。正常路径的 init/睡眠表、亮度公式和TPS65132映射静态看与vendor相符，不等于硬件正确；以下也不是宣称屏幕已损坏或必然炸，而是出错路径存在可审查的状态不一致及没有独立回退。

| 发现 | 级别 | 出错序列与后果 |
|---|---|---|
| F1：prepare 已提交后返回错误 | 高 | ctx标记prepared并提交/解锁后若首次背光更新失败，函数返回负值却没有回滚prepared/regulator/reset。DRM core据此认为prepare失败、面板未准备，但硬件/软件内部已上电并处于prepared，错误路径后续行为不再一致。 |
| F2：unprepare/disable 出错留下反向状态 | 高 | 已断电或灭灯后suspend DCS失败使函数返回负值；DRM core保留的prepared/enabled状态与硬件/驱动状态不一致，后续prepare可能跳过，而面板实际已关或半初始化。 |
| F3：背光失败可遗留 GPIO 高 | 中 | 高亮度路径在DCS `0x51`写入前已拉高GPIO154/enable；若后续写失败，错误路径可能不撤销该GPIO或保留软件标记，遗留背光高及旧亮度风险。vendor也有弱点不等于本候选已被硬件证明发光。 |

此外，v1沿用 `DRM_FBDEV_EMULATION=y`、关闭 `FB_SIMPLE`，移除了T145/T146已验证的guarded LKFB回退路线；旧PLL/刷新率口径差、I2C6/GPIO178所有权、TPS时序与真实DCS ID仍未测。独立审查者认可的原则仅是：若以后真做定点硬件bring-up，必须先复核修复后的驱动、有已证外部回退、取得该轮明确授权并做分阶段探针；**本轮没有满足这些门，实际也没有烧录。**

### 1.3 作者 mock 与 v2 离线重建：结果有限但有用，仍不是可直接刷的修复版

`t148-analysis/native-panel-tests/report.md`记录作者把真实panel C函数/结构通过x86_64用户态shim编译执行，注入DCS/GPIO/regulator/睡眠等故障。它比纯静态阅读多覆盖了错误分支，但不运行ARM64内核、真实DCS、电源轨、I2C ACK或面板物理时序。

- **真实驱动源码的mock回归：** v1输出 `RESULT failures=6`，集中在上述背光错误回滚及prepare/unprepare提交状态等缺陷；v2输出 `RESULT failures=0`，静态检查报告记 **47项 PASS**。这些数字是**作者针对其真实源码mock/静态工具**的结果，不是独立审查者给v2的合格结论，也不是真机pass计数。
- **v2改了什么、没证明什么：** 按测试报告，v2只修改panel驱动：对已提交prepare之后的背光失败走 `dev_warn` 并保留成功准备/上电状态供上层重试；对点亮助手，只有本次调用真正拉高的GPIO才在失败时回拉并清软件bl_enabled，避免误关此前已开的背光。这些改动改善了被注入的路径；未由独立 reviewer复核，也没有实际板级电气结果证明背光真灭、GPIO真低或regulator状态正确。测试本身依赖mock，不能外推至真实故障恢复。
- **离线产物独立核对。** v2从新隔离树重编译，v1原树和归档未覆盖。本报告读取 `t148-analysis/native-panel-tests/artifacts-v2`（嵌套在该分析目录下）并重算：

| v2归档文件（不提交二进制/源码正文） | 大小 | SHA-256 |
|---|---:|---|
| `Image.gz` | 11,586,219 B | `cfbdefba7146f076da2fb3f7cc2135ebe876c0852d8eb32e5928a5889f0e82c2` |
| `dandelion.dtb` | 33,194 B | `90f9e9db6184629e76589d31e2f3fe61d5680465fd1847b9b70d8130bf4e9aea` |
| `kernel.config` | 243,386 B | `b7bd137882ed5b7871aa4958ccdd1d0388c2cb56c30c9990c4982d9dcb8c57f8` |
| `panel-dandelion-nt36525b-xinli.c`（v2） | 13,706 B | `e016554f6dd132cb6bbd68cd62005641171389e7b101578dc3563e05d01fd871` |

报告另记v2 `vmlinux` SHA-256 `5dddf6f6486d8bd2644f1a4f79214bca6aaf1d425ac6c6a1c8fa5442329f12ba`；DTB未变与仅改panel错误路径、沿用既有DRM/config选项相容。真实Clang/LLD离线编译只在宿主完成，v2仍未做T147式实机加载。**T148、T149都没有刷这份原生v2**；两轮boot里是先前验证的guarded-LKFB `#145`内核。v2状态维持“作者mock/离线可构建、独立复核与真机均缺、不可刷”。

## 2. T148 真机：完整捕获证明纯CPU色条，并抓住离线未覆盖的 dup3 缺陷

### 2.1 集成设计：原ELF不变，受控子进程仅在一次性色条之后运行

T148在隔离新树 `E:\9a\work\t148-device` 集成已验证的离线 `/fbui`。30,224 B静态AArch64 ELF保持原SHA-256 `353f165212f07a963455e8e84f300fbae4428d74fbc224d21461b28151d09f3c`，作为普通initramfs文件 `/fbui`（dev/init/fbui/trailer的第三newc项），**不是嵌入init**；第三方ELF可能含旧协议字符串不构成运行身份，guard/pins按新T148标识。真机产物独立重算：init **96,504 B** SHA-256 `2d65e53065e62cea0e9bce1e34e8b4cee37534569d1a4f4c5a87cf79dd97f2d1`；ramdisk **51,349 B** SHA-256 `d22ea443e5b13564c450daa42036061f31d2ae5370f08a5bce348ce471064fff`；boot候选 **11,749,376 B / 5737块** SHA-256 `e48ce84c949ec0a7f435ba7ab51a988faabab110e31ee00df3056ca3e5827213`。

- **启动器边界。** 在T148FB的真实mmap paint与munmap/close之后，由新guest init执行一次性有界监督：fork/clone子进程，子进程把stdout/stderr重定向到null后 `execve /fbui`；父进程用带CLOEXEC的pipe EOF判断exec成功，WNOHANG等待、父预算8000 ms，超时则终止/收割，只记日志，不以UI错误/超时阻断原fresh-mkfs与真实init。传入参数为 `--no-input --frames 120 --ms 7000 --fps 15 --page-frames 24`，子进程自己的7秒渲染预算先于父等待上限。该设计不是强实时或不可杀保证：若子进程卡在内核不可中断写路径，SIGKILL也可能不能立即生效；本轮实际未卡住。T148前只有离线audit/静态与构建验证，**真正硬件首次执行即发现下面的syscall glue缺陷**。
- T148固件元数据曾把timer误写18000 ms，依据嵌入guest定义更正为12000 ms后打包；boot字节/SHA不变，真机内核日志确认12,000 ms。此处保留更正痕迹，不把元数据笔误当作硬件预算。

### 2.2 完整 CRC 上行与实机时间线

主机/ADB写后与回读SHA均 `b36f313f8fd2b9795d1aba5aad9210f7f8169dec3b6736d5170579523920e8ba`，尾55,359,488 B等于备份，protected不变。真实单次运行采用新DAND148身份/marker：精确本地reboot为 **2026-12-23 02:27:03.0588**，COM26；READY、身份复核、marker持久化、单次GO、accept均一次。主机完整捕获ASCII 347,231 B，elapsed **12,305 ms**；stdout仅确认 `T148: accepted; consumed.`，不回显秘密。以下为完整解码核验的**实机**记录，非QEMU或mock推断：

| 时间（内核单调秒） | T148日志关键事实（脱敏） |
|---:|---|
| 0.092108 | `LKFB: validated one-frame device supplied`：新身份仍通过硬件供帧guard |
| 0.231883 | `simple-framebuffer ... fb0: simplefb registered!` |
| 6.660260 / 6.660941 | `KERNEL_RETURN armed timeout_ms=12000`；`KERNEL_TIMER arm_ret=0 budget_ms=12000` |
| 6.663296→7.449793 | T148FB一次运行：open fd11、char major29 minor0、FIX/VAR、720×1600 stride2944 bpp32、smem4,710,400、mmap成功、munmap/close成功 |
| **7.447465** | **`PAINT_OK bars=8 pixels=1152000 bytes_written=4608000 mismatches=0`**：CPU写入真实fb0并回读一致 |
| 7.450431 / 7.451884 | T148UI `BEGIN path=/fbui frames=120 ms=7000 fps=15 page_frames=24 input=off parent_wait_ms=8000`；`SPAWN pid=2 pipe_ret=0` |
| **7.451977** | **`REDIRECT_FAIL nullfd=11 dup1=1 dup2=2`**，重定向助手错误地报告失败 |
| 7.457529 | `WAIT pid=2 wait_ret=2 status=32000 reaped=1 timeout=0 ... killed=0 ... elapsed_ms=6`；32000=`125<<8` |
| 7.459039 / 7.459892 | `EXEC ok=0 pipe_ret=0 child_ret=0 exit=125 signal=0`；`DONE pid=2 exit=125 ... exec_ok=0 continuing_original_startup` |
| 7.485888→10.307432 | **UI失败后原启动仍继续：** `FRESH_MKFS_BEGIN target=userdata blocks=28847355 flags=-f -g android -O project_quota,extra_attr`；`DONE pid=3 wait_ret=3 status=0 exited=1 code=0 signal=0` |
| 10.308652 / 10.309696 | `FRESH_MKFS_OK starting_real_android_init_after_success`；记录真实init exec继续 |

**缺陷解释与严格含义。** `dup3`成功时返回新的正fd号，本路径返回1、2；T148启动器写成 `if (d1 || d2)`，于是把成功返回值当布尔真而进入 `REDIRECT_FAIL`，子进程在exec `/fbui`之前以125退出，CLOEXEC管道EOF/`exec_ok=0`正确暴露没有成功执行。这是硬件整体集成才暴露的OS syscall glue问题，纯算法/UI离线单测得不出该硬件运行结论，不能把此前“离线测试通过”延伸为集成已通过。**T148成功的是真实T148FB色条与失败非阻断性；`/fbui`本身未在该轮运行，不能把T148算纯CPU dashboard完成或点亮panel。** 两个失败子路径`mkfs`和timer都独立继续；但本轮UI在exec前快速失败，不能据T148宣称对任意运行中卡死都能强制终止。

### 2.3 完整捕获真实性、自动回程和回滚

T148原始私有ASCII 347,231 B，SHA-256 `d5a5fc1770e52039b56100207be42f96e9ae4e4b39ae87baba0ca783627880a3`；两帧界均声明 `raw173247 CRC bbf38a42`。数据677行全为合法小写偶长hex：676×512加末行382个hex字符，共346,494，解码 **173,247 B**，SHA-256 `cbee5fe6486a6b250cc2e2cdeca6885c19052b5bdbda077d37ff3d636d0e0f89`。独立从解码字节计算标准`zlib.crc32`最终值再按捕获约定取反，写回寄存器 `bbf38a42`，与开始/结束声明一致，`verified_full=true`。`decoded-t148-partial.bin`只是历史命名，实际与完整raw同哈希；另有`t148-full-decoded.bin`。没有T147式少行或CRC失败。

timer最后记录 `[18.911129] T133: KERNEL_RETURN timeout_ms=12000`，回原厂recovery、记录电量93。自动回滚后手机/主机64 MiB镜像逐字节等于原始备份 **`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`**；protected recovery `4d39e59f…4bd551`、vbmeta `0038b749…76a606`未变，暂存清、T148 marker已耗保留。T148安全回滚的是原boot备份，不把“自动回recovery”记成内核自动回滚候选。

## 3. T149 真机：修正身份与描述符判定后，有界纯CPU /fbui 闭环成功

### 3.1 新产物和修正点

T149从T148**另复制全新隔离树**、全新协议/身份与主机marker，未改T148私有证据、未复用旧授权。启动器把错误判定修为 `if (d1 != 1 || d2 != 2)`，与本次dup顺序成功返回1/2匹配，负错误值才拒绝；其余仍以子进程自己的渲染有界预算和父监督为准。独立重算产物：init **96,512 B** SHA-256 `88224e90b8d746f9aa0667925f4c00484a5592abe4c469d68e64ac5a27423527`；ramdisk **51,357 B** SHA-256 `64c54db21255337f9be7b71cdc4a4e43860f8c2aad2d4509f71e52003eb6d86a`；内嵌fbui ELF仍原30,224 B/SHA `353f…09f3c`。boot候选 **11,749,376 B / 5737块** SHA-256 `69c7cfcba968da2fb45ae01d2dddccbba151ce0cf1df1fd51e748d0e293af0cd`，pred/写后回读 **`78ce7d0f1bdc9dee75d8174ab0be50e4fc908cb7482e9e48ca9977da1dd2880f`**，尾55,359,488 B等于备份，protected未变。

### 3.2 完整 CRC 上行再成立

真实单次reboot本地 **2026-12-23 02:30:06.4230**，COM27，单marker/GO/READY/ACCEPT各一次；ASCII **175,683 B**、SHA-256 `168492d68f3e484a6f1de3d6dc14d9af819fe149bd255317ad4bc72c76fd3f77`，主捕获elapsed **12,275 ms**，stdout `T149: accepted; consumed.`。两帧界声明 `raw87641 CRC bd9c00c5`；343条数据行均合法小写偶hex，342×512加末行178，共175,282字符→ **87,641 B**，SHA-256 `a279439035d9fd0dd9eeb5aec0f4aeb9fac84923d17399cbfeaadf2c37d9938f`。独立CRC复算rawreg=`bd9c00c5`（`zlib.crc32`最终值取反），与双端声明一致，`verified_full=true`。完整头行是0秒Linux boot banner，共1,030条解码行且无NUL；`decoded-t149-partial.bin`与`t149-full-decoded.bin`均与raw同哈希。timer出现在第1029条，其后第1030条是18.911973 s用户态init的shutdown日志；两者都在已验CRC的完整捕获内，不能把“timer非文件末行”误读为缺尾。

### 3.3 实机关键记录：两轮PAINT_OK都是 CPU 路径，不代替 scanout 观察

| 时间（内核单调秒） | T149真机记录（脱敏） |
|---:|---|
| 0.092064 / 0.232410 | `LKFB: validated one-frame device supplied`；`fb0: simplefb registered!` |
| 5.418696 | T119 READY，fresh COW快照等就绪；不表示Android桌面 |
| 6.688112 / 6.688794 | `KERNEL_RETURN armed timeout_ms=12000`；`KERNEL_TIMER arm_ret=0 budget_ms=12000` |
| 6.691126→7.477668 | T149FB：open fd11、`chr=29:0`、FIX/VAR、720×1600、stride2944、bpp32、smem4,710,400、mmap出新映射、完成后munmap/close均成功，标志`once=1 path=/dev/fb0`、`continuing_original_startup` |
| **7.475339** | **再次`PAINT_OK bars=8 bpp=32 stride=2944 pixels=1152000 bytes_written=4608000 mismatches=0`** |
| 7.478306 | `/fbui`子进程监督`BEGIN frames=120 ms=7000 fps=15 page_frames=24 input=off parent_wait_ms=8000` |
| 7.479784 | `SPAWN pid=2 pipe_ret=0`；spawn成功，不再出现REDIRECT_FAIL |
| **14.426081** | `WAIT pid=2 wait_ret=2 status=0 reaped=1 timeout=0 clock_fail=0 wait_fail=0 killed=0 kill_ret=0 elapsed_ms=6946` |
| **14.427597** | `EXEC ok=1 pipe_ret=0 child_ret=0 exit=0 signal=0` |
| **14.428412** | `DONE pid=2 exit=0 signal=0 reaped=1 exec_ok=1 continuing_original_startup` |
| 14.454395→17.191233 | 随后`FRESH_MKFS_BEGIN`同一新data COW目标/选项→`DONE pid=3 status=0 exited=1 code=0 signal=0` |
| 17.192452 / 17.193495 | `FRESH_MKFS_OK starting_real_android_init_after_success`，记录真实init继续启动 |
| **18.911147** | `KERNEL_RETURN timeout_ms=12000`，之后18.911973用户态init记录shutdown；独立timer先已生效 |

**`exit=0`能证明到哪。** CLOEXEC写端随成功exec关闭，父读pipe EOF且子进程正常退出，合起来支持 `/fbui`确已exec并完成，而不是exec前错误码。子进程从spawn到wait约6.946 s，在自身`ms=7000`预算内正常退出；父8000 ms等待没有触发timeout/killed。按已记录程序语义，`/fbui`主循环只有渲染/呈现步骤全部OK才返回0；逐行`pwrite64`遇到短写/负错误会立即停并非零退出（如错误7），故本次退出0支持**有界渲染与呈现写入路径未报错、正常完成**。**不能超出日志：** stdout/stderr按设计进`/dev/null`，没有每帧trace，故不能声称实际输出了多少帧，更不能把配置上限120帧写成已呈现120帧；没有独立fb返回回读或外部摄像，故仍不证像素实际扫出、肉眼可见、vblank同步、无撕裂或Android桌面。T149是纯CPU轻型bring-up dashboard真机运行成功，不是native panel候选被测试，也不是vendor HWC修复。

### 3.4 自动回程、回滚竞态透明记录与最终归位

- T149结束由内核独立timer记录返回，ADB自动回recovery、电量93。回滚第一次`adb push`时手机刚回recovery正发生USB重枚举、ADB短暂不可用，**命令在push/dd真正写入前失败，设备未被改写**；没有把传输错误当成功。重新观察确认手机仍在recovery、boot候选仍完整、原备份完好，待ADB稳定重试push+dd成功；最终手机与主机回读64 MiB均逐字节等于原始基线`a5b482…07cc2`，protected recovery/vbmeta未变、暂存清、marker耗后保留，证据未损坏。T148/T149两轮回recovery后可见ADB/USB重枚举短竞态，T149首次回滚是实际被记录的一例；记录透明，不据此淡化最终精确归位。
- T148、T149新身份/marker均已消耗，下一轮若继续硬件工作必须全新T150+/DAND150+及新marker，不复用本轮配对文件/授权。当前手机在原厂recovery、基线`a5b482…07cc2`、电量93；目标Android可操作桌面仍未达到。

## 4. 最终证据矩阵与下一步最小授权门

| 命题 | 本轮证据 | 结论 |
|---|---|---|
| 原生候选能否现在刷机点亮 | 独立watchdog无兜底 + v1 review No-Go + 作者v2仅mock/离线 | **不能。** Round4未刷，仍不可直接刷，v2不是已批修复版。 |
| T148/T149有没有完整取得设备输出 | 两轮ASCII→偶hex→raw逐字节解码CRC重算均匹配双端声明 | **有完整已验CRC上行**，非partial，不是QEMU/mock记录。 |
| simplefb CPU写入是否成功 | 两轮真实PAINT_OK各8 bars、1,152,000像素、4,608,000 B、mismatch0 | **是；**仍仅CPU/RAM写入回读，不是物理scanout/肉眼可见。 |
| 纯CPU `/fbui`是否真机成功 | T148 dup3 bug在exec前exit125；T149修正新身份后exec EOF、exit0、预算内6.946 s，之后mkfs/init/timer继续 | **T149是首个真机有界执行/正常完成证据；**T148的UI路径只证明快速失败非阻断，其色条PAINT_OK另见上文。实际presented帧数未记，无scanout/Android GUI声明。 |
| 安全性/归位 | T148/T149独立12,000 ms timer、自动recovery、精确基线与保护分区不变；T149首次rollback push竞态未写后稳定重试 | **最终归位成立；**回滚不是内核自动恢复boot，竞态只影响当时ADB传输，无数据损坏。 |

下一步不是加时盲刷或宣称成功桌面。原生方向须先解决“高风险试验失败后谁保证回recovery”的独立证据，补足v2独立审查、真实硬件风险与受控探针方案，再次明确用户授权；v2作者mock通过不能替代这些门。对已真机走通的纯CPU `/fbui`，可只用隔离数据做有界性能/帧计数观测或未来离线显示素材准备，但任何新试验仍需新身份/新授权且不得把CPU完成包装成物理可见或Android可用。厂商HWC/SurfaceFlinger/Android启动失败仍未修，手机保持基线。
