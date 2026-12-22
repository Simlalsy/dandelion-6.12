# T145–T146 真机工程报告：受保护 LKFB 注册、真实 `/dev/fb0` 映射绘制回读成功；回读不等价于物理出画

**记录日期：** 2026-12-23（UTC+8）。**性质：** T145（20 s 预算）与 T146（同 `#145` 内核、全新 guest 的 5 s 短窗）两轮受控真机取证及只读离线复算；不是 Android 桌面、FBE 修复、HWC 替代或新的设备授权。**结论：** 历史只读审计找到的 guarded incoming-LKFB 路线没有被直接刷写，而是以最终 T142L v6 内核为底座**重新编译**，再与保留独立内核 timer 的新监督器/真实 fresh-data 路径集成。T145 真机证明带该内核仍能进入原启动流程、出现已知 Android HAL 崩溃并自动回程，但早段日志已被环形缓冲覆盖，不能由 T145 晚段证明 fb0 或绘制成功。T146 用同内核、新身份和新 guest 缩短窗口，获得**完整可校验的 168,072 B ASCII 上行、83,843 B 原始日志、双端一致 CRC `001ddfdb`**：真机 0.092277 s `LKFB: validated one-frame device supplied`，0.232382 s `fb0: simplefb registered!`；真实用户态以 fd11 打开 chr29:0，ioctl 得到 720×1600、32 bpp、stride2944、smem/mmap4,710,400 B，mmap 成功，写入8条色条共4,608,000 B并逐像素回读115,2000像素、零差异。原启动未被绘制阻塞，随后 `T146` 真实 `make_f2fs` 成功、独立 timer 在45.795372 s 自动回 recovery，回滚逐字节恢复基线。**这些只证明 framebuffer 内存真实可映射可写、CPU 绘制及回读正确；不证明物理面板/DSK 仍扫描该 RAM，不证明肉眼可见，更不是 Android SurfaceFlinger/HWC 桌面。** T146 从绘制完成到返回仅约4.3 s，无视觉见证。两轮新 marker 已消耗，手机已回基线 recovery、电量93。

## English abstract

T145 and T146 are two controlled hardware trials of a newly rebuilt `#145` kernel (`Image.gz` SHA-256 `a048e602…b3cb943`, 11,564,438 B) carrying a guarded incoming bootloader framebuffer descriptor and a bounded one-shot guest paint diagnostic. Old QEMU-only images were audited read-only and never flashed; the new kernel was compiled from the final v6 diagnostic base and integrated with the independent timer/fresh-data supervisor. T145 ran with a 20 s timer, returned automatically at 27.615013 s and was rolled back, but its ring had overwritten the early fb evidence; only late known OMX/HWC/vold failures remained. T146 reused the same kernel with a fresh DAND146 identity and short 5 s budget. Its complete ASCII uplink passes all integrity checks: 168,072 ASCII bytes, 328 data lines (327×512 plus one×262 hex characters), 83,843 decoded bytes, no odd/non-hex/missing chunk, and recomputed internal CRC `001ddfdb` matches both beacons. The boot log proves guarded registration on the real phone, and the real userland log proves `/dev/fb0` open, ioctl geometry, mmap, eight-bar paint and pixel readback with zero mismatches. The original startup then continued through real formatter success. Independent timer return, automatic recovery and exact baseline rollback were recorded for both rounds. The result is a verified framebuffer-memory foothold, not proof of physical scanout or human-visible output and not an Android desktop replacement. The first T146 host listener hit a USB enumeration/port-open race before creating a marker or sending GO; a second listener attached to the same still-waiting boot and completed the one durable marker/one GO transaction. T145 and T146 markers are both consumed.

## 1. 工程目标、证据等级与与 T144 的关系

