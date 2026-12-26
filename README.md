# dandelion-6.12

**Linux 6.12 on the Redmi 9A — from first kernel boots to an Android 13 lab desktop and a provisional overnight stabilization candidate.**

![Linux 6.12.97 · provisional #152 candidate](https://img.shields.io/badge/Linux-6.12.97-provisional%20%23152%20candidate-eab308?style=flat-square&logo=linux&logoColor=white)
![Android 13 · Redroid ARM64](https://img.shields.io/badge/Android%2013-Redroid%20ARM64-166534?style=flat-square&logo=android&logoColor=white)
![Status · provisional lab candidate](https://img.shields.io/badge/status-provisional%20lab%20candidate-eab308?style=flat-square)
![Scope · lab bring-up](https://img.shields.io/badge/scope-laboratory%20bring--up-475569?style=flat-square)

> [!WARNING]
> **Current status, 2026-12-25: provisional laboratory candidate — not final daily-ready firmware and not a custom ROM.** The latest evidence pairs the temporary **#152 diagnostic kernel**, which negotiates a lower **DDR MMC mode**, with the **t195 guarded-touch lab rootfs**. **The physical LCD remains black. All newly published overnight captures are software VNC readbacks, not photographs or output from the physical panel.** No Internet connectivity is available. #152 is a diagnostic stabilization candidate with strong positive evidence, not a proven durable fix; it has not been promoted to production.

**Retained T169 milestone (2026-12-24): Android 13 on the framebuffer path.** These earlier captures are kept as history. They document Redroid rendering and framebuffer/touch verification, not native physical-panel scanout; later software VNC corrections and the provisional candidate supersede the old homepage status.

| T169 desktop | T169 Gallery after injected touch | T169 kernel version |
|:---:|:---:|:---:|
| <img src="docs/assets/t169/redmi9a-desktop.png" width="240" alt="Archived T169 Android 13 Launcher capture"> | <img src="docs/assets/t169/redmi9a-gallery-after-touch.png" width="240" alt="Archived T169 Gallery Albums after RFB touch"> | <img src="docs/assets/t169/redmi9a-kernel-version.png" width="240" alt="Archived T169 Android Settings showing Linux 6.12.97 #150"> |

[Overview](#english) · [简体中文](#中文) · [Latest progress](#latest-progress) · [Documentation map](#documentation-map) · [Offline checks](#reproduce-the-checks-offline) · [Safety](docs/15-flash-safety.md)

## English

**dandelion-6.12** is an evidence-first bring-up record for Linux 6.12 on the Redmi 9A (`dandelion`, MediaTek MT6762G/MT6765, ARM64). It preserves earlier kernel/init/display/storage/TEE work and the T169 Android 13 Redroid lab desktop milestone, while adding the overnight stabilization, crash, keyboard and software-VNC findings. Hardware observations, QEMU controls, offline builds, superseded reports and open HOLD items are kept separate.

### Latest progress

**2026-12-25 · T195/T196 — provisional guarded-touch candidate on diagnostic #152.** The current candidate is the static #152 diagnostic boot (`ebcfc0e8…8d37`, 67,108,864 bytes) plus t195 rootfs gzip (`4c267e24…43fa`, 775,787,937 bytes; raw `b5f1e430…9bc6f9`, 3,444,244,480 bytes). On-device logs prove #152 ran: `6.12.97-gf9211ef4472f-dirty #152 SMP PREEMPT Fri Dec 25 01:22:15 CST 2026` with `mmc0: new DDR MMC card at address 0001`. Its actual embedded FDT caps `mmc0` at 52 MHz instead of 200 MHz and removes HS200; added mtk-sd logging is error-only.

- **Six consecutive healthy t195 boot observations, with strict scope.** `/dev/input/event0` appeared as character device **13,64, root:input, mode 0660** at every observed t020/t045/t105; reported storage/T188/EXT4/init/recovery/fatal counters were zero in those windows. The **fifth run completed at ~1055 s (17m35s)** with pure-pointer WebView focus and the full AOSP keyboard appearing automatically. Its full logcat confirmed the healthy guard marker, `redroid vinput`, already-seeded keyboard, Bluetooth ON, zero listed fatal signals, VNC normalization 217 times and zero RfbServer EGLImage errors. The sixth was only a short healthy check: ~132 s at the 06:55:13 snapshot. The **frozen t196 v4 package cutoff is 06:39:02**, when the fifth was still in progress at ≥287 s; the package predates its completion and the sixth observation. Only the guard's healthy exit ran. Its missing-node chown/move/mknod repair was **never triggered or hardware-verified**, and the healthy sequence is empirical/timing evidence, not causal proof or long-term durability.
- **Software display and input are real, scoped progress; physical LCD is still black.** The corrected T172 shim normalized Redroid gralloc handles and live VNC pixels reached clients. Across cited full logs, normalization was recorded 107 times (t192 first trial), 213 (t185 second boot) and 217 (t195 fifth), with zero `RfbServer: error creating EGLImage` in those logs. On t185 fresh userdata automatically showed the keyboard without a manual toggle; eleven pointer-key taps visibly entered `example.com`, and submit produced `Webpage not available / net::ERR_INTERNET_DISCONNECTED`. The four new PNGs under `docs/assets/t195/` are software VNC captures only. Native display t182 remains **HOLD** (QEMU/offline review only), requiring rail/DSI measurements; no physical-panel bring-up is claimed.
- **Storage, Bluetooth, network and RTC boundaries.** Five clean #152 diagnostic cold boots total at least **4922 s (82m02s)** without recorded storage errors; adding the separate t184-rootfs DDR trial's ≥1206 s gives **6128 s (102m08s)** across six DDR boots. Original HS200 still showed intermittent EIO yet sometimes succeeded for ≥1255 s, so DDR is a strong candidate, not proven repair. The Bluetooth CFI workaround was followed by observed **ON** state and zero targeted HAL/CFI abort counts in the cited runs; pairing and audio are not claimed. The original `ipconfigstore` fatal crash was removed in t192/t195, but generated Ethernet configuration is invalid and ignored: **no Internet**. Earlier #151 hardware runs recorded RTC `rtc0`/`mt6397` registration and absence of prior wakealarm errors; #152 has no independent RTC-specific retest, and suspend/wake is unverified.
- **Not final daily-ready.** t192 had an intermittent uinputd startup race with input failure despite clean storage; t195's added init work is a provisional mitigation. A full rewrite to t192/t185/t183 or original delivery discards different layers and settings; boot-only rollback to original production keeps t195 userdata and vendor/guard changes. No custom ROM, flashable ZIP or final firmware release is published.

**Read the full evidence:** [overnight T195/T196 report and status matrix](docs/82-t195-overnight-daily-candidate.md) · [curated authored sources/reports](tools/overnight/README.md) · [four software-VNC captures and SHA-256 index](docs/assets/t195/SHA256SUMS)

**Archived T169 milestone (2026-12-24).** Linux `6.12.97` `#150` booted Android 13 Redroid ARM64 to `sys.boot_completed=1`; Android Settings reported `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`. Real SurfaceFlinger frames reached the inherited framebuffer through `screencap | cap2fb`; desktop/Gallery fbdev readbacks matched their published PNGs byte-for-byte, and an RFB touch through `redroid vinput` opened Gallery. That report's black VNC and Bluetooth crash-loop statements describe the pre-fix stack and are retained in [the T169 report](docs/81-t169-android13-redroid-desktop.md) and [T169 sources](tools/t169/), not the current overnight status.

### Current boundaries at a glance

| Area | Verified in scoped runs | Not established / limitation |
|---|---|---|
| **Kernel/storage** | #152+DDR and t195; long clean diagnostic runs and zero recorded storage faults in observed candidates. | Not a proven repair; non-randomized, light workload vs HS200; no final production promotion. |
| **Input/keyboard** | Pointer opens WebView, t185 fresh automatic keyboard and example typing; t195 healthy guard logged on trials 1 and 5. | t195 restore branch unexercised; t192 second-boot input failed; not every boot/action is guaranteed. |
| **Display** | Android compositor → normalized CPU/VNC path → live software frames; t185/t192/t195 captures. | Physical LCD still black, DSI/DRM native bring-up absent, t182 HOLD. No screenshot is from the physical panel. |
| **Bluetooth/networking** | BT ON with zero targeted HAL/CFI abort counts; ipconfigstore crash removed. | No pairing/audio claims; invalid Ethernet config ignored, no valid IPv4/route/DNS/DHCP/Internet, no account/cloud proof. |
| **Recovery/RTC** | Hardened T172 RECOVER and init-exit returns; earlier #151 RTC registration. | Production has no native lab watchdog; #152 RTC not separately retested; alarm delivery/suspend/wake unverified. |

### Milestones at a glance

| Round | Result | Details |
|---|---|---|
| **T195/T196 · December 25** | **Provisional t195 guard + #152 DDR diagnostic; sixth short healthy observation, fifth completed ~1055 s.** | [Overnight report](docs/82-t195-overnight-daily-candidate.md) · [curated sources](tools/overnight/README.md) · [VNC captures](docs/assets/t195/SHA256SUMS) |
| **T172–T192 · December 24–25** | Software VNC correction, BT HAL ON, RTC registration, fresh keyboard, ipconfigstore crash fix, and the discovered intermittent touch-node race. | [Overnight evidence](docs/82-t195-overnight-daily-candidate.md#the-overnight-sequence-and-what-each-step-ruled-out) |
| **T169 · December 24** | **Retained milestone: Android 13 desktop, framebuffer display and touch input on #150.** | [T169 report](docs/81-t169-android13-redroid-desktop.md) · [T169 tools](tools/t169/) · [T169 screenshots](docs/assets/t169/SHA256SUMS) |
| **T160 · December 23 / T161 QEMU** | Earlier diagnostic framebuffer screen; QEMU control sharing DMA-BUFs with all pixels matching. | [Historical notes](HISTORY.md) · [display research](docs/) |
| **Earlier rounds** | Kernel, FDT, PMIC, storage, init, SELinux, binder and TEE experiments, including negative results. | [Full archive notes](HISTORY.md) · [round reports](docs/) |

<a name="milestones"></a>
### Documentation map

| I want to… | Start with… |
|---|---|
| Read current overnight status and limits | [T195/T196 report](docs/82-t195-overnight-daily-candidate.md) · [software-VNC captures](docs/assets/t195/SHA256SUMS) |
| Review the overnight sources | [curated map and editing ledger](tools/overnight/README.md) · [t195 guard](tools/overnight/touch-guard/patched/t195-touch-repair.sh) · [t192 builder](tools/overnight/crash-keyboard/build-candidate.sh) · [t185 keyboard helper](tools/overnight/keyboard-default/patched/t185-ime-default.sh) · [t188 MMC diff](tools/overnight/mmc-diag/artifacts/t188-mmc-diag.patch) |
| Study T172/T170 software and kernel work | [display shim](tools/overnight/display-runtime/src/vnc_ahb_shim.c) · [hardened init](tools/overnight/init-harden/README.md) · [BT HAL report](tools/overnight/bt-hal/REPORT.md) · [RTC patch](tools/overnight/rtc-kernel/rtc-mt6357-bind.patch) · [rejected-network analysis](tools/overnight/network-analysis.md) |
| See the retained T169 milestone | [T169 report](docs/81-t169-android13-redroid-desktop.md) · [loader/rootfs/host tools](tools/t169/) · [kernel delta and configs](kernel/t169/README.md) · [screenshot SHA-256 list](docs/assets/t169/SHA256SUMS) |
| Browse earlier investigations or risks | [Historical notes](HISTORY.md) · [all reports](docs/) · [patches](patches/) · [scripts](scripts/) · [safety record](docs/15-flash-safety.md) · [Contributing](CONTRIBUTING.md) |

### Reproduce the checks offline

The T169 checks below need no phone and remain available. Curated overnight files are archival text/source: there is no portable overnight build kit, no raw image is published, and no live-hardware instruction is provided here. See [the overnight map](tools/overnight/README.md) for recorded identities, excluded binaries and the limits of the static publication checks.

```sh
# T169 host bridge smoke test over a POSIX pty
python3 tools/t169/host/test_posix_bridge.py

# T169 loader rebuild; requires Clang/LLD and ARM64 UAPI headers
bash tools/t169/loader/build.sh

# T169 cap2fb native build and host tests; requires the documented NDK
bash tools/t169/cap2fb/build.sh
```

Expected T169 identities and toolchains are in [tools/t169/README.md](tools/t169/README.md). A passing mock/offline check proves only what it covers; it is not an Android boot, a physical-panel result or a validated candidate for a personal device. Keep `out/`, raw logs, images, credentials and personal data out of Git. Read [Contributing](CONTRIBUTING.md) before opening a pull request.

### Repository layout

`docs/` round reports; `docs/82-…md` current overnight synthesis · `tools/overnight/` curated overnight text/source/report archive · `docs/assets/t195/` software-VNC proofs · `tools/t169/`, `kernel/t169/` retained T169 milestone · `patches/`, `scripts/`, `refs/`, `notes/`, `HISTORY.md` earlier experiments · `CONTRIBUTING.md` rules.

---

## 中文

**dandelion-6.12** 是 Redmi 9A（`dandelion`，MediaTek MT6762G/MT6765，ARM64）上 Linux 6.12 的实机 bring-up 证据记录。它保留了早期内核、init、显示、存储、TEE 工作与 T169 Android 13 Redroid 实验桌面里程碑，并新增隔夜关于储存稳定化、致命崩溃、自动键盘和软件 VNC 的结果。实机观察、QEMU 对照、离线构建、已过时的原始报告与仍未解决的 HOLD 项目始终分开表述。

### 最新进展

**2026-12-25 · T195/T196 — #152 诊断内核上的临时触摸守卫候选。** 当前候选为静态 `#152` 诊断 boot（`ebcfc0e8…8d37`，67,108,864 字节）配 t195 rootfs。**准确身份：raw 3,444,244,480 字节，SHA-256 `b5f1e430…9bc6f9`；gzip SHA-256 `4c267e24…43fa`，775,787,937 字节。** 设备日志实报 `6.12.97-gf9211ef4472f-dirty #152 SMP PREEMPT Fri Dec 25 01:22:15 CST 2026` 与 `mmc0: new DDR MMC card at address 0001`。实际内嵌 FDT 把 `mmc0` 上限由 200 MHz 降至 52 MHz 并去掉 HS200；新增 mtk-sd 日志仅用于错误路径。

- **连续六次观察到健康 t195 节点，范围严格。** 每次所查 t020/t045/t105 都把 `/dev/input/event0` 识别为字符设备 **13,64、root:input、0660**；这些观察窗内串口储存/T188/EXT4/init/recovery/致命信号计数为零。**第五轮约 1055 秒（17 分 35 秒）完成**，真实指针打开 WebView 并聚焦，自动显示完整 AOSP 键盘；完整 logcat 确认健康守卫标记、`redroid vinput`、键盘已 seed、蓝牙 ON、所列致命信号为零、VncShim 规范化 217 次、RfbServer EGLImage 错误 0。第六轮只到 06:55:13 的约 132 秒健康快照，不是第二次长耐久。**冻结的 t196 v4 包截点 06:39:02**，当时第五轮仍在进行、仅确认到至少 287 秒；包早于其收尾和第六次观察。硬件只执行守卫的“已健康即退出”分支；缺失节点时 chown/move/mknod 修复**从未触发或实机验证**。连续健康只是经验/时序证据，不是因果或长期耐久证明。
- **软件显示与输入确有进展，但实体 LCD 仍黑。** 修正后的 T172 shim 规范化 Redroid gralloc 句柄，VNC 客户端实际收到画面；所引完整日志中规范化次数为 t192 首轮 107、t185 第二轮 213、t195 第五轮 217，且相应日志 `RfbServer: error creating EGLImage` 为 0。t185 的全新 userdata 无需手动开关即自动出现键盘，11 次纯指针按键可见输入 `example.com`，提交后显示 `Webpage not available / net::ERR_INTERNET_DISCONNECTED`。`docs/assets/t195/` 新增四张均为**软件 VNC 读回**；原生显示 t182 仍 **HOLD**（仅 QEMU/离线评审），尚缺电源轨/DSI 等测量，不声称原生实体屏已工作。
- **储存、蓝牙、网络与 RTC 的边界。** 五次 #152 诊断 DDR 冷启动至少 **4922 秒（82 分 02 秒）**无记录储存故障；加独立 t184-rootfs DDR 试验至少 1206 秒，合计六次 DDR **6128 秒（102 分 08 秒）**。原始 HS200 仍偶发 EIO，也有运行至少 1255 秒的情形，因此 DDR 是强候选而非已证修复。蓝牙 CFI 修正后，所列运行观察到 **ON** 且目标 HAL/CFI abort 计数为零；不声称配对、音频等全部可用。t192/t195 移除了旧 `ipconfigstore` 致命崩溃，但生成的 Ethernet 配置无效并被 Android 忽略：**没有 Internet**。较早 #151 实机 r3/r4 记录 RTC 注册为 `rtc0`/`mt6397`、先前 wakealarm 错误未见；#152 未单独专项重验 RTC，也不证明闹钟送达或休眠唤醒。
- **不是最终日更系统。** t192 曾出现储存干净但输入失败的间歇 uinputd 启动竞态；t195 的额外初始化只是临时缓解假设。整盘回退到 t192/t185/t183 或原始交付会丢失不同改动并清除设置；只回退原始生产 boot 则保留 t195 userdata、守卫及 vendor 改动。当前没有定制 ROM、可刷 ZIP 或最终固件发布。

**完整报告：** [隔夜 T195/T196 技术与状态矩阵](docs/82-t195-overnight-daily-candidate.md) · [策展源码/报告说明](tools/overnight/README.md) · [四张软件 VNC 截图及校验值](docs/assets/t195/SHA256SUMS)

**保留的 T169 历史里程碑（2026-12-24）。** Linux `6.12.97` `#150` 让真实 Redmi 9A 上的 Android 13 Redroid ARM64 达到 `sys.boot_completed=1`，设置页显示 `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`。SurfaceFlinger 的实际帧曾通过 `screencap | cap2fb` 写入继承帧缓冲，桌面与 Gallery 的 fbdev 回读和已发布 PNG 的可见字节一致；RFB 触摸经 `redroid vinput` 打开了 Gallery。该报告里的“VNC 黑屏、蓝牙循环崩溃”仅描述修正前的旧栈，全文与证据保留在 [T169 报告](docs/81-t169-android13-redroid-desktop.md) 及 [T169 工具](tools/t169/) 中，不再代表当前隔夜候选状态。

### 当前能力边界速览

| 方面 | 所列试验中已验证 | 未证明 / 限制 |
|---|---|---|
| **内核与储存** | #152+DDR 配 t195；诊断期间多次长清洁运行，候选所查窗口无记录储存故障。 | 非已证修复；非随机、负载较轻且 HS200 也可成功；未晋升最终生产固件。 |
| **输入与键盘** | 指针可开 WebView；t185 全新数据自动出现键盘并输入示例；t195 第1/5轮实跑健康守卫。 | 恢复分支未执行；t192 第二启动输入失败；不保证所有启动/动作。 |
| **显示** | 合成器→修正后的 CPU/VNC 软件路径→实时画面；t185/t192/t195 截图。 | 实体 LCD 仍黑，原生 DSI/DRM 未做，t182 HOLD；截图均非实体屏拍摄。 |
| **蓝牙与网络** | BT ON，目标 HAL/CFI abort 计数为零；移除 ipconfigstore 致命空指针崩溃。 | 不声称配对/音频；无效 Ethernet 配置被忽略，无有效 IPv4/路由/DNS/DHCP/Internet。 |
| **恢复与 RTC** | T172 强化 init 的 RECOVER/init-exit 回退记录；较早 #151 RTC 注册。 | 生产无原生 lab watchdog；#152 RTC 未单独重验；闹钟送达/休眠唤醒未验证。 |

### 里程碑速览

| 轮次 | 结果 | 入口 |
|---|---|---|
| **T195/T196 · 12 月 25 日** | **t195 守卫 + #152 DDR 诊断的临时候选；第五轮完成约 1055 秒，第六次只作短时健康观察。** | [综合报告](docs/82-t195-overnight-daily-candidate.md) · [策展源码](tools/overnight/README.md) · [VNC 截图](docs/assets/t195/SHA256SUMS) |
| **T172–T192 · 12 月 24–25 日** | 软件 VNC 修正、BT HAL ON、RTC 注册、自动键盘、ipconfigstore 崩溃修复及间歇触摸节点竞态。 | [隔夜证据与排除的假设](docs/82-t195-overnight-daily-candidate.md#the-overnight-sequence-and-what-each-step-ruled-out) |
| **T169 · 12 月 24 日** | **保留里程碑：`#150` 上的 Android 13 桌面、帧缓冲显示和触控输入。** | [T169 报告](docs/81-t169-android13-redroid-desktop.md) · [T169 工具](tools/t169/) · [T169 截图校验](docs/assets/t169/SHA256SUMS) |
| **T160/T161 及更早** | 早期诊断帧与 QEMU DMA-BUF 对照；内核、FDT、PMIC、储存、init、SELinux、binder、TEE 探索及反例。 | [历史存档](HISTORY.md) · [逐轮报告](docs/) |

### 文档导航

| 想了解什么 | 从这里开始 |
|---|---|
| 当前隔夜状态与限制 | [T195/T196 报告](docs/82-t195-overnight-daily-candidate.md) · [软件 VNC 截图](docs/assets/t195/SHA256SUMS) |
| 审阅隔夜源码 | [策展说明及脱敏记录](tools/overnight/README.md) · [t195 守卫](tools/overnight/touch-guard/patched/t195-touch-repair.sh) · [t192 builder](tools/overnight/crash-keyboard/build-candidate.sh) · [t185 键盘脚本](tools/overnight/keyboard-default/patched/t185-ime-default.sh) · [t188 MMC diff](tools/overnight/mmc-diag/artifacts/t188-mmc-diag.patch) |
| 研究 T172/T170 软件与内核 | [显示 shim](tools/overnight/display-runtime/src/vnc_ahb_shim.c) · [强化 init](tools/overnight/init-harden/README.md) · [BT HAL 报告](tools/overnight/bt-hal/REPORT.md) · [RTC 补丁](tools/overnight/rtc-kernel/rtc-mt6357-bind.patch) · [被拒网络原型分析](tools/overnight/network-analysis.md) |
| 历史 T169 里程碑 | [T169 报告](docs/81-t169-android13-redroid-desktop.md) · [加载器/rootfs/主机工具](tools/t169/) · [内核增量与配置](kernel/t169/README.md) · [PNG SHA-256](docs/assets/t169/SHA256SUMS) |
| 早期研究或安全规则 | [历史笔记](HISTORY.md) · [报告总览](docs/) · [补丁](patches/) · [脚本](scripts/) · [实机安全记录](docs/15-flash-safety.md) · [贡献指南](CONTRIBUTING.md) |

### 离线复现

以下 T169 离线检查仍然有效，不需要手机。隔夜内容只是小型文本/源码归档，不提供便携重建套件，不发布 raw 镜像；记录身份、未发布的二进制和本次静态发布检查的限度见[隔夜策展说明](tools/overnight/README.md)。命令与预期 T169 身份见 [tools/t169/README.md](tools/t169/README.md)。离线/mock 检查通过只证明其覆盖性质，不等于 Android 已启动、实体屏已亮或某候选适合个人设备。`out/`、原始日志、镜像、凭据及个人数据不要提交；参与前读[贡献指南](CONTRIBUTING.md)。

```sh
python3 tools/t169/host/test_posix_bridge.py
bash tools/t169/loader/build.sh
bash tools/t169/cap2fb/build.sh
```

### 工程结构

`docs/` 逐轮报告，`docs/82-…md` 当前隔夜综合与限制 · `tools/overnight/` 策展源码、报告及脱敏记录 · `docs/assets/t195/` 软件 VNC 截图证明 · `tools/t169/`、`kernel/t169/` 保留的 T169 里程碑 · `patches/`、`scripts/`、`refs/`、`notes/`、`HISTORY.md` 早期实验 · `CONTRIBUTING.md` 贡献规则。
