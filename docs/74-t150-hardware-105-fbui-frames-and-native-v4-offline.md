# Round5 工程报告：T150 真机有界记录 105 个纯 CPU 报告完成帧；原生 panel v3/v4 推进状态机修复但仍离线 No-Go

**记录日期：** 2026-12-23（UTC+8）。**证据等级：** ① T150 完整 CRC 上行、`/dev/kmsg` 轨迹重建与精确回滚属真实设备证据；② 原生 NT36525B panel v3/v4 属作者用户态 mock、真实源码离线编译和独立只读审查，未上机。**结论：** T150 用全新身份 `DAND150SIGKEY`、同一已验证 guarded-LKFB `#145` 内核，仅把有界 `/fbui` 子进程的 stdout/stderr 从 T149 的 `/dev/null` 改送至 `/dev/kmsg`，使程序自身的帧报告第一次能通过完整真机捕获重建。完整 CRC 上行中，7.531430–14.488010 s 的 1,390 个 printk 片段按时间拼成 12,450 字符流，独立解析出 **105 条严格连续且唯一的 `FRAME 1..105 / presented 1..105`**；四页按24帧自动轮播，最后回绕 STATUS 至第105帧，在程序自身7秒 deadline 内正常停止，`status=OK stop=DEADLINE presented=105 input_events=0 elapsed_ms=6947 not-a-scanout-verification`。父进程等待返回 `status=0 / exit=0 / timeout=0 / killed=0`，随后 fresh `make_f2fs` 成功、真实 init 继续、独立12,000 ms timer 返回；ADB 自动回 recovery、电量93，手机与主机回滚64 MiB逐字节为基线 `a5b482…07cc2`。**这是 CPU 侧 105 个由程序报告完成呈现的帧，不是105次物理扫描/发光确认，不是 Android 桌面，没有 VBlank/硬件 ACK 或每帧 fb 回读；kmsg 本轮未溢出仅覆盖当前有界配置，不能任意扩帧。** 原生路线用同一主线 v1→v2→v3→v4 演进把确定状态机问题逐项缩小：独立审查确认 v3 闭合 F1–F3 却找到早期 prepare 失败后 enable 假成功的 **F5**；作者 v4 在锁内加 `prepared/powered/双轨` 守卫，mock `failures=0`，未改 v3 原件对照 `failures=17`，静态 **56 PASS**，实际离线重编出 `Image.gz` SHA `4006cd90…b781`，独立复核确认 **F5 已闭合**。但复核同时发现中低风险 **F6**：v4 成功路径绕过背光核心 `update_lock` 直接读 `props`，建议最终仍经 `backlight_update_status()` 核心锁更新。故主线冻结 v4 为当前有效离线修订，不称并发完全安全或硬件可用。**没有独立恢复兜底、原生候选未刷、真机 No-Go 未变，Android 可操作桌面目标仍未完成。**

## English abstract

Round5's T150 used a fresh identity and the same guarded-LKFB `#145` kernel; it did not flash the native panel candidate. The only functional boundary change in the bounded launcher routed the existing pure-CPU `/fbui` child's stdout/stderr from `/dev/null` to `/dev/kmsg`, retaining the 120-frame hard cap, 15 fps request, 7 s child deadline and independent 12,000 ms kernel timer. The 255,264-byte ASCII uplink and 127,353-byte decoded payload are CRC-complete and independently verified. Concatenating the 1,390 ordered level-12 printk payloads from 7.531430 to 14.488010 s reproduces a 12,450-character stream, SHA-256 `3f32e0ed…e3d71c`; parsing independently yields 105 unique contiguous frame records. STATUS frames 1–24 and 97–105, COLOR BARS 25–48, MOTION GRID 49–72, and HEARTBEAT 73–96 account for all 105; the child's own summary is `status=OK stop=DEADLINE presented=105 input_events=0 final_mode=0 elapsed_ms=6947 not-a-scanout-verification`. The parent observed `exit=0`, fresh mkfs succeeded, real init and the timer continued, and rollback exactly restored baseline. This directly evidences a bounded CPU rendering/presentation loop on real simplefb reporting105 completed frames; it does not provide per-frame hardware acknowledgement, readback, physical scanout, visual witness, or an Android GUI. Separately, native panel code evolved offline: v2 addressed F1/F3 but not F2; v3 addressed F2 and residual rails with mock pass0, and independent review closed F1–F3 but found F5 (an unprepared hardware could be marked enabled after an early prepare failure). v4 adds the four-condition guard under lock; mock pass0 versus v3 control17, static56 PASS, rebuilt offline artifacts hashed. Independent review confirms F5 closed but identifies F6, a deterministic unsynchronized props read/offset from backlight core's update_lock/ops_lock protocol with likely stale/repeated brightness rather than first-light failure. v4 is frozen as the effective offline artifact, not declared concurrency-safe or hardware-valid; F6, independent recovery, electrical/D-PHY/DCS evidence and explicit authorization remain gates.