- **T144 已确证的阻断没有被本次“修好”。** [T144 报告](70-t144-hardware-hwc-tombstone-and-constructor-root.md)的硬件回溯表明 vendor HWC 在静态构造链的 `DispDevice` 早初始化时因 MTK 显示管理器硬依赖而 abort；OMX 另有 `libminijail` seccomp 解析 fatal，vold 更晚。本轮不是禁用/修改该 vendor HWC，也不是用软件栈冒充 HWC；它验证另一条较小的 CPU framebuffer 路线能否先在真机取得可映射的显示内存基础。
- **历史只读审计，不刷旧镜像。** `t145-analysis/lkfb/t145-evidence.md` 记录：代理在独立内核树由最终 T142L v6 `cp -a`，将历史 T105 经 QEMU 验证的 guarded LKFB 思路重新移植/编译成 `#145`；旧 T96/T105 镜像只有离线合成环境验证、没有新监督器的独立自动 timer，**只作只读参考，不可直接刷手机**。交付的新 `t145-lkfb-Image.gz` 是硬件测试用 `#145` 内核载荷，不是旧候选，也不等于可直接刷写的 Android boot；本轮真机使用的是新编译内核与新建 T145/T146 boot 前缀。
- **内核增量与保留的安全边界。** 树由 T142 v6 复制，源码差异集中 `drivers/misc/bringup_fdt_override.c`、`drivers/video/fbdev/simplefb.c` 与相应配置；保留 T142L v6 探针、TEE、RAM COW、timer、supervisor 等。配置启用内建 `FB_SIMPLE=y`，关闭 `DRM_FBDEV_EMULATION=n`、`DRM_SIMPLEDRM=n`、`FRAMEBUFFER_CONSOLE=n`；没有重嵌旧 FDT 或启用原生 OVL/RDMA/DSI 物理点屏。具体源码/配置/符号、白名单与五类拒绝例证见私有离线证据；其 QEMU 结果只是允许上机的工程依据，**不是物理 scanout 证明**。
- **incoming guard 的严格性。** 只读解析实际 bootloader 传入 FDT 的 `mediatek,framebuffer`/保留内存、`no-map`、期望设备基址/大小及匹配的 board/panel/ATAG 帧率（6070或6089）；不匹配不发 `simple-framebuffer` 平台设备、不篡改保留区、不 fallback 到不明物理内存。保留的 `T47FDT` 日志也显示 bootloader FDT 与内嵌 mainline FDT 同时存在，不能把此成果误写成“已成功启用内嵌 mainline DRM/DSI 面板驱动”。QEMU 对正例与 no-tag/name/wrong-reg/no-nomap/wrong-board 负例记录 PASS；真机正证据是第5节实捕，单单 QEMU 不能证明实装屏/ bootloader 会提供该帧。
- **guest 诊断最小副作用。** 新静态监督器保留真实 init、fresh-data、T138 `/dev/null` 修复、独立内核 timer；在真实 child 的 `/dev/fb0` 出现后，最多一次有界绘制：校验字符设备、ioctl 几何、只映射可见窗口页对齐范围（≤64 MiB），只写每行可见像素不写 stride padding/尾部，写后同窗口回读统计差异，无论失败或成功均继续原启动，不 exit/reboot/改 timer/改策略/不写寄存器。主机单元4920检查是离线测试，历史 T105 QEMU不能替代本报告 T146 的真机输出。

## 2. 新编译内核、两轮 guest 与实测镜像对象

下列为只读重算的哈希/大小（原始 `.img`、ELF、ramdisk 均不提交）：

| 私有产物或实捕镜像 | 字节数 | SHA-256 / 说明 |
|---|---:|---|
| T145 guarded-LKFB 内核 `t145-lkfb-Image.gz`（T146复用） | 11,564,438 | `a048e6027ebb941f7f890669ce4d36d1e47b526eb3309d4e8d8ec7b37b3cb943`；实捕 banner `#145 SMP PREEMPT Wed Dec 23 01:19:01 CST 2026` |
| 解压内核 Image / T145 guest ELF / T146 guest ELF | 32,182,280 / 90,056 / 90,024 | 内核 `90aafea7…1ae9ca`；T145 `f4ea15ab…e19aed`；T146 `06d57151…f38b`（HANDOFF/构建清单，不发布二进制） |
| T145可刷短候选 boot | 11,732,992 | `d35afff1f62f71a6df3453ddc8f5502b9b151a6eae3770d9fbb5e40fd068a9d6`；5,729×2048 B |
| T146新短候选 boot | 11,732,992 | `c96ebf39a96f00e7adc5d4e5f1b99f3b49a6e3f3f9c80826e00d8f3e55de6d0e`；5,729×2048 B |
| T145写后回读 `post-write-t145-readback.img` | 67,108,864 | `f5a736753062b71b5eb068f91ede7fd7d6129bd5930e8126b5ff6e968a8f9358`，等于预测；前缀=T145候选、尾55,375,872 B=原备份 |
| T146写后回读 `post-write-t146-readback.img` | 67,108,864 | `043e55671c164e8f69b5170c5c570acd2aa5ccb39df731c15e845a3e53352010`，等于预测；前缀=T146候选、尾55,375,872 B=原备份 |

