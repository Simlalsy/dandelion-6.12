# Round8 工程报告：T154 父进程在子进程回收后只读重映射 fb0，可见区哈希与第105帧离线 golden 一致

**记录日期：** 2026-12-23（UTC+8）。**性质：** 全新 `DAND154SIGKEY` 身份的真实设备试验，仍运行已验证 guarded-LKFB `#145` 内核上的纯 CPU `fbui`，不是原生 panel v5，也不是 Android 桌面。**核心结果：** 完整CRC上行证明父进程在独立内核timer回程前，于子`/fbui`成功回收之后以 **O_RDONLY / PROT_READ / MAP_SHARED** 重新映射真实simplefb，只读遍历并哈希了 **4,608,000 B可见像素**（1600行×2880 B、stride2944、跳过共102,400 B行尾padding）。硬件回读的整帧FNV-1a64 **`c1e21f3be739d50d`** 及首/中/末像素 `0x0000e5ff / 0x00061426 / 0x00000000` 与用**未修改 `fbui.c` 独立离线生成的第105帧golden**（4,608,000 B，SHA-256 `1ccb3fb9e3858fe9d3f7e458f36be1384bf39aa9c6dbeddfa121e83d7b6b18fe`）一致；第104帧对照哈希 `ee7649c2db7968ad` 且相差8,780像素，排除任意常量输出的解释。padding前后FNV同为 `5125674880996325`（`0x001235c62e8413e5`）、`PAD_MATCH ok=1`。这使证据从“子程序报告完成105帧”提升为“程序退出后，独立父映射读到的最终framebuffer RAM可见内容就是确定性预期的第105帧，且padding未变”。**仍只证CPU可见的fbdev内存最终状态，不证物理scanout、像素实际出光/目视、每帧瞬时显示或Android桌面。** fresh mkfs随后成功、真实init继续，timer在18.655981 s回程，ADB自动recovery电量93，手机/主机回滚至基线`a5b482…07cc2`逐字节一致。目标可操作Android桌面仍未完成。

## 1. 身份、离线验证模块与真实固件轨迹

- T154从已验证T150复制到全新隔离树，使用新 **`DAND154SIGKEY`、T154协议/wire前缀/gadget t154/主机新marker**；未改T150或更早私有证据。实际产物独立重算：guest init **107,392 B** SHA-256 `ba14c23187d002a4d9126f77fa7d1e7b747ea2a9490ec3043d5abb65f46fa645`；ramdisk gzip **55,057 B** SHA-256 `17f532b57902b2b49561b8fd90e76edaaa2d2a2e2025a995032993cb8aa3d067`；内嵌原`/fbui` ELF保持 **30,224 B** SHA-256 `353f165212f07a963455e8e84f300fbae4428d74fbc224d21461b28151d09f3c`。新init包含`t154ui`（保留有界kmsg轨迹）与新增父端`t154verify`模块：色条一次性绘制后执行padding前采样；随后启动并回收原fbui；仅当child已reaped才独立O_RDONLY重开映射；验证失败只记录并继续原启动，不静默回退写权限。离线`fbui-verify/report.md`记录真实ELF反汇编/符号、独立审计及26项FNV/布局主机单测（含ASan/UBSan）通过；单测只证哈希/几何逻辑，不代替真机mmap/ioctl结果。
- 新boot候选 **11,751,424 B / 5738×2048 B块** SHA-256 `7923f18381d857a3adca67fdc598f1281b9230c93e2518fc72a9f5e3e4ee36d7`，仍同一`#145`内核产物`a048e602…b3cb943`，timer预算12,000 ms。写后设备/主机完整回读 **`e519894339d8f4c9d2bef3ea5c6fb0c6624a82374fa01f6de37b941b07b32379`**；本报告独立核对回读前11,751,424 B哈希等于候选、其后55,357,440 B与完整备份逐字节相同。完整备份/回滚均采用`adb pull`二进制取证并核SHA；未用于刷写的错误中间备份不计证据，后续仅用二进制pull。
- 一次早期`adb reboot recovery`只重启了原厂recovery，**未出现READY、未启动候选、未占marker，不计试验**。唯一计数的普通reboot本地 **2026-12-23 03:46:34.009**；主机解析COM29后新身份READY、复核、marker持久化、单次GO、ACCEPT各一次，stdout仅`T154: accepted; consumed.`、stderr空，捕获完整ASCII持续 **12,127 ms**。最终marker size1 B、已耗。
- 可独立复核的实机时间线（完整解码日志）：