## 1. T150 真机：有界 stdout→kmsg，精确报告105个完成帧

### 1.1 身份、改动边界与真实产物

- T150从已验证的 T149 隔离树独立复制为 `E:\9a\work\t150-device`，新协议/串口身份 **`DAND150SIGKEY`** 与主机新一次性marker，不改 T148/T149私有证据。内核仍同一 **`6.12.97 #145`**，对应已发布 guarded-LKFB 路径（内核产物 `a048e602…b3cb943`），**不是原生 v4**。boot候选 **11,749,376 B / 5737块** SHA-256 `5ab02ee8d3b8778efd9f97fab31739aff9fdf41445041bb39c2692560d1f5b7c`，写入后预测/回读整镜像 **`190252a0ef20ffb71db55754f62b68eb9d334bf3f6a808d83335e6839db76b14`**，元数据 `timer_ms=12000`。
- **只改重定向目的地，不改纯CPU dashboard逻辑。** 原30,224 B静态AArch64 ELF仍保持 SHA-256 `353f165212f07a963455e8e84f300fbae4428d74fbc224d21461b28151d09f3c`，放入新ramdisk作为 `/fbui`；T150监督器继续修正后的dup3检查、`frames<=120`硬上限、15 fps请求、子程序内部`ms=7000` deadline、父等待8,000 ms与超时终止、UI失败不阻断。差别是子进程stdout/stderr目的地由`/dev/null`改为`/dev/kmsg`，于是程序本来就有的帧轨迹进入有界内核日志，而不再被丢弃。主机/设备记录中`image.elf`所指T150 init为 **96,512 B** SHA-256 `bc545bf4bcc8eee5b92051b2d4a8ec166e771a7188688a69d5f1157cbdc54d1a`；新ramdisk **51,365 B** SHA-256 `aa9967dd518cfbf7d5084e077ba7acc8fd1adc3aace194f07f6779ac71645ce5`（两者已从`t150-device`独立重算）。构建时曾因把日志标签`nullfd`改成`kmsgfd`而不被静态guard识别，保留兼容标签后通过；是日志/守卫命名兼容，不是功能或身份变化。
- **适用边界。** 子进程只输出一次启动配置、每帧一条CPU侧完成报告、最后一条汇总；kmsg体积受120帧硬上限、运行parser/父监督约束。本轮实际105帧，完整CRC实得全部轨迹与总结，无溢满缺帧证据；这不证明kmsg-ring对所有未来负载或更高帧数安全。若改上限/延长窗口须重算ring预算，不能把“未溢出”当无界保证。输出也没有原始像素哈希、逐帧回读或内核硬件完成确认。

### 1.2 完整 CRC 上行、单次握手、写入与归位