- 两轮写前备份与回滚基线相同：`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`（`#118`原boot）。打包清单的 `hardware_tested:false` 是上机前标记；实际执行身份以真机最后加载的 guest/上行及独立记录为准。T146新ELF含 `DAND146SIGKEY`/`T146FB` 诊断，旧 `T145FB`/身份不命中；实际完整日志只出现 `T146FB:`14行、无 `T145FB:`，同时保留同一个 `#145` 内核。HANDOFF离线交付表中的早期“未触机/Timer”状态是交付当时记录，最终真机结果由 T145/T146 后续硬件记录覆盖。
- 两轮不是持久安装：只写 boot 分区前缀11,732,992 B，其余55,375,872 B不动；恢复后实际回滚镜像与备份逐字节相等，新 COW `/data` 是瞬态。保护分区 `recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606` 记录未变。

## 3. T145（20秒）：内核真机可启动、可自动回程，但早期 fb 证据被环覆盖

- **身份与单次运行。** T145用新 `DAND145SIGKEY`/gadget `/usb_gadget/t145`与新一次性 marker；主机配对 stdout `T145: accepted; consumed.`、退出0；记录说明主机辅助跟踪的环境变量命名笔误不影响真实协议/新 marker。单次重启本地2026-12-23 01:26:55.674，写后实际回读等于预测 `f5a73675…9358`、前缀精确为新T145候选。T145真机预算记录20,000 ms；辅助 trace 的细小命名/清单默认值不代替硬件实际 `timeout_ms=20000`。
- **主要贡献是安全性/兼容性证据，不是 fb 成功日志。** 带 guarded LKFB 的 `#145` 内核+T145 guest真实上机，原启动继续到已知 Android 异常：晚段可读 OMX pid208@22.919144 s、HWC pid118@23.904358 s、vold@24.149312 s→`reboot,vold-failed`@24.160876 s；随后 T133 独立计时器记录 `KERNEL_RETURN timeout_ms=20000` @27.615013 s。ADB证实自动回recovery，回滚记录 exact、保护未变、暂存清除；实际 `rollback-readback.img` 与写前备份逐字节相同。这证明新增 LKFB/一次性绘制集成没有阻止启动和自动回程，也没有消除T144的Android vendor首因；晚段崩溃不能当作新首因。
- **为何不能由 T145 证明 LKFB 注册/绘制。** T145的ASCII捕获392,994 B、SHA `28398828…d3ead8`，声明原始196,595 B但仅解出196,084 B、缺511 B，`integrity_verified=false`，hex/码流也不满足独立完整验证；诊断环形缓冲已截掉开头，文本约从13.05 s起。T145早于该时刻的 `LKFB validated`、simplefb注册、`T145FB`几何/mmap/PAINT证据已被后续大量Android日志覆盖，**不可恢复地不在该完整性的T145快照里，不能推断它们没发生，也不能由晚段反推它们成功**。因此需同内核、更早收束的独立下一轮；不把T145的partial当fb0证据。

## 4. T146授权/身份与握手透明记录：首次仅端口Open失败，二次附着同一boot成功