| 内核单调秒 | 事件 |
|---:|---|
| 0.092234 / 0.232799 | `LKFB: validated one-frame device supplied`；`fb0: simplefb registered!` |
| 6.582345 / 6.583027 | `KERNEL_RETURN armed timeout_ms=12000`；`KERNEL_TIMER arm_ret=0 budget_ms=12000` |
| 6.584133 | `T133: REAL_INIT_START pid=1` |
| 6.585372→7.372705 | T154FB一次性8色条：rw mmap成功、munmap/close成功；`PAINT_OK bars=8 pixels=1152000 bytes_written=4608000 mismatches=0` @7.370366 |
| **7.373344–7.395431** | `T154VF: BEGIN read_only=1 prot=read shared=1 region=fb0`；`MAP phase=before ... bytes=4710400 prot=read shared=1 ro_fd=1`；`PAD_BEFORE fnv1a64=5125674880996325 count=102400 rows=1600 row_bytes=64 stride=2944 valid=1`；unmap/close0 |
| 7.395982 / 7.397425 | `T154UI: BEGIN path=/fbui frames=120 ms=7000 fps=15 page_frames=24 input=off parent_wait_ms=8000`；`SPAWN pid=2 pipe_ret=0` |
| 7.397936→14.355738 | 子进程kmsg先有3条fb/output/input说明，再从`[t147-fbui] begin`至done形成1,387片段、12,222字符的帧流；最终summary见§2 |
| **14.358985–14.362402** | 父`WAIT pid=2 wait_ret=2 status=0 reaped=1 timeout=0 killed=0 elapsed_ms=6961`；`EXEC ok=1 pipe_ret=0 child_ret=0 exit=0 signal=0`；`DONE ... continuing_original_startup`；`T154VF: CHILD reaped=1 exec_ok=1 exit=0 signal=0` |
| **14.364902** | child已回收后才`MAP phase=after ... bytes=4710400 prot=read shared=1 ro_fd=1`（独立只读重映射） |
| **15.094388–15.115486** | after `HASH fnv1a64=c1e21f3be739d50d count=4608000 bytes=4608000 rows=1600 row_bytes=2880 stride=2944 padding_skipped=102400`；三样本；`PAD_AFTER fnv1a64=5125674880996325 ... valid=1`；`PAD_MATCH ok=1`；`DONE ok=1 reaped=1 hash=1 samples=1 pad_match=1 child_exec_ok=1 child_exit=0 continuing_original_startup` |
| 15.142967→17.890161 | 独立验证后原启动继续：`FRESH_MKFS_BEGIN target=userdata blocks=28847355 ...`→`DONE pid=3 status=0 exited=1 code=0 signal=0` @17.890161→`FRESH_MKFS_OK` @17.891379 |
| 17.892423 | `T61E: EXEC name=init pid=1`真实Android init继续 |
| **18.655981** | `T133: KERNEL_RETURN timeout_ms=12000`独立timer回程；主机确认自动到recovery，电量93 |

## 2. 完整 CRC 上行与105帧轨迹

