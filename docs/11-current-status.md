# 6.12 移植：当前状态（2026-12-12 晚，第 3 轮）

> **最新状态（2026-12-19 23:46 UTC+8，优先于本文全部旧记录）：** **Linux 6.12.97 `#54` 已在真实 MT6762G 上完成全部 initcall，解包自定义 initramfs 并进入 EL0 执行静态自检程序。** T45 真机 console 出现三条 `T45USER` 标记、成功写入 `/dev/kmsg` 的返回值以及 `el0t_64_sync → invoke_syscall → do_exit` panic 栈；持久 trace 1644/1644 条全部解析，最后到 `about_to_run_init`。这是内核核心＋最小自有用户态里程碑，**不是 Android 框架/桌面已经启动**；ARM_PMU、CPU_IDLE 与未用时钟/电源域/稳压器清理仍是 bring-up 绕过，存储/显示/Android 用户态待做。完整双语总览见 [`README.md`](../README.md)、[`17-bringup-report.md`](17-bringup-report.md)，逐轮原始记录见 [`16-t32-ladder-fdt-fix.md`](16-t32-ladder-fdt-fix.md) 第 20–25 节。取证后手机 boot 已恢复原备份 `70b75d62…a80721`，recovery/vbmeta 未变；任何新的 boot 写入都需用户明确确认。
>
> **历史状态（2026-12-19 22:24，已被 T44/T45 真机结果超越）：** T39 当时仅在 QEMU 验证；随后 T39–T44 真机逐步定位并越过 ARM PMU、CPU_IDLE、late cleanup，最终由 T45 证明 EL0。下方“6.12 真机启动状态仍未确定”等均为早期里程碑的历史记录，不是当前状态。

> **状态更正（2026-12-19 18:00，优先于下方旧状态）**
>
> 手机后来重新上线时处于 **Skyward r48 定制 recovery**（实测分区 SHA-256 匹配 `E:\9a\work\skyward-dandelion-recovery-r48.img`，属性 `ro.skyward.builder=Simlalsy` 等）；用户明确当前是非原厂内核、非原厂系统、非原厂 recovery。uname／MIUI 版本字段只是兼容标识。recovery shell 有 root，不等于 Android 系统已 root，也不能由 `/data/adb` 为空反推。详见 [`16-t32-ladder-fdt-fix.md`](16-t32-ladder-fdt-fix.md)。以下两段“已恢复官方／现在装 Magisk 且进不去 recovery”等为较早阶段记录，不是当前状态。
>
> **2026-12-19 补注（重要，优先于本文旧结论）**
>
> 本文写于"系统无 root、只能靠 recovery 刷机"的阶段。该前提已改变：
>
> - 2026-12-16～19 期间发生一次**刷 recovery 导致双路不可启动**的事故，最终只能走 **MTK BROM + SP Flash Tool 全盘格式化**救回，
>   代价是清数据、bootloader 重新上锁、分区表恢复原厂。**先读 [`15-flash-safety.md`](15-flash-safety.md)。**
> - 设备现已重新解锁并装了 **Magisk 31.1**，系统内有 root：`su -c dd of=/dev/block/by-name/boot` 可直接写 `boot`，
>   不再需要"只能走 recovery"。
> - 反过来，本机 **recovery 目前进不去**：LK 不解析 BCB（`fastboot reboot recovery` / `reboot recovery` / 写 `para` 均无效），
>   且正常开机有 `recovery-from-boot` 回写机制，详见 15 号文档第 6 节。
>
> 因此本文中"刷机只能走 recovery"一句**已作废**；当前推荐路径是 `root + dd`。

## 设备状态

已恢复官方 release 镜像，Android 正常运行（`sys.boot_completed=1`）。
`boot` 原始备份在 `E:\dandelion-6.12\out\boot-backup-current.img`。

**刷机只能走 recovery**：Android 侧 `ro.build.type=user`、`ro.debuggable=0`、无 `su`、`dd of=/dev/block/by-name/boot` 报 `Permission denied`。

## 本轮最大进展：证明"我们自编的内核是好的"

**T22 = 我们自编 4.19（Neutron clang 24）+ 官方 dtb + 官方 ramdisk + 官方 cmdline → Android 正常启动**

```
Linux version 4.19.325-cip135-st19-sashimi (root@Simlalsy)
(Neutron clang version 24.0.0git, Neutron LLD 24.0.0)
#1 SMP PREEMPT Sat Dec 12 18:10:28 CST 2026
```

`root@Simlalsy` + 今天的构建时间，确凿是我们自己的产物。

### 完整对照矩阵