- T146为短窗新轮：`DAND146SIGKEY`、T146独立gadget、新的 `t146-host` 一次性marker；guest为新构建T146 ELF/ramdisk（含 `T146FB`，不是把T145输出改名）。单次重启本地 **01:31:06.232760**，`reboot-trigger.json`记 `single_reboot=true`、实际镜像哈希=T146候选 `c96e…6d0e`、预测写后整分区 `043e…2010`。未发生第二次重启。
- **首次监听器的竞态透明记录。** 第一进程（本地约01:31:05.534启动，01:31:19解析到COM24）过早遇到Windows枚举USB复合口但串口尚不能打开，异常发生在 `Open`，stdout原文 `T146: stopped without confirmation. Do not retry.`。该失败发生在任何协议确认之前：**没有写该轮marker、没有发送 T146 GO、没有进入ADB/刷写或第二阶段**；`reboot-trigger.json`记触发时 `marker_existed_before=false`。首进程停止后未复用/补发其确认。
- **第二次是同一boot的附着，不是重放或第二次试验。** 主代理确认手机仍是刚启动的同一gadget仍在等待READY、首监听未耗marker/GO，随后由新的第二监听器重新枚举/打开同一COM24。该次只建立一份持久marker、只发一次GO、只收一次匹配ACCEPT并取得完整上行；stdout `T146: accepted; consumed.`。不把首次失败说成握手成功，也不把第二次说成重复启动或重放；两个独立stdout/跟踪文件保留供审计。以下为第二监听器自跟踪UTC换算本地（UTC+8）的时间线：

| 本地2026-12-23时间（UTC+8） | 事件 | 结果 |
|---|---|---|
| 01:31:06.233 | 本轮唯一单次重启触发 | 首次监听从约01:31:05.534等待；此boot后marker尚不存在 |
| 01:31:19.126–.169 | 首次尝试解析COM24后Open异常 | stdout stopped without confirmation；无marker/GO；旧进程退出 |
| 01:31:52.919 / 53.121 | 第二监听器启动；打开同一COM24 | 正常继续协议，不是第二次重启 |
| 01:31:53.141 / .412 | 收到有效READY挑战；同一身份复核 | 各一次 |
| 01:31:53.427 / .436 | `marker_committed`；`go_sent_once` | marker UTC 17:31:53.427，持久提交先于唯一GO |
| 01:31:53.465 | `accept_valid` | 一次匹配接受；stdout accepted; consumed. |
| 01:31:58.604 / .605 | `uplink_capture bytes=168072 complete=True elapsed_ms=5130`；读到结束 | 该次完整性由第5节独立CRC确认，不仅凭complete标志 |

- **消耗与隐私。** T145、T146 marker均已耗、各自保留为私有1 B消费记录，内容/哈希/nonce/完整私有跟踪不公开，永不复用；下一次必须新身份（如DAND147或更高）。T146完整可信上行仅逐字节验证该次日志，不追认首监听曾成功。`host-trace.log` SHA-256 `821035c7…094257`、重试跟踪 `host-trace-retry-usb-race.log` 为私有审计；正常重试触发在01:31:53.427持久写marker，约在首次失败后34秒、reboot后约47秒。

## 5. T146完整上行：长度、字符、双端CRC全部独立通过

| 检查项 | 从私有原始Beacon/ASCII独立复算 |
|---|---|
| 原始ASCII捕获 | **168,072 B**，纯ASCII/合法字符＋LF，SHA-256 `5125aaa7ae599ed18729db371ba36bb62a4166f097d04336ddced08c6370617b`；330个非空记录＝首尾2＋328数据行 |
| 帧界 | `T134 LOG_BEGIN 83843 001ddfdb`；`T134 LOG_END 83843 001ddfdb`；继承的T134标签，不改变T146轮次 |
| hex数据 | **328行**：327×512字符＋1×262字符＝**167,686 hex字符**；全部小写合法hex、无奇数行/非hex/257类畸形；无丢行或推断补字符 |
| 解码与内容哈希 | `bytes.fromhex`全量成功：**83,843 B**，恰等双端声明。实际 `decoded-t146-partial.bin`及 `t146l-full-decoded.bin`均与该解码逐字节相等，SHA-256 `c330f0ca37f98926f990a1d6560eeb8b4190e9358f8556f771ecc4e9cabfa821`；历史文件名中的partial只是保留旧名，本轮内容完整。raw无NUL，解码为1,001条带LF日志行，首行从boot0开始，末行为timer返回 |
| CRC独立验证 | Python `zlib.crc32(raw)`标准最终值 `0xffe22024`；按内核raw-register约定取 `zlib.crc32(raw)^0xffffffff = 0x001ddfdb`，等于BEGIN/END两端声明。`capture-integrity.json` `verified_full=true`、`odd_or_nonhex_lines=0`，独立复算吻合 |

