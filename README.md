# dandelion-6.12

**Linux 6.12 on the Redmi 9A — from first kernel boots to a real Android 13 desktop.**

![Linux 6.12.97 #150](https://img.shields.io/badge/Linux-6.12.97%20%23150-0f766e?style=flat-square&logo=linux&logoColor=white)
![Android 13 · Redroid ARM64](https://img.shields.io/badge/Android%2013-Redroid%20ARM64-166534?style=flat-square&logo=android&logoColor=white)
![Status · hardware verified](https://img.shields.io/badge/status-hardware%20verified-16a34a?style=flat-square)
![Scope · lab bring-up](https://img.shields.io/badge/scope-laboratory%20bring--up-475569?style=flat-square)

| Real Android 13 desktop | Gallery — opened by injected touch | Kernel version inside Android Settings |
|:---:|:---:|:---:|
| <img src="docs/assets/t169/redmi9a-desktop.png" width="240" alt="Android 13 home screen rendered on a real Redmi 9A"> | <img src="docs/assets/t169/redmi9a-gallery-after-touch.png" width="240" alt="Gallery Albums screen after RFB touch input was injected"> | <img src="docs/assets/t169/redmi9a-kernel-version.png" width="240" alt="Android Settings showing Linux 6.12.97-gf9211ef4472f-dirty build 150"> |
| **Redmi 9A · 720 × 1600**<br>Colorful Launcher3 home screen. The physical `/dev/fb0` readback matches this PNG in every visible byte. | **Touch verified end-to-end**<br>Pointer input opens Gallery; its framebuffer readback also matches the PNG with zero differing visible bytes. | **`6.12.97-gf9211ef4472f-dirty`**<br>`#150 Thu Dec 24 16:38:32 CST 2026` — captured from the device's firmware-version screen. |

[Overview](#english) · [简体中文](#中文) · [Latest progress](#latest-progress) · [Documentation map](#documentation-map) · [Offline checks](#reproduce-the-checks-offline) · [Safety](docs/15-flash-safety.md)

## English

**dandelion-6.12** is an evidence-first bring-up project for running Linux 6.12 on the Redmi 9A (`dandelion`, MediaTek MT6762G/MT6765, ARM64). It preserves the long path from early kernel and init experiments through display, storage and TEE investigations — and the latest milestone, where the **real phone boots an Android 13 Redroid ARM64 lab userspace and presents a working desktop**.

This is a research log *and* a working prototype. Hardware observations are kept separate from QEMU controls, historical notes and unverified claims.

### Latest progress

**2026-12-24 · T169 — Android 13 desktop on real hardware.** Linux **`6.12.97` `#150`** boots Redroid 13 to `sys.boot_completed=1`. Android Settings reports `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`. Real SurfaceFlinger-rendered frames reach the inherited 720 × 1600 framebuffer through `screencap | cap2fb`; physical framebuffer readbacks match the published desktop and Gallery PNGs byte-for-byte. An RFB touch injected through the second USB ACM channel reaches `redroid vinput` and opens Gallery.

> [!IMPORTANT]
> **Laboratory milestone, not a custom ROM.** This is Redroid 13 ARM64 userspace launched on a real phone with a separately prepared raw userdata rootfs and a deliberately permissive lab boot. It is not a flashable ZIP, a production Android port, or a replacement daily-driver OS. VNC video is still black; Bluetooth HAL still crash-loops. Calls, mobile data, SMS, audio, camera, Wi-Fi and sensors are not claimed to work.

**Read the full evidence:** [T169 report](docs/81-t169-android13-redroid-desktop.md) · [loader, bridge and `cap2fb` sources](tools/t169/) · [kernel delta and config provenance](kernel/t169/) · [screenshot checksums](docs/assets/t169/SHA256SUMS)

### Capabilities and boundaries

| Area | What is verified | What it does **not** mean |
|---|---|---|
| **Kernel and Android userspace** | Real Redmi 9A hardware reaches `sys.boot_completed=1` on the `#150` kernel; Settings identifies Android 13 and the exact kernel above. | Long-term stability, a clean upstream kernel, or phone hardware support. The `#150` tree contains inherited lab changes and reports `dirty`. |
| **Display** | Android renders through ANGLE/Pastel; `cap2fb` converts `screencap` RGBA output to XRGB8888 and writes visible rows to `/dev/fb0`. Desktop and Gallery visible payloads: **4,608,000 bytes each, zero differences** against fbdev readback. | Native DSI/DRM scanout, a fixed vendor VNC video path, or GPU-acceleration validation. The Settings screenshot is kernel evidence, not a claimed byte-exact fb readback frame. |
| **Input** | A captured `BTN_TOUCH` on `redroid vinput` at the Gallery icon launches `com.android.gallery3d/.app.GalleryActivity`. The phone log records `KEY_ESC` and `KEY_HOME` too. | General remote administration or production security. The RFB/ACM path is an unauthenticated local lab transport. |
| **Storage and kernel config** | T166 makes MMC writable only when the saved cmdline contains `androidboot.hardware=redroid`; `#147`–`#150` add built-in input, networking and FUSE options needed by the lab userspace. | Safe use with personal data. The gate weakens read-only protection for the marked boot; use a disposable device and image only. |

### Milestones at a glance

| Round | Result | Details |
|---|---|---|
| **T169 · December 24** | **Real Android desktop, framebuffer display and touch input** on Linux 6.12.97 `#150`. | [Hardware report](docs/81-t169-android13-redroid-desktop.md) · [tools](tools/t169/) |
| **T160 · December 23** | Real `6.12.97` `#145` phone showed a diagnostic on `simplefb`; native DSI and Android windows were not yet working. | [Historical notes](HISTORY.md) · [T160 evidence](docs/) |
| **T161 · QEMU** | 32-bit producer and 64-bit consumer shared DMA-BUFs with all 1,152,000 pixels matching. | [Historical notes](HISTORY.md) · [display research](docs/) |
| **Earlier rounds** | Kernel, FDT, PMIC, storage, init, SELinux, binder and TEE experiments — including negative results that ruled out false leads. | [Full archive notes](HISTORY.md) · [round reports](docs/) |

<a name="milestones"></a>
### Documentation map

| I want to… | Start with… |
|---|---|
| See the latest hardware proof | [T169 report and screenshots](docs/81-t169-android13-redroid-desktop.md) |
| Rebuild or study the lab software | [T169 tools](tools/t169/) · [loader](tools/t169/loader/) · [`cap2fb`](tools/t169/cap2fb/) · [rootfs helpers](tools/t169/rootfs/) · [host RFB scripts](tools/t169/host/) |
| Review the kernel changes | [T166 gate patch](kernel/t169/t166-mmc-rw-gate.patch) · [actual `#150` MMC diff](kernel/t169/150-mmc-gating-vs-f9211ef.patch) · [configs and provenance](kernel/t169/README.md) |
| Verify the published evidence | [Screenshot SHA-256 list](docs/assets/t169/SHA256SUMS) · [T169 verification section](docs/81-t169-android13-redroid-desktop.md) |
| Browse earlier investigations | [Historical bring-up notes](HISTORY.md) · [all reports](docs/) · [patches](patches/) · [scripts](scripts/) · [reference material](refs/) · [build notes](notes/) |
| Understand risks or contribute | [Hardware safety record](docs/15-flash-safety.md) · [Contributing guide](CONTRIBUTING.md) |

### Reproduce the checks offline

The T169 checks need no phone. Python 3.10+ is enough for the host bridge test; the two native rebuilds also need their documented toolchains. No step in these checks flashes hardware.

```sh
# Byte-integrity smoke test of the public COM/TCP helper over a POSIX pty
python3 tools/t169/host/test_posix_bridge.py

# Repack the freestanding AArch64 loader; requires Clang/LLD and ARM64 UAPI headers
bash tools/t169/loader/build.sh

# Build cap2fb and run its six host logic tests; requires the documented NDK toolchain
bash tools/t169/cap2fb/build.sh
```

Expected identities and exact toolchain notes are in [tools/t169/README.md](tools/t169/README.md). The legacy host-side Python and shell checks from the earlier bring-up phases remain documented in the [archived notes](HISTORY.md#reproduce-the-checks-offline); those checks do not establish that Android booted.

**A passing offline test proves only what it tests.** This repository keeps the distinction explicit: the desktop, framebuffer readback and touch launch are hardware observations; QEMU checks are controls; older diagnostic screens are history rather than evidence of Android.

### Repository layout

`docs/` round reports & evidence · `tools/t169/` latest lab sources · `kernel/t169/` reviewable kernel material · `patches/`, `scripts/`, `refs/`, `notes/` earlier experiments · `HISTORY.md` archived long-form homepage · `CONTRIBUTING.md` contribution rules

Keep `out/`, raw logs, images, credentials and personal data out of Git. See [Contributing](CONTRIBUTING.md) before opening a pull request.

---

## 中文

**dandelion-6.12** 是一个面向 Redmi 9A（`dandelion`，MediaTek MT6762G/MT6765，ARM64）的 Linux 6.12 实机 bring-up 项目。它完整保留了从早期内核、init、显示、存储与 TEE 实验一路走来的证据，也记录了最新里程碑：**真机启动 Android 13 Redroid ARM64 实验用户空间，并在实体屏上呈现可用桌面**。

这里既是一份研究记录，也是一个已经跑通的实验原型。实机观察、QEMU 对照、历史笔记和尚未验证的能力始终分开表述。

### 最新进展

**2026-12-24 · T169 — 真机首次进入 Android 13 桌面。** Linux **`6.12.97` `#150`** 在 Redmi 9A 上把 Redroid 13 启动至 `sys.boot_completed=1`。Android 设置页显示 `6.12.97-gf9211ef4472f-dirty #150 Thu Dec 24 16:38:32 CST 2026`。SurfaceFlinger 实际渲染的 720 × 1600 画面经 `screencap | cap2fb` 写入继承的简单帧缓冲；手机 `/dev/fb0` 的回读与已发布桌面、Gallery PNG 的可见字节完全一致。通过第二路 USB ACM 注入的 RFB 触摸到达 `redroid vinput`，并成功打开 Gallery。

> [!IMPORTANT]
> **这是实验里程碑，不是定制 ROM。** 当前形态是在真机上运行 Redroid 13 ARM64 用户空间，依赖另行准备的原始 userdata rootfs 和有意放宽限制的实验启动。它不是可刷入 ZIP、不是生产级 Android 端口，也不应作为日常主力系统。VNC 视频仍为黑帧，蓝牙 HAL 仍会循环崩溃；没有声称通话、移动数据、短信、音频、相机、Wi‑Fi 或传感器可用。

**完整证据：** [T169 实机报告](docs/81-t169-android13-redroid-desktop.md) · [加载器、桥接与 `cap2fb` 源码](tools/t169/) · [内核增量与配置来源](kernel/t169/) · [截图校验值](docs/assets/t169/SHA256SUMS)

### 能力与边界

| 方面 | 已验证事实 | 不代表什么 |
|---|---|---|
| **内核与 Android 用户空间** | 真实 Redmi 9A 在 `#150` 内核上达到 `sys.boot_completed=1`；设置页显示 Android 13 及上述准确内核版本。 | 长期稳定性、上游洁净内核或手机硬件功能。`#150` 树包含继承的实验改动，版本带 `dirty`。 |
| **显示** | Android 经 ANGLE/Pastel 渲染；`cap2fb` 把 `screencap` 的 RGBA 输出转为 XRGB8888，并仅写 `/dev/fb0` 每行可见字节。桌面与 Gallery 各自 **4,608,000 个可见字节，回读差异为 0**。 | 原生 DSI/DRM 扫描、已修复厂商 VNC 视频或 GPU 加速验收。Settings 内核截图用于版本证据，不宣称它是与 fb 回读逐字节一致的帧。 |
| **输入** | 内核捕获到 `redroid vinput` 上 Gallery 图标处 `(220,1165)` 的 `BTN_TOUCH`，Android 随后启动 `com.android.gallery3d/.app.GalleryActivity`；日志还记录到 `KEY_ESC`、`KEY_HOME`。 | 通用远程管理或生产安全性。RFB/ACM 是仅限受信任本地的无认证实验通道。 |
| **存储与内核配置** | T166 仅在已保存 cmdline 含 `androidboot.hardware=redroid` 时放行 MMC 写；`#147`–`#150` 逐步补齐实验用户空间所需的内置输入、网络与 FUSE 选项。 | 对个人数据安全。该放行会削弱标记启动下的只读保护；只能使用一次性设备和镜像。 |

### 里程碑速览

| 轮次 | 结果 | 入口 |
|---|---|---|
| **T169 · 12 月 24 日** | Linux 6.12.97 `#150` 真机上的 **Android 桌面、帧缓冲显示与触控输入**。 | [实机报告](docs/81-t169-android13-redroid-desktop.md) · [源码工具](tools/t169/) |
| **T160 · 12 月 23 日** | `6.12.97` `#145` 在 `simplefb` 上显示诊断页；原生 DSI 与 Android 窗口尚未工作。 | [历史存档](HISTORY.md) · [阶段报告](docs/) |
| **T161 · QEMU** | 32 位生产端与 64 位消费端共享 DMA-BUF，1,152,000 个最终像素全部一致。 | [历史存档](HISTORY.md) · [显示研究](docs/) |
| **更早阶段** | 内核、FDT、PMIC、存储、init、SELinux、binder、TEE 的探索，也保留了排除错误方向的反例。 | [完整历史笔记](HISTORY.md) · [逐轮报告](docs/) |

### 文档导航

| 想了解什么 | 从这里开始 |
|---|---|
| 最新实机成果 | [T169 报告与截图证据](docs/81-t169-android13-redroid-desktop.md) |
| 重建或研究实验软件 | [T169 工具说明](tools/t169/) · [加载器](tools/t169/loader/) · [`cap2fb`](tools/t169/cap2fb/) · [rootfs 辅助文件](tools/t169/rootfs/) · [主机 RFB 脚本](tools/t169/host/) |
| 审阅内核改动 | [T166 条件放行补丁](kernel/t169/t166-mmc-rw-gate.patch) · [`#150` 实际 MMC 增量](kernel/t169/150-mmc-gating-vs-f9211ef.patch) · [配置与来源说明](kernel/t169/README.md) |
| 核验公开证据 | [三张 PNG 的 SHA-256](docs/assets/t169/SHA256SUMS) · [T169 验证章节](docs/81-t169-android13-redroid-desktop.md) |
| 浏览早期研究 | [历史 bring-up 笔记](HISTORY.md) · [全部报告](docs/) · [补丁](patches/) · [脚本](scripts/) · [参考资料](refs/) · [构建笔记](notes/) |
| 了解风险或参与贡献 | [实机安全记录](docs/15-flash-safety.md) · [贡献指南](CONTRIBUTING.md) |

### 离线复现

T169 的检查不需要连接手机。主机桥接测试只需要 Python 3.10+；两个原生重编译还需要各自说明中的工具链。以下命令都不会刷写设备。

```sh
# 用 POSIX pty 验证公开的 COM/TCP 桥接助手逐字节转发
python3 tools/t169/host/test_posix_bridge.py

# 重编独立运行的 AArch64 加载器；需要 Clang/LLD 与 ARM64 UAPI 头文件
bash tools/t169/loader/build.sh

# 编译 cap2fb 并运行六组主机逻辑测试；需要说明中指定的 NDK 工具链
bash tools/t169/cap2fb/build.sh
```

产物哈希与工具链细节见 [tools/t169/README.md](tools/t169/README.md)。早期阶段的主机 Python/Shell 检查保留在[历史存档](HISTORY.md#离线复现)，这些检查本身不能证明 Android 已启动。

**离线测试通过只证明它覆盖的性质。** 本项目明确区分：桌面、物理帧缓冲回读和触摸启动属于实机观察；QEMU 属于对照；更早的诊断画面是历史记录，不等同于 Android 已进入桌面。

### 工程结构

`docs/` 逐轮报告与证据 · `tools/t169/` 最新实验源码 · `kernel/t169/` 可审阅内核材料 · `patches/`、`scripts/`、`refs/`、`notes/` 早期实验 · `HISTORY.md` 旧版长首页存档与完整历史笔记 · `CONTRIBUTING.md` 贡献规则

`out/`、原始日志、镜像、凭据和个人数据不要提交到 Git。提交 PR 前请阅读[贡献指南](CONTRIBUTING.md)。