- **上行独立复算通过。** 私有ASCII **255,264 B**，SHA-256 `87df193e75fcc6ae461344f2a58cc30b195da1ac4f260ea2f0a27f9bcc894e42`，纯ASCII无非ASCII/控制字符（除LF），首尾`T134 LOG_BEGIN/END 127353 195e5eee`。498条数据行全为合法小写偶hex：497×512加末行242字符，共254,706 hex→ **127,353 B**，SHA-256 `3425274ee9b0b81b909bcfb30ae930df3d948064492ac03a332bef2ca8920248`。从解码字节算`zlib.crc32`最终值`0xe6a1a111`，取反所得raw寄存器 **`0x195e5eee`** 与双端声明一致，`verified_full=true`。`decoded-t150-partial.bin`是历史命名实际等于完整raw，另有`t150-full-decoded.bin`，两者同哈希；完整解码2,414条可见记录、无NUL，从0 s boot banner至18.919300 s timer，不是partial/丢失帧的残片。
- **真实单次运行与主机记录。** 本地reboot **2026-12-23 02:40:25.4207**，COM28；主机`session_start`后`READY/identity_rechecked/marker_committed/go_sent_once/accept_valid`各一次，stdout仅`T150: accepted; consumed.`，不回显marker内容。主捕获完整ASCII、`elapsed_ms=12221`，随后ADB恢复正常并完成 `DAND150-SIGKEY.go.consumed`标记消耗。主机/ADB写入与设备回读均预测完整hash；64 MiB写后镜像尾55,359,488 B等于原备份。T150已耗，后续任何硬件试验须新身份/新marker/新授权。
- **最终归位。** 自动回原厂recovery后ADB稳定；回滚手机/主机镜像各自64 MiB，逐字节等于原备份 **`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`**。`protected recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606`未变，暂存清、/tmp T150清、marker已耗保留。最终记录为recovery、电量93、baseline。`rollback-record.json`记`exact_original_backup=true, protected_unchanged=true, staging_removed=true`；不是内核自己恢复基线的推断。

### 1.3 真机里程碑与前后启动连续性

以下时间均自完整解码的实机内核日志提取，非离线模拟；仅列脱敏字段与值。

| 内核单调秒 | T150实机事件 |
|---:|---|
| 0.092387 / 0.232407 | `LKFB: validated one-frame device supplied`；`fb0: simplefb registered!` |
| 5.428992 | `T119: READY snapshots=8 ram_mib=64 transient=1 userdata_ram=8 userdata_mib=1024`：fresh COW暂存就绪 |
| 6.738553 / 6.739238 | `KERNEL_RETURN armed timeout_ms=12000`；`KERNEL_TIMER arm_ret=0 budget_ms=12000` |
| 6.740247 / 6.740306 | `ARMED child=134 budget_ms=12000 grace_ms=1000`；`REAL_INIT_START pid=1` |
| 6.741547→7.528817 | T150FB open fd11、`chr=29:0` major29 minor0、FIX/VAR ioctl成功、720×1600 stride2944 bpp32 XRGB、smem4,710,400、mmap成功；munmap/close成功 |
| **7.526480** | **`T150FB: PAINT_OK bars=8 bpp=32 stride=2944 w=720 h=1600 pixels=1152000 bytes_written=4608000 mismatches=0`**：CPU一次性色条写入/回读仍成立，非scanout目击 |
| 7.529455 / 7.530878 | T150UI `BEGIN frames<=120 ms=7000 fps=15 page_frames=24 input=off parent_wait_ms=8000`；`SPAWN pid=2 pipe_ret=0` |
| **7.531430→14.488010** | 子`/fbui`向kmsg输出的1,390片段；内部帧报告及最终summary见下节 |
| **14.492412** | 父`WAIT pid=2 wait_ret=2 status=0 reaped=1 timeout=0 clock_fail=0 wait_fail=0 killed=0 kill_ret=0 elapsed_ms=6962` |
| 14.493911 / 14.494726 | `EXEC ok=1 pipe_ret=0 child_ret=0 exit=0 signal=0`；`DONE pid=2 exit=0 signal=0 reaped=1 exec_ok=1 continuing_original_startup` |
| 14.520739→17.271750 | UI正常返回后原启动继续：`FRESH_MKFS_DONE pid=3 wait_ret=3 status=0 exited=1 code=0 signal=0`（目标userdata、隔离COW、blocks28847355与既有选项） |
| 17.272971 / 17.274014 | `FRESH_MKFS_OK starting_real_android_init_after_success`；`T61E: EXEC name=init pid=1`真实init继续 |
| **18.919300** | `T133: KERNEL_RETURN timeout_ms=12000`：独立timer自动回程，随后ADB自动recovery、稳定回滚 |