| 内核 | 外围件 | 结果 |
|---|---|---|
| 原厂 4.19 | 我们的 mkbootimg 重打包 | ✅ |
| 原厂 4.19 | 自定义 cmdline | ✅（cmdline 通道有效） |
| 官方 release 4.19 | 原样刷 | ✅ |
| 自编 4.19（clang 18） | stock.dtb + AOSPA ramdisk + 简化 cmdline | ❌ |
| 自编 4.19（Neutron 24） | stock.dtb + AOSPA ramdisk + 简化 cmdline | ❌ |
| **自编 4.19（Neutron 24）** | **官方 dtb + 官方 ramdisk + 官方 cmdline** | ✅ **T22 启动** |
| 自编 6.12 | stock.dtb + AOSPA ramdisk + 简化 cmdline | ❌ |
| 自编 6.12 | **官方 dtb + 官方 ramdisk + 官方 cmdline** | ❌ T24 |
| 自编 6.12（code0 改真分支） | 官方外围件 | ❌ T25 |

**结论：外围件（dtb/ramdisk/cmdline）是此前大量“内核不启动”的主因；排除后，6.12 的失败才是真正的移植问题。**

## 任务标记

重启后屏幕停在 LK 画的 `Redmi / Powered by android`。**这个标记不可靠**：
- logo 是 LK 画的，内核挂了它也一直在；
- 我们往同一块帧缓冲（`0x7EC50000`）写的白色竖带**没有显示**，说明显示控制器在 LK 交接后可能不再刷新那块缓冲。
- 因此"屏幕没变化"**既不能证明内核没跑，也不能证明跑了**。基于它的推理全部作废。

同理作废的还有：expdb 通道（LK 的 kedump 只跑一次，时间戳恒为 `2026/12/12 6:41:48`，是历史快照）。

## 官方镜像反解参数（已确认可靠）

```
kernel_size: 15052153   解压后 40,509,336 = 38.63 MB   → 排除"内核太大"假设
dtb size: 126985        (= 1020boot.dtb)
ramdisk size: 1419332
cmdline: bootopt=64S3,32N2,64N2 androidboot.init_fatal_reboot_target=recovery \
  androidboot.serialconsole=0 kpti=off cgroup_disable=pressure \
  cgroup.memory=nokmem,nosocket nodebugmon noirqdebug kasan=off \
  ignore_loglevel log_buf_len=4M printk.devkmsg=on buildvariant=user
```

官方内核头部：`code0 = 0x1481c000`（真分支 `b`），`code1 = 0`。
我们的 6.12：`code0 = 0xd503201f`（nop），`code1 = 0x14585c27`（`b`）。已用 `scripts/patch_code0.py` 试过改成真分支（T25），**无效**，所以 LK 不靠这个判断。

## 下一步（6.12 真移植面）

1. **建立可靠的观测通道**——这是当前最大瓶颈。候选：
   a. 让 6.12 用 `CONFIG_SERIAL_8250` + `ttyS0` 走 UART（板上有 UART，只是没引线；可焊 USB-TTL）
   b. 在 LK 交接后立刻**重新初始化 DSI + LCM**（而不是复用 LK 的帧缓冲），才能让 splash console 真正可见
   c. `pstore/ramoops` 指向官方 dtb 里的 `mblock-12-pstore`（`0x47c90000`，`0xe0000`）—— 现在已有正确地址，值得重试一次（此前用的是猜的地址）
2. 用官方外围件 + 我们自己的 `dandelion.dts` 做逐步替换，定位 6.12 缺哪一块
3. 参考 anvil（MT6762 在 5.10 GKI 上跑 Android 的先例）的 dts 与 config

## 可复用资产

- `scripts/make-bootimg.ps1` —— 打包（header v2 / page 2048 / base 0x40000000 / kernel 0x00080000 / ramdisk 0x11b00000 / tags 0x07880000 / dtb 0x07880000）
- `scripts/build-419-neutron2.sh` —— Neutron clang 24 构建 4.19 的完整命令
- `scripts/patch_code0.py` —— 改 Image 头部
- `scripts/cmp_image_header.sh`、`scripts/check-official-depth.sh` —— 头部/解压比对
- `patches/splashlog.c`、`patches/mtk_ram_console_early.c`、`patches/mtk_kmsg_dump.c` —— 三个观测工具（机制均未验证成功）
- `docs/10-boot-chain-facts.md` —— LK 改设备树的细节、videolfb 小端编码、mblock 布局
- 官方外围件已解包保存在 `out/official-unpack/{kernel,dtb,ramdisk}`