因此 T146 是**长度、字符集、块边界、CRC与解码摘要均可复现的完整诊断快照**，为下面 fb0/绘制/paint/mkfs/timer结论提供可靠原文。边界仍是：它是该轮内核诊断环在5秒窗的快照/所选关键日志是其中实际行，不是手机全部分区内容、不是未来发生过的证明，也不把 T145 partial 或缺行的其它轮变成完整帧。原始ASCII/二进制日志全文不上Git，只摘必要脱敏事件与摘要。

## 6. T146真机原始事实：guarded LKFB注册 → 用户态映射绘制 → 原启动继续 → 自动回程

以下均取自已验证解码日志；不是QEMU合成/历史T105记录，不篡改时间/数值。

### 6.1 `#145`真实内核、bootloader FDT保留与 guarded fb0 注册

```text
<5>[    0.000000] Linux version 6.12.97-gf9211ef4472f-dirty (root@Simlalsy) (Ubuntu clang version 18.1.3 (1ubuntu1), Ubuntu LLD 18.1.3) #145 SMP PREEMPT Wed Dec 23 01:19:01 CST 2026
<6>[    0.000000] T47FDT: keep 284225-byte bootloader FDT at 0x0000000047880000 for early scan and reservations; unflatten embedded 32678-byte mainline FDT at 0x0000000041249560
<6>[    0.092277] LKFB: validated one-frame device supplied
<6>[    0.232382] simple-framebuffer simple-framebuffer: fb0: simplefb registered!
```

- 真机在0.092277 s明确通过incoming单帧校验，随后simple-framebuffer平台设备/驱动注册`fb0`（0.232382 s）。这是本轮新硬件成果：实际硬件提供的FDT/保留帧满足保护条件，不是仅编译出符号或合成QEMU返回PASS。T47FDT并非用内嵌旧FDT替代incoming；没有新启用/点亮mainline原生DRM/DSI，也没有证明其他面板的同名路线/物理扫描。
- 备份的framebuffer内存是bootloader给定、内核保留的一帧区域；`simplefb`只注册fbdev访问。它不提供DRM/KMS原子模式、vblank、GPU或Android HWC ABI；不改变T144 vendor HWC硬依赖MTK显示管理器的失败路径。

### 6.2 T119与T146真实用户态 `/dev/fb0` 几何、mmap、一次性绘制及逐像素回读

T146内核在0.232s已注册fb0后继续原supervisor/COW准备；完整日志显示T119 `5.424183` READY（snapshots8、userdata_ram8/1024MiB等），到受控窗口才由真实静态用户态guest打开实际存在的设备节点，不靠硬编码物理地址/自造节点。计时器在40.724822 s记录 `arm_ret=0 budget_ms=5000`；随后14条 `T146FB:` 原始记录全部成功，无`HWC`替代伪称：

```text
<13>[   40.727597] T146FB: BEGIN once=1 path=/dev/fb0
<13>[   40.728221] T146FB: fb_open ret=11
<13>[   40.728687] T146FB: NODE statx_ret=0 chr=1 major=29 minor=0
<13>[   40.729421] T146FB: FIX_IOCTL_ret=0
<13>[   40.729886] T146FB: VAR_IOCTL_ret=0
<13>[   40.730349] T146FB: GEOM_FIX type=0 visual=2 line=2944 smem=4710400 mmio=0
<13>[   40.731238] T146FB: GEOM_VAR x=720 y=1600 vx=720 vy=1600 xo=0 yo=0 bpp=32
<13>[   40.732135] T146FB: GEOM_BITS r=8@16 g=8@8 b=8@0 a=8@24
<13>[   40.732819] T146FB: GEOM_CHECK ok=1 visible_bytes=4608000 map_bytes=4710400
<13>[   40.733806] T146FB: MMAP ret=548108238848 len=4710400 offset=0 prot=rw shared=1
<13>[   41.513355] T146FB: PAINT_OK bars=8 bpp=32 stride=2944 w=720 h=1600 pixels=1152000 bytes_written=4608000 mismatches=0
<13>[   41.514811] T146FB: MUNMAP_ret=0
<13>[   41.515240] T146FB: fb_close_ret=0
<13>[   41.515698] T146FB: DONE continuing_original_startup
```