T150比既有T148/T149更强的结论是：T149只由CLOEXEC pipe EOF与`exit=0`证明纯CPU `/fbui`在预算内正常完成，stdout丢弃使具体渲染轮次未知；T150确实捕获了该进程自己的逐帧完成计数。但两者共享同样的边界：**父进程/timer观察到的是用户态程序的返回和CPU写路径，系统仍由有界测试启动器驱动，不等于Android系统服务已启动可操作。**

### 1.4 kmsg片段重建、105帧独立核对与能证明到哪

原始解码日志仍含每条printk自己的层前缀/时间戳；子进程每次stdout小输出可能拆成多个printk record。按时间取 **7.531430–14.488010 s** 间连续的 `<12>` 子输出片段并**仅拼接payload、不插入分隔符**：共 **1,390片段、12,450字节/字符**，SHA-256 **`3f32e0edd306205962f5615f17ebdda74b05556b40ca69a18e9b164a01e3d71c`**，与私有重放文本`fbui-kmsg-reassembled.txt`独立重算逐字节相同。printk边界会丢/换行分隔，所以流中不必有LF；记录字段仍足以严格解析。1,390片段及全部帧字段也与`fbui-frames.json`独立解析结果完全一致。

重建流结构先为：动态FIX/VAR接受720×1600/stride2944/bpp32/XRGB8888；`output path: pwrite64 only, 1600 rows x 2880 visible bytes at y*2944; padding untouched`；`input disabled by --no-input; auto tour continues`；启动头`begin frames<=120 deadline_ms=7000 fps=15 page_frames=24 input=off stages=static-bss-4608000`。随后恰有 **105** 条 `[frame] FRAME …`，字段独立解析如下：

| 帧号范围（`FRAME` 与 `presented` 均相同） | 模式/页面 | 帧内序号 | 条数 |
|---|---|---:|---:|
| 1–24 | mode0 `STATUS` | 0..23 | 24 |
| 25–48 | mode1 `COLOR BARS` | 0..23 | 24 |
| 49–72 | mode2 `MOTION GRID` | 0..23 | 24 |
| 73–96 | mode3 `HEARTBEAT` | 0..23 | 24 |
| 97–105 | mode0 `STATUS`回绕 | 0..8 | 9 |

- 105条 `(frame,mode,name,page_frame,presented,input,visible_bytes,stride)` 两两唯一；逐条 `frame==presented==解析序号1..105`，无重复、缺号或重排。全部报告 `input=auto-only visible_bytes=4608000 stride=2944`；模式计数 STATUS **33**、COLOR BARS/MOTION GRID/HEARTBEAT各 **24**。这显示四页状态机真实轮转一次并回绕，不是同一日志行重复打印或仅启动/退出两条。
- 流最后实际summary为 **`[t147-fbui] done status=OK stop=DEADLINE presented=105 input_events=0 final_mode=0 elapsed_ms=6947 not-a-scanout-verification`**，与父进程14.492412的`status=0 exit=0 timeout=0 killed=0 elapsed_ms=6962`互相印证：子程序以内部7秒deadline正常结束，报告105帧而非被父进程超时杀；父耗时含启动/等待约6.962 s。`frames<=120`只是上限，实际提交给总结的是105，不能写成达到了上限或打印了120帧。
- **105的可证范围。** 这是真机guard-LKFB simplefb上，纯CPU进程每次完成其渲染/呈现循环后主动报告的 `presented` 轨迹；按其代码，presenter每帧对可见1600行各执行一次`pwrite64`（2880 B、行偏移`y*2944`，不碰padding），`status=OK`表示这一有界循环未出现短写/负错误而正常到deadline。105×1600=168,000是按代码定义的行写调用意图，不是外部系统调用计数器；日志未捕获每帧像素字节/哈希，也没有每帧回读fb。程序在写入返回后报告完成，**不能把软件返回成功升级为显示控制器确实读取、MIPI D-PHY锁定、面板像素发射或人眼看到105帧**。它也不构成Android GUI/SurfaceFlinger/vendor HWC修复；android用户态后续仍有自己的启动日志，没有本轮可操作桌面证据。纯粹、确证的新增结果是“有界CPU程序报告完成的帧数由未知变为105条连续真机轨迹”，不是物理scanout或桌面里程碑。