- **验证完整，不是partial。** 私有ASCII **224,763 B**、SHA-256 `bfe8836375cc415e73afdbffb3af4c668589cde598116068c0e9bd0332e16e23`，无非ASCII/非法控制字符（LF除外），首尾均`T134 LOG_BEGIN/END 112132 c7b1b20c`。439条数据行全为合法小写偶hex：438×512加末行8字符，共224,264 hex→ **112,132 B**，SHA-256 `5d7c2e31c330089047cf9e4d685be26565cabea8d00823f1d119f64532e71dc3`，无NUL；`decoded-t154.bin`与display副本同哈希。独立从raw算`zlib.crc32`最终值`0x384e4df3`，取反得内核逐位反射约定 **`0xc7b1b20c`**，与开始/结束声明一致，`verified_full=true`。未发生T139–T144式坏hex/缺块；完整2,262条解码记录自0 s boot至18.655981 s timer。
- **帧流独立重放。** 在完整decoded中取子进程`[t147-fbui] begin`（7.401099 s）至最终`not-a-scanout-verification`（14.355738 s）间的1,387条`<12>` printk片段，仅按时间拼payload，得 **12,222字节/字符**，SHA-256 **`28511b0bad6b6c559f7d4699ee4eae6c7cc298cfce4d1558940383389d45da01`**，与归档`fbui-kmsg-reassembled.txt`逐字节一致。这个口径**不含**begin之前另3条`[fb] dynamic FIX/VAR accepted`、`[fb] output path...pwrite64 only`、`[input] disabled...`说明片段；它们证明配置/边界，不属帧计数/hash。此前1,390是含这3条的较宽口径，不能混用。
- 独立解析出恰 **105条`[frame] FRAME n mode=m name=... page_frame=p presented=n input=auto-only visible_bytes=4608000 stride=2944`**；`frame`和`presented`都严格连续1..105且两两唯一。STATUS 1–24与97–105共33条；COLOR BARS 25–48、MOTION GRID 49–72、HEARTBEAT 73–96各24条，最后回绕到mode0 STATUS的`page_frame=8`。summary前有105个`presented=1..105`，最后汇总再写`presented=105`，共106个token是“105帧+汇总”，不是106帧。
- 最终实际子报告：**`[t147-fbui] done status=OK stop=DEADLINE presented=105 input_events=0 final_mode=0 elapsed_ms=6948 not-a-scanout-verification`**。父观察子 `exit=0, signal=0, reaped=1, timeout=0, killed=0, elapsed_ms=6961`，说明有界程序在自身7 s deadline内正常退出而非被杀；其后父只读回读的`ok=1`是额外内存验证成功，不是面板输出确认。

## 3. 父进程只读回读与离线 golden：逐项对应

### 3.1 硬件读到什么

- 父验证器独立`openat("/dev/fb0", O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NOCTTY|O_NONBLOCK)`，核验字符设备major29/minor0与FIX/VAR几何，`mmap(..., PROT_READ, MAP_SHARED, fd,0)`；没有O_RDWR、PROT_WRITE、msync或写请求。before映射在色条后/fbui前，随后unmap/close；after只在子已成功exec并reaped后新开映射，不保留旧map，不与未回收child并发读。实际映射4,710,400 B含padding，哈希按行从`y*2944`取2880 B、跳过每行末尾64 B；共 `1600×2880=4,608,000` 可见B、`1600×64=102,400` padding B。**回读实际可见区FNV-1a64=`c1e21f3be739d50d`**；原生LE u32样本`first=0x0000e5ff`（像素0,0）、`mid=0x00061426`（360,800）、`last=0x00000000`（719,1599）。
- **padding不是payload。** before/after各对102,400 B padding计算FNV，同为十进制`5125674880996325`（hex `0x001235c62e8413e5`），`PAD_MATCH ok=1`。这支持fbui整个运行期前后行尾padding未被其pwrite修改；哈希相等是观测比较，不是假设padding初始为零或保证所有硬件永不改它。
- 完整CRC把实际父日志、三样本、hash/padding结果与timer/回退串成同一已验真机捕获；私有raw/备份/完整设备标识未公开。独立重算实物回读FNV不可由未归档的整幅映射字节再做，因归档的是只读探针输出而非raw fb dump；本报告重算的是离线golden、CRC与全部日志字段的一致性，不能把golden文件冒充真机原始dump。

### 3.2 离线 golden 与排除常量解释