- **真实用户态对象。** `open`返回有效fd11（fd号非设备号）；`statx`确认实际注册的是字符设备、主29次0；`FIX/VAR` ioctl都返回0。固定屏幕信息 `type=0 visual=2 line=2944 smem_len=4710400 mmio=0`；可变几何720×1600、virtual同720×1600、offsets0、bpp32；位域红`8@16`绿`8@8`蓝`8@0`透明`8@24`，即A8R8G8B8/XRGB8888布局。不是由于00的硬件反馈推测这些值，而是真实ioctl返回后由guest记录。`GEOM_CHECK ok=1`同时核对类型/位域/容量/visible窗口符合上限。
- **映射范围与写入账本。** mmap为真正成功返回（保护RW、共享映射、offset0），请求长度=可见行窗口页取整后的4,710,400 B；它等于stride2944×1600行，其中每行可见像素2880 B（720×4），padding64 B共102,400 B不写。8条等分竖向色条覆盖720×1600=**1,152,000**个可见像素，每像素4 B，写`bytes_written=4,608,000`。写后按同位域逐像素读取回较，`mismatches=0`；随后munmap与close均返回0。`visible_bytes=4,608,000`与`map_bytes=4,710,400`是不同口径，前者是像素字节数，后者含行padding/映射长度，两者与硬件几何自洽，不能混写成写了4710400个可见像素。
- **一次且有界、无重试/无退出。** `BEGIN once=1`对应用户态的一次性尝试；绘制主体使用有界范围与内核实际报告的几何/位域，不写padding/尾部，不写/调显示寄存器。DONE后继续原启动而非改`timeout`、 reboot或改变返回策略。这里成功证明CPU能通过真实fb设备映射写RAM并正确读回自己的色条，且没有阻断原有supervisor/fresh-data。

### 6.3 绘制非阻断：真实 make_f2fs 成功、独立timer自动回程、实际回滚

```text
<13>[   41.518098] T138: DEVSTAT null=/dev/null chmod=0 stat=0 mode=020666 uid=0 gid=0 rdev=1:3 ok=1
<13>[   41.541214] T146: FRESH_MKFS_BEGIN target=userdata blocks=28847355 flags=-f -g android -O project_quota,extra_attr
<13>[   44.327879] T146: FRESH_MKFS_DONE pid=2 wait_ret=2 status=0 exited=1 code=0 signal=0
<13>[   44.329102] T146: FRESH_MKFS_OK starting_real_android_init_after_success
<0>[   45.795372] T133: KERNEL_RETURN timeout_ms=5000
```

- 紧随fb诊断DONE，T138私有`/dev`五路DEVSTAT仍在（null/random/urandom/kmsg/ptmx均`020666 root:root ok=1`）；真实用户态fork/exec `make_f2fs`于41.541214 s开始，44.327879 s得到正常退出status0/`exited=1 code=0 signal=0`，用时2.786665 s，44.329102 s继续真实Android init。证明新fb绘制路径没有破坏fresh-data或原启动条件，亦不是仅把测试进程替代整个系统。
- T146 arm到return约5.07055 s（名义5000 ms窗口加延迟）；首行boot0到最后timer行全部在完整快照内。主机重试跟踪收尾UTC17:31:58.604444（本地01:31:58.604），`elapsed_ms=5130`，随后主代理以ADB确认设备自动回原厂recovery、电量93。独立内核timer而非用户态成功/失败决定归位。
- 主代理实际恢复后，`rollback-readback.img`整67,108,864 B与写前备份逐字节相等（不是只同摘要），记录 `exact_original_backup=true`、`readback_bytes=67108864`、`staging_removed=true`、受保护recovery/vbmeta未变、T146 marker保留已耗、`device_after=recovery; battery93; boot baseline a5b482…07cc2`。T145的恢复回读本次也独立核对为同一逐字节基线。不是靠CP重启清除；回滚是内核自动回recovery之后另行记录的恢复。

## 7. 严格结果、不可夸大边界与后续