## 2. 原生NT36525B路线离线演进：F1–F3→F5→F6，v4冻结为有效离线产物但真机仍No-Go

### 2.1 从独立 v1 No-Go 到 v3 闭合 F1–F3

Round4独立审查的v1（panel源 `da0e3aa5…37564`，约13,392 B）为 **No-Go**：F1 prepare提交后背光失败仍返回负留下状态分裂；F2 unprepare/disable在改硬件后失败返回负使核心状态残留；F3背光失败可能留GPIO高。作者v2只针对 **F1/F3** 的失败回滚/上报语义收紧，mock报告`failures=0`、静态47 PASS，但未证明F2已闭合，且v2没有被独立审查追认为硬件可用。其教训是单个mock全绿不能代表覆盖了真实DRM bridge内核契约。

v3在全新隔离树只继续修改panel驱动：unprepare把suspend DCS视为best-effort，失败仍尽量完成其余关断、拉低reset并返回0让DRM清除prepared；disable先安全强制BL低/清标志并尽力DCS off；F3任何正亮度失败都拉低BL清使能标记。regulator以`outp_on/outn_on/powered`记录真实已开轨；关闭失败不谎报全清，后续prepare先处理残轨，不能清除时负返回且不重复enable。这是有意安全优先于vendor写序，尚无板级电气验证。作者保存证据：v3源码556行/15,748 B SHA-256 `34868c42a43902b41a1742b15ddc9b2b5c4cdfee4c4632c1b477958be897c6d2`（本报告从`artifacts-v3`独立重算）；实际Clang/LLVM重编译 `Image.gz` 11,585,583 B SHA-256 `689f36314bf9d7268553548f6407c80e3f594798478e4da88b7cf40e6775d93c`；harness `RESULT failures=0`、静态51项通过。独立复核者只读核对真实源/差异、复跑既有`harness-v3`与v2反证探针（确认v2原件F2确会留core状态），没有重编译或触手机。

独立审查 **[native-v3-independent-review.md](E:/9a/work/t149-analysis/native-v3-independent-review.md)** 的核心结论：**F1、F2、F3在各自已描述的正常/已准备路径闭合，regulator残轨与退避未发现新的确定性错误；但发现F5，仍No-Go。** 关键不是“作者说mock过”，而是审查按实际DRM core/bridge契约找到未覆盖的失败序列：

- **F5（v3，确定状态机问题）：** 早期prepare（ID/init/上电/调压等提交前）失败回滚后，核心`panel->prepared=false`且硬件未上电，这是正确prepare契约；但panel bridge的`atomic_pre_enable`是void并忽略prepare返回值，后续仍调用enable，而实际`drm_panel_enable()`不检查prepared，只看自定义`.enable`返回值非负便置核心`enabled=true`。v3的`.enable`未先查`ctx->prepared`，调用背光update_status时该回调在unprepared状态no-op返回0，因此出现“核心已启用、驱动prepared=false、供电/初始化已回滚”的假成功。之后直接enable可能被核心`if(enabled) return0`跳过，需完整disable→prepare才能恢复；这是可复现的错误路径，不主张必然永久损硬件。v3作者mock既有失败注入未覆盖这一核心包装调用序列，所以`failures=0`并不反驳独立发现。

### 2.2 v4 的最小修复、离线对照与产物核对