- `E:\9a\work\t154-analysis\fbui-golden\REPORT.md`及`manifest.json`记录golden由**未修改的实际`fbui.c`**生成；离线主机程序调用真实`fbui_run/fbui_render`在假时钟下呈现同样的105帧并取**第105帧view：`frame_no=105, mode=0/STATUS, page_frame=8, input_enabled=0`**，另用直接render独立重画核对。像素只由整数`mode,page_frame,frame_no,input_enabled`决定，不读真实时钟/随机数；真实耗时只影响deadline前最后完成第几帧，不影响给定帧像素。
- 本报告独立重算离线文件：`frame105.raw` **4,608,000 B**，SHA-256 **`1ccb3fb9e3858fe9d3f7e458f36be1384bf39aa9c6dbeddfa121e83d7b6b18fe`**，按FNV-1a64（offset `14695981039346656037`、prime `1099511628211`）复算得 **`c1e21f3be739d50d`**；三样本LE32为`0x0000e5ff/0x00061426/0x00000000`。golden为XRGB8888 `0x00RRGGBB`、内存小端字节序B,G,R,00的紧密720×1600行，每行2880 B，不含设备padding；只有按设备stride去padding才能公平比较完整原始字节。
- **反证帧。** 离线第104帧`frame104.reference.raw`同4,608,000 B，SHA-256 `4054200670fa7ea83debe6b6d832175dfbb4f8c4869c0b4c24119827026dfa09`、FNV-1a64 **`ee7649c2db7968ad`**；本报告独立逐u32比较两帧有 **8,780个不同像素**（1,152,000中），差异包括STATUS的移动色块与`FRAME`数字字形。硬件最终回读hash等于105而非104，配合三样本与padding对照，排除“FRAME固定打印105但buffer其实静止常量/旧帧”的简单解释。
- **准确命中范围。** 硬件给了完整4,608,000 B可见区的FNV-1a64及三处抽样，离线golden全raw SHA-256/FNV及样本独立复算一致，padding before/after一致；不是把完整4.7 MB硬件映射当公开raw逐字节存档，也不是仅凭三个样本下结论。FNV非密码学哈希，理论上可有碰撞；这里结合完整初始/最终设计、连续轨迹、独立确定性golden与排除帧，构成强工程一致性证据，不宣称数学零碰撞或逐帧回读。

## 4. 回程、精确回滚与最终边界

- T154父验证在15.115486 s成功结束并继续原启动，约27 ms后fresh `make_f2fs`开始、status0，真实init exec记录于17.892423 s；独立timer **18.655981 s**自动返回recovery，ADB观察`mode=recovery, init.svc.recovery=running, battery=93`。不把用户态验证成功误写成内核/桌面拉超时。
- 回滚后手机与主机`adb pull`回读完整64 MiB均 **`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`**，与刷前备份逐字节相同；本报告独立比较rollback镜像与pre镜像相等。刷写后主机/设备回读为预测`e519…2379`；保护`recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606`前后不变，`/tmp/t154`候选/restore暂存清、marker已耗，最终recovery/battery93/baseline。T154任务完成且无残留；任何进一步试验仍须新身份/新marker/授权。
- **结论边界。** ① 这是真实硬件guarded-LKFB simplefb CPU路径上的最终RAM一致性验证：静态offline golden→真机有界CPU呈现105帧→父退出后只读读回→整可见区hash/样本/padding验证。比T150“仅信子报告”强，但不是物理面板scanout或外部可见性验收。② 没有硬件ACK、实际面板发射、vblank/撕裂、scanout时序或目视/摄像；父在子结束后只看到**最后驻留的RAM帧**，不证明前104帧曾逐帧出现在屏上，也不证明105帧驻留时长或肉眼可见。③ 不是Android GUI/SurfaceFlinger/vendor HWC修复，也不改原生v5/WDT的No-Go门禁；未刷原生候选、未布防watchdog。Android可操作桌面目标仍未完成，手机已归位基线。

| 证据等级 | 本轮可确认 | 不可升级为 |
|---|---|---|
| 完整CRC上行 | 0→18.655981 s真机日志完整、双端CRC匹配 | 物理显示可见 |
| kmsg轨迹 | 有界CPU进程报告105连续完成帧并正常退出 | 硬件逐帧ACK/扫描次数 |
| 离线golden/反证 | 第105帧与第104帧确定性不同，8,780像素差异，raw SHA/FNV可复算 | 真机raw dump或像素经硬件校准 |
| 父只读回读 | 子回收后真实fbdev RAM最终可见内容FNV/样本命中golden、padding前后不变 | 扫描出光、Android桌面、每帧持续驻留 |
| 启动/回退 | mkfs/init继续、timer自动回recovery、回滚逐字节基线 | 目标已完成或后续高风险路线获批 |