| 主张 | 支持证据 | 结论/边界 |
|---|---|---|
| 历史旧镜像被直接刷写或旧QEMU结果当T146真机 | 新编内核a048…、新T145/T146候选、实机banner#145/新身份/T146FB日志 | **没有**；旧镜像只读审计不可刷，新内核重新编译集成timer-protected guest；QEMU仅离线背景 |
| guarded incoming-LKFB确在本真机通过并注册fb0 | T146完整CRC日志0.092277/0.232382与新候选/guest匹配 | **成立**：真机有效bootloader帧经校验并实际注册；不证明所有屏/机型或物理正在显示 |
| 真实用户态能open/ioctl/mmap并CPU写读framebuffer RAM | T146完整日志14行、PAINT_OK像素1,152,000/4,608,000B/mismatches0 | **成立**：真实硬件映射可写、回读结果正确并正常unmap；不是仅QEMU/硬编码物理内存。只证明内存路径，不证明scanout |
| 绘制后原启动继续且自动安全归位/回滚 | 后随mkfs status0、timer5000实返、ADB recovery battery93、回读逐字节baseline | **成立**：绘制无阻断，独立timer保护实际生效；T14520s与T1465s两轮均自动回程并恢复 |
| 物理面板正在扫描、色条肉眼可见或Android桌面 | mmap逐像素CPU回读仅内存；窗口约4.3s无现场目视；HWC故障未修 | **未证/不成立**：需独立scanout/肉眼或只读DISP/DSI出帧证据；simplefb不是HWC/DRM桌面，不能宣布到达可操作Android桌面 |
| T146首次监听成功或重放已耗GO | 首trace Open异常/stdout stopped without confirmation/无marker；第二监听同boot一份marker一次GO accepted/complete CRC | 首次**失败未消费**；二次附着同一boot一次成功，不是二次重启/重发确认；透明保留两记录 |
| 原始上行都可作为完整硬件日志 | T146 CRC001ddfdb/83843B/full decode PASS；T145仅partial196084B缺511B且早段被ring覆盖 | T146**完整可验**；T145只晚段可读，不能作fb证据或阴性推断 |

- **下一步优先级一：物理可见性独立验证。** 当前只证明了“CPU写入真实framebuffer RAM并读回”，不是“显示控制器/面板正在持续扫描输出”。后续需新授权、新身份、新marker的受控试验：可适当更长但仍有界的窗口，由现场人员明确目视是否出现色条，或加入只读DISP/DSI扫描状态/出帧计数等独立侧证据；若无可观察scanout就终止该线，不能把mmap/paint计数字样当成肉眼成功。也不凭本报告声称已到桌面渲染、触摸/系统UI或日常手机可用。
- **架构边界。** `simplefb`是内核给CPU的直接framebuffer，不是SurfaceFlinger的HWC替代，不提供现代Android所需的GPU/EGL/DRM/KMS完整栈；T145真机在带LKFB时仍出现OMX/HWC/vold已知崩溃，T144定位的 vendor HWC 根因未修。T146短窗刻意在Android UI前返回，不能写成“Android启动成功并使用fb0”。即便scanout被独立确认，可探索的是轻量CPU framebuffer诊断/UI支线；Android桌面仍需替代软件图形/HWC或原生显示bring-up，属后续大工程，不在本轮完成声明内。
- **边界与资源纪律。** 未验证物理持久性、sleep/resume、cache一致性、并发访问、完整Android生产启动，也未证其他面板/帧率/内存；只对当前匹配的真实incoming帧和本轮硬件值成立。不得把软fb内存测试扩大为所有平台无风险。T145/T146新marker均消耗，下一轮必须新身份/新独占marker、重新授权、保持只读origin、备份/回读/回滚、独立timer；本报告与过去授权不构成未来长期授权。原始负载、十六进制、镜像、ELF、ramdisk、marker/跟踪秘密均未提交。

**最终状态：** T146完整可验硬件证据将进展推进到“guarded incoming-LKFB真机fb0注册 + 真实用户态mmap写入/逐像素回读成功 + 不影响fresh-data/自动回程”；不是物理scanout或Android桌面的证明。手机由主代理核验回到基线recovery、电量93，boot精确恢复`a5b482…07cc2`，两轮marker已耗；下一步用新的受控实验独立验证可见输出，并在Android图形栈难点与轻量fb路线间保持证据边界。