作者在新隔离树`/root/src/ack-6.12-t150-native`只改`nt36525b_enable()`（v3→v4 diff 35行，源556→573行、15,748→16,466 B）；旧v1/v2/v3树及导出产物保留。v4在`ctx->lock`内先满足 **`ctx->prepared && ctx->powered && ctx->outp_on && ctx->outn_on`** 全部四条件，否则解锁并返回明确 **`-EIO`**，在调用背光/GPIO/DCS/regulator前拒绝（零硬件事件）；满足时才在锁内取当前亮度并写背光再解锁。这样early prepare回滚后bridge即使仍尝试enable，负值也会使DRM核心保持enabled=false；正常已prepare并上电路径（包括disable后仍prepared的重复enable）可用，亮度0而真实已上电初始化允许核心enabled但背光暗。v3的F1–F3与残轨修复原样保留；v4不令void bridge传播错误，只把它变成安全拒绝并允许清障后再次正常prepare。

- **作者故障注入证据。** v4真实源码用户态harness输出 `RESULT failures=0`；同一新回归对未改v3导出件运行输出 `RESULT failures=17`，方向可证伪：五类早期prepare失败（outn enable、错/HX式ID、init第5条DCS失败、set_voltage失败、ID读错）各自“回滚后紧接enable”在v3上均出现 `immediate core_enable returned 0`、`core_en=1 bl=0 gpio=0`及后续disable非no-op，每类3个断言失败共15；两个白盒前置不一致再2失败。v4上五类均拒绝`-EIO`、核心enabled=false、GPIO/双轨关闭且零硬件模拟事件，清障后同ctx重新prepare完整成功；另覆盖prepared但未供电及core/ctx失配拒绝。静态输出最终 `STATIC_RESULT failures=0`，报告 **56 PASS**。
- **离线编译与独立重算产物。** 作者实际重编译`Image`、`Image.gz`、DTB成功，保存的版本证据记`Image.gz` **11,586,303 B SHA-256 `4006cd90ae9ae40e559553d2a20debcfece09f47a1666a32035ba9dad8b5b781`**，`Image` 32,311,304 B SHA-256 `6c8d5707a31b2e59a7b9d5c6907369a57722f167625d9c0402d5793728ca85cc`，`vmlinux` SHA-256 `eec27ab9d0f25940562f0e6b46d68238b89c2e0963d3adea0c9465f3fa9d5617`；DTB仍 `90f9e9db6184629e76589d31e2f3fe61d5680465fd1847b9b70d8130bf4e9aea`。本报告独立读取归档`t150-analysis/native-panel-v4/artifacts-v4`重算：panel源 `05b1780774e610c1cad31115bc786be211a1411a6557f39d04c28f88602041cb`、`Image.gz`=上述`4006cd90…b781`、`kernel.config` SHA-256 `b7bd137882ed5b7871aa4958ccdd1d0388c2cb56c30c9990c4982d9dcb8c57f8`，均与报告/版本证据一致。独立审查第7节只读核对实际树内与导出源同哈希、归档hash与保存日志；**没有自行重编译，也未另行重跑v4二进制**。这是作者mock与真实离线编译证据，不是真机测试。
- **独立确认F5。** 审查读v4实际启用路径、diff与保存输出后明确：F5已确定闭合；锁内四条件挡住未准备/部分上电/失配，不再靠背光no-op返回0假报；v4对照0与v3原件17方向合理，v3修复不退化。该结论仍只覆盖软件状态机与mock，不外推到物理电路。

### 2.3 新发现 F6：v4 成功路径绕过背光核心锁，冻结不等于完美

独立审查第7节确认F5后，又指出v4成功路径为在ctx锁内串联检查与写亮度，直接调用`backlight_get_brightness(ctx->backlight)`并自行`nt36525b_write_brightness()`；这绕过了常规`backlight_update_status()`所取得的背光核心 **`update_lock`**，也没有与`backlight_device_set_brightness()`更新`props.brightness`时持有的 **`ops_lock`** 建立同步。`ctx->lock`只串行最终硬件访问，不让对共享props的无锁读取成为C数据竞争安全。

- **F6定级与预期表现。** 中低风险、确定的锁/API约定偏离；典型为并发sysfs调亮度时读到旧值或重复写，随后回调通常会把最终寄存器覆盖为正确值，ctx锁也避免硬件访问互相重入。它不是已证实的“首亮必挂”、必然电气损坏或与F5同级的核心状态分裂；也不能写成“已完全修好并发”。本轮没有真机sysfs并发压力或KCSAN/lockdep动态报告，结论来自独立源码契约审查。
- **建议最小方向。** 保留v4四条件守卫解决F5，但成功路径恢复经`backlight_update_status()`走背光核心`update_lock`，由回调再按既有规则持ctx锁/查prepared，或采用与核心锁约定一致且经证明的封装；补并发sysfs/enable和锁序测试，由独立复核。作者后续v5尝试未落盘，不算本轮交付。
- **主线决定与门禁。** 当前冻结 **v4** 为有效可交付离线修订（`panel-dandelion-nt36525b-xinli.c` SHA `05b1…41cb`、`Image.gz` SHA `4006cd…b781`）并明确记录F6残余；不宣称并发完全安全、不宣称硬件有效、不建议把这份形态当终态提交上机。**v4和此前v1/v2/v3都未在T150或任何手机刷入**；T150运行的是guarded-LKFB `#145`，不是这份11.6 MB原生内核。原生硬件仍No-Go：无独立已验证恢复兜底，F4仍未补回（native config `DRM_FBDEV_EMULATION=y`、`FB_SIMPLE`未设等使已验证guard回退不在最终镜像），I2C6实际ACK、TPS两轨真实约5.9 V及GPIO178、GPIO45/154/168/173极性和上下电波形、DCS读ID确为期望、D-PHY/4lane/约554 Mbit/s lane/刷新口径与63.75 Hz矛盾、真实DRM绑定及DDP/RDMA/DSI输出、关屏恢复都无实测。离线`failures=0`、静态56 PASS和完整编译都不能替代这些硬件证据及新授权。

## 3. 证据矩阵与下一步最小边界

| 命题 | 本轮证据 | 严格结论 |
|---|---|---|
| T150是否真机完整上行 | ASCII255,264→498合法偶hex→raw127,353；独立CRC rawreg195e5eee匹配双端；单次握手/完整回滚 | **是完整CRC真机记录，非partial/QEMU/mock。** |
| T150纯CPU `/fbui`实际报告多少帧 | 完整解码按序重组1,390片段/12,450字符；独立解析105唯一连续FRAME/presented；子summary与父exit0互证 | **105个CPU侧程序报告完成的帧，四页覆盖并回绕；**不是120帧或物理扫描105次。 |
| T150是否证明scanout/肉眼/Android桌面 | fb0 CPU PAINT_OK、程序presented、无每帧ACK/回读/视觉记录；仍guard-LKFB测试启动器 | **否。**真实硬件CPU软件路径里程碑；没有新的物理可见/桌面声明。 |
| kmsg是否可无限增帧 | 本轮有界120上限、实际105、完整捕获无溢出；日志另含启动/timer | **仅当前有界配置通过；**扩大需重估ring，不能把成功外推。 |
| native v3 | 独立审阅确认F1–F3闭合；发现可确定复现F5，核心enabled可假1而硬件未准备 | **软件有实质改进但v3 No-Go；未刷。** |
| native v4 | 作者mock v4 fail0/v3对照fail17、静态56 PASS、实际离线重编；独立确认F5闭合并发现F6 | **有效离线修订，冻结v4；仍有F6、无并发完全安全/硬件声明；未刷，No-Go不变。** |

下一步不把T150的105条日志当作桌面验收，也不据v4 mock全绿去盲刷。纯CPU `/fbui`方向可在新隔离授权下把T150当作有界帧计数/延迟基线；任何扩大上限、加帧哈希或回读的验证都须重算kmsg预算、新身份/新marker并保持不替代物理观察。原生方向先处理F6锁约定与独立复核，再补可证独立恢复兜底、真实供电/复位/DCS/PHY及DRM输出逐级证据与明确用户授权；在此之前不触碰手机原生boot。当前手机已确认恢复基线`a5b482…07cc2`/recovery/电量93，T150已耗，Android可操作目标仍在进行中。
