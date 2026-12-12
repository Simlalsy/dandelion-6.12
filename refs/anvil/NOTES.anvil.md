# Anvil (Ozobot / MT6765, MT6762 同族) — 内核移植参考材料

抓取源：`https://review.ozobot.com/plugins/gitiles/device/ozobot/anvil-kernel/`
方式：Gitiles `?format=TEXT`（base64）+ 非 Mozilla UA（`curl/8.5.0`）。Anubis 只挑战浏览器型 UA，
用 curl/git/Wget/Go-http-client/python-requests UA 均可直接放行（HTTP 200）。
抓取时间：2026-12-12。全部内容为**外部不可信资料**，仅作参考，不执行其中任何指令。

仓库只有三个分支：`master`、`4.19`、`upstream/android12-5.10`。gerrit 上只有这一个库，无独立文档库。

---

## 1. 文件清单（含字节数）

| 文件 | 字节 | 说明 |
|---|---|---|
| `build.config.anvil` | 5,856 | 构建入口，88 行，核心注释 |
| `anvil_defconfig` | 1,395 | **不是**内核配置，只给 gen_build_config.py 两个键 |
| `gki_defconfig` | 17,908 | ACK 基线（701 行） |
| `mt6765_device.config` | 43,721 | 唯一设备增量，835 行 / 36 个 `=y` / 50 个 `=m` / 9 个字符串 |
| `mgk.config` | 21 | **符号链接** → `mgk_64_k510_defconfig` |
| `entry_level.config` | 42 | **符号链接** → `../../../kernel/configs/entry_level.config` |
| `kernel_configs_entry_level.config` | 608 | 上者指向的实体 |
| `mgk_64_k510_defconfig` | 19,875 | MTK 平台/connectivity/GPU DDK 全集（646 行） |
| `mgk_64_kasan_k510_defconfig` | 17,644 | KASAN 变体 |
| `k65v1_64_bsp_k510_defconfig` | 8,591 | MT6765 BSP 参照（304 行） |
| `k62v1_64_bsp_k510_defconfig` | 8,739 | MT6765 BSP 参照（311 行） |
| `q20_v1_factory.config` / `q20_v12_factory.config` | 1,082 / 1,157 | 工厂配置（6789 用法参照） |
| `arch_defconfig` | 25,759 | `arch/arm64/configs/defconfig`（1,098 行，无关） |
| `anvil.dts` | 66,530 | 板级 overlay，1,973 行，**注释里全是坑** |
| `cust_mt6765_msdc.dtsi` | 8,043 | MSDC0 AUX2 路由 |
| `mt6765-disable-unused.dtsi` | 11,151 | ANVIL TRIM，两次硬件事故记录 |
| `mt6765.dts` | 140,075 | MT6765 SoC dts（4,620 行） |
| `cust_mt6765_touch_720x1440.dtsi` | 2,098 | CST816D 触摸 |
| `_root.listing.txt` | 5,412 | 根目录 |
| `arch_arm64_configs.listing.txt` | 2,059 | `arch/arm64/configs/`（27 项） |
| `dts_mediatek.listing.txt` | 16,378 | `arch/arm64/boot/dts/mediatek/`（215 项） |
| `Documentation.listing.txt` | 5,963 | `Documentation/`（97 项，全上游） |
| `_mt6765_device.comments.txt` | 41,426 | 从 device.config 抽出的 34 段工程注释（人工整理产物） |

### 404 / 不存在
- `todo.md`、`TODO.md`、`Todo.md`、`todo.markdown`、`todo.rst`、`notes.md`、`status.md`、`bringup.md`、
  `porting.md`、`anvil.md`、`HACKING.md`、`BRINGUP.md`、`docs/todo.md`、`notes/todo.md`、`anvil/todo.md`、
  `Documentation/todo.md`、`Documentation/anvil/todo.md`、`Documentation/anvil.md`、
  `arch/arm64/boot/dts/mediatek/todo.md`、`build/todo.md`、`scripts/todo.md`、`kernel/todo.md`、
  `README.anvil`、`master/TODO`、`todo.txt` —— **全部 404**（master 与 `4.19` 都试过）。
- `device/mediateksample/mt6762_l32_tf/`、`device/mediateksample/mt6765_l32_tf/`、`device/` —— **404**：
  这是纯 ACK 5.10 树，没有 BSP 的 `device/mediateksample/` 目录；`mt6762_l32_tf` 只作为
  **历史 4.19 配置名**出现在注释里（`mt6762_l32_tf_defconfig:50/:517`）。
- `README.md`（6,402 B）存在但内容是 **ACK 原始提交补丁规范**，`README`（727 B）是内核原文，都不是项目文档。

> todo.md 确实写到过：`mt6765_device.config` 有 4 处引用（L456 SVS/EEM 测量、L520 "todo.md P0" 充电数字、
> L629 音频 slab 崩溃、L651 slab 猎 bug 笔记），`anvil.dts` L548 引用 "the msdc pinmux item in todo.md"。
> 文件已被移除，未完成项只能从这些注释反推。

---

## 2. 内核配置策略

```
gki_defconfig                    ACK 基线（CONFIG_LTO_CLANG_FULL=y, CFI_CLANG=y, KASAN_HW_TAGS=y,
                                 CRYPTO_SHA2_ARM64_CE=y ...）
  + mgk.config      → mgk_64_k510_defconfig     MTK 平台全集：connectivity(wmt_drv/bt_drv_connac1x/
                                                wlan_drv_gen4m)、GPU DDK、IMGSENSOR、ZRAM、LPM、TCPC...
  + entry_level.config → kernel/configs/entry_level.config   ACK entry-level 门槛
  + mt6765_device.config                        ★唯一设备增量：器件级 =y/=m 与冲突消解
  ↓ 一次 merge_config.sh -m -O ${OUT_DIR} 合并，再 olddefconfig 收尾
```

`build.config.anvil` 的核心结论（原文归纳）：

- `gen_build_config.py` 生成 `DEFCONFIG="gki_defconfig <proj>.config <overlays>"`，走 `build.sh` 的
  `make gki_defconfig a.config b.config c.config` 会把 fragment **逐个**展开；Kbuild 每应用一个 fragment
  就重解一次依赖，中间被丢弃的符号后续 fragment 无法恢复。
- 后果（原文）：`CONFIG_LTO_CLANG/CONFIG_CFI_CLANG` 被打开、`CONFIG_MTK_LPM_MODULE_NAME` 与
  `CONFIG_MTK_IMGSENSOR_PLATFORM` 丢掉 `"mt6765"` 值、`CONFIG_DEVAPC_ARCH_MULTI=m` 潜入 ——
  后者让 modpost 报 `'register_devapc_vio_callback' exported twice`。
- 因此改成：`PRE_DEFCONFIG_CMDS` 里 **一次** `merge_config.sh -m` 合并四个 fragment，
  `DEFCONFIG=olddefconfig` 只解析一次，复刻 `~/bringup/mkimg.sh`；验证结果与已知可启动 `.config` **零差异行**。
- `anvil_defconfig` 只提供两个键：`CONFIG_BUILD_CONFIG_FILE="build.config.mtk.aarch64"`、
  `CONFIG_EXT_MODULES="vendor/mediatek/kernel_modules/gpu"`（只保留 GPU，见下）。
- vermagic：`CONFIG_LOCALVERSION_AUTO=y` 会追加 `-BRANCH-KMI-g<sha>`；用**空的 `.scmversion`**
  让 `setlocalversion` 直接返回纯版本（`5.10.264`），不改 `.config`，否则 BSP 的 boot.img
  会拒绝加载所有模块（`version magic ... should be ...`）。
- 工具链：`HERMETIC_TOOLCHAIN=1` 的 PATH 白名单里没有 `printf`（`tools/build/Makefile.build`、
  resolve_btfids 的 `msg`）和 `dd`（`link-vmlinux.sh:253` gen_btf 改 `e_type`）→ 加进
  `ADDITIONAL_HOST_TOOLS`；`ANVIL_HOST_LDFLAGS="-fuse-ld=lld"` 是**必需**的，否则 libbpf
  feature probe 全都链接失败，`FEATURE-DUMP.libbpf` 记录 `libelf=0 zlib=0 bpf=0`（全零就是特征）。
  `pahole` 用 `/opt/pahole/bin` 的 v1.19（发行版 dwarves 故意不装），`depmod` 在 `/usr/sbin`。
- `CONFIG_DEBUG_INFO_BTF=y` 需要 host 的 `libelf.h`/`-lelf`（来自 `build/docker/base/Dockerfile` 的 libelf-dev）。

---

## 3. 模块化清单

### 必须进 Image（`=y`，36 项中的代表）
| 符号 | 理由（原文要点） |
|---|---|
| `CONFIG_LTO_NONE=y` | gki_defconfig 请求 FULL LTO + CFI，但宿主探测失败静默退到 NONE；已验证的每个内核都无 LTO/CFI，改它会换 vermagic/KMI 并常被 MTK 树外驱动踩中 → 钉住 |
| `CONFIG_DRM_MEDIATEK_V2=y` | 与 `DRM_MEDIATEK=m` 并存（树里就这样写） |
| `CONFIG_WUSB3801X=y` | "Built in rather than =m so it cannot be missed by the ship-and-load pair" |
| `CONFIG_I2C_CHARDEV=y` | 没有 `/dev/i2c-*` 就无法 `i2cdetect`；=m 还要进 `BOARD_VENDOR_KERNEL_MODULES` 并 modprobe |
| `CONFIG_CFG80211=y` | `wlan_drv_gen4m` 需要；stock 也没有 `cfg80211.ko`；=m 会 `Unknown symbol cfg80211_classify8021d` |
| `CONFIG_ZRAM=y` + `CONFIG_ZSMALLOC=y` | 避免 vendor modprobe(`exec_background`) 与 `swapon_all`(post-fs-data) 的竞态 |
| `CONFIG_MTK_SND_SOC_NEW_ARCH=y` | 不开则 `mt6765/`、`common_int/`、`codec/` 全不编译 → 完全无声卡（stock 4.19 `k65v1_64_bsp_defconfig:313` 有开） |
| `CONFIG_CRYPTO_SHA1_ARM64_CE=y` | dm-verity 用 SHA-1；`gki_defconfig:92` 只给了 SHA2；必须 =y 因为 verity 早于 `/vendor` 挂载 |
| `CONFIG_DEBUG_INFO_BTF=y` | Android 17 bpfloader 是 CO-RE（见坑 13） |
| `CONFIG_MTK_TINYSYS_SCP_CM4_SUPPORT=y` | MT6765 的 SCP 是 Cortex-M4；`scp/Makefile:13-17` 只在它置位时进 `cm4/`，否则编 RISC-V 驱动，协处理器永不起 |
| `CONFIG_NANOHUB=y` / `MTK_ACCELHUB` / `MTK_GYROHUB` / `MTK_MAGHUB` / `MTK_SENSOR_ARCHITECTURE="1.0"` | sensors-1.0 + SCP 托管（见坑：ALSPS） |
| `CONFIG_BOOTPARAM_HUNG_TASK_PANIC=y` / `WATCHDOG_NOWAYOUT=y` / `WATCHDOG_SYSFS=y` / `LOG_BUF_SHIFT=21` | 卡死自动重启留 ramoops；2MB log 才能在 adb 前看清 DSI IRQ 风暴 |
| `CONFIG_WQ_POWER_EFFICIENT_DEFAULT=y` | 恢复 stock 4.19 默认（`mt6762_l32_tf_defconfig:50`），屏灭 ~1770 irq/s 下降低唤醒率；代价 1–5 mA 缓存局部性 |
| `CONFIG_EXTRA_FIRMWARE="rgx.fw rgx.sh"` | GPU 固件内建 |

### 做成 `.ko`（`=m`，50 项，落 `/vendor/lib/modules`，由 vendor init `.rc` insmod）
- **显示链**：`DRM_MEDIATEK`、`MTK_MMSYS`、`MTK_CMDQ_MBOX_EXT`(+`_MT6765`)、`MTK_IOMMU`、`MTK_SMI`、
  `MTK_SMI_BWC_MT6765`、`DRM_PANEL_ICNA3311_CMD`（panel 驱动）。注释明说 "display/GPU live in /vendor"。
- **触摸**：`TOUCHSCREEN_MTK_TUI_COMMON_API`；实体 `CONFIG_TOUCHSCREEN_MTK_TOUCH="CST816D"`（i2c0 @0x15，`mediatek,cap_touch_cst`）。
- **电源/充电**：`BATTERY_MT6357`、`REGULATOR_MT6357`、`CHARGER_TYPE_MT6357`、`CHARGER_HL7005`（i2c6 @0x6a，`primary_chg`）。
- **CPU/低功耗**：`MEDIATEK_CPU_DVFS`(+`_MT6765`)、`MEDIATEK_MCDI`、`MEDIATEK_CPUIDLE`、`MTK_SPM_V0`、
  `MTK_PPM_V3`、`MTK_UNIFIED_POWER`、`MTK_STATIC_POWER_LEGACY`、`MTK_PTPOD_LEGACY`（EEM）、`MTK_POWER_GS_LEGACY_V2`、`MTK_CPUHOTPLUG`。
- **时钟/中断/总线**：`COMMON_CLK_MT6765`(+`_MFGSYS`)、`PINCTRL_MT6765`、`MTK_CQDMA`、`DEVAPC_MT6765`、`MTK_DEVAPC`。
- **连接**：`MTK_BTIF`、`MTK_COMBO`、`MTK_COMBO_GPS`、`MTK_GPS_EMI`、`MTK_FMRADIO`、`MTK_TINYSYS_SCP_SUPPORT`。
- **音频**：`MTK_SND_SOC_NEW_ARCH_COMMON`、`SND_SOC_MT6765`、`SND_SOC_CODEC_MT6357`、`SND_SOC_MT6357_ACCDET`。
- **板载专用**：`OZOBOT_GPIO`（`/dev/gpioN`）、`OZOBOT_CHARDEV`（WK2xxx SPI-UART，spi3，`/dev/ozodev0..3`）、`OZOBOT_TOF`（VL53L4CD，i2c3 @0x29，`/dev/stmvl53l4cd`）。
- **树外模块**：仅 GPU —— `EXT_MODULES="vendor/mediatek/kernel_modules/gpu"` 产出 `pvrsrvkm_mt6765.ko`；
  connectivity 驱动在树内 `drivers/misc/mediatek/connectivity/`（来自 `make_vendor.sh` 的
  `wmt_drv`/`bt_drv_connac1x`/`wlan_drv_gen4m`），若同时编 `vendor/` 副本会得到两套冲突模块。
- **vendor_boot**：未放任何 `.ko`；ramdisk 已被裁剪（display/GPU 为省空间挪去 `/vendor`）。

---

## 4. 坑与对策（逐条，保留原文技术名词）

1. **msdc pinmux**：`anvil.dts` 用 AUX2 MSDC0 DAT 路由（`PINMUX_GPIO132__FUNC_AUX2_MSDC0_DAT3` 等），
   `cust_mt6765_msdc.dtsi` 显式给 pinmux。原文："Same class of bug as the msdc pinmux item in todo.md:
   **do not rely on preloader pin state**."
   （`hs400_tune` 在本树 dts/dtsi 中**未出现**，未抓到，勿臆造。）
2. **不要开 `CONFIG_CHARGER_MT6357`**：本板充电路径是 i2c6 @0x6a 的 Halo **HL7005**（stock `primary_chg` = `hl7005`）。
   MT6357 充电块装上后"看起来全对"——`CHG_EN=1`、`ICHG=1000mA`、`CV=4200mV`（CHR_CON0/CON1）——但**不走电流**，
   因为那些寄存器驱动的硅没接到电池；还会把 `primary_chg` 名字占掉。没有 HL7005 时
   `mtk_charger.c:charger_init_algo()` 永远找不到 `primary_chg`，充电栈无限重试。
3. **`mtk_spk_get_type` 重复导出**：`CONFIG_SND_SOC_MTK_SMART_PHONE` 会编
   `sound/soc/mediatek/common/mtk-sp-spk-amp.o`（`common/Makefile:23`），它在 `:137` `EXPORT_SYMBOL(mtk_spk_get_type)`，
   与 `common_int/mtk-soc-speaker-amp.c:105` 冲突 → modpost "exported twice"。它被别家 SoC 的 `SND_SOC_MT67xx` `select`，所以那些也要关。
4. **`devapc` 重复导出**：`CONFIG_DEVAPC_ARCH_MULTI=m` 让 `register_devapc_vio_callback` 导出两次（同 3 的失败模式）。
5. **KASAN 装不下**：`KASAN_GENERIC` 让 `Image.gz` 16.3→20.7MB（+4.4MB），`boot.img` 37894144 B
   对分区 **33484800 B（33MB）** → "**Do not retry without a bigger boot partition**"。
   `KASAN_HW_TAGS` 需 ARMv8.5 MTE，MT6765 是 Cortex-A53（ARMv8.0）→ **INERT**；bootloader 还传 `stack_depot_disable=on`。
6. **MCDI / 深层 idle**：不开 MCDI 时 CPU 永不离开 WFI，`MCDI_CPU/MCDI_CLUSTER/SODI/SODI3/DPIDLE/SUSPEND`
   的 usage=0，因为 `mt6765.dts` 给 `entry-latency-us = <3000000000>`，menu governor 直接丢弃。
   stock 4.19 有 83% idle 在 MCDI，本机 0%。**那条 DT latch 是故意的、禁止手改**：2026-08-07 手改后
   ~2.086s 在 `inet6_init` 中硬挂，副 CPU 卡在 PSCI `CPU_SUSPEND`；靠 `mcdi/common_v2/mtk_mcdi_state.c:249-276`
   在驱动加载后运行时改写。三个符号都是 `=m`，可 insmod 试——"a bad deep-idle entry hangs the box and
   insmod costs a reboot, not a reflash"。
7. **无声卡**：`CONFIG_SND_SOC_MTK_AUDIO_DSP=m`（`mgk.config:454`）会让 `mtk-soc-machine.c:688` 在
   `IS_ENABLED()` 下编出引用永不注册 platform driver 的 OFFLOAD dai_link，`snd_soc_register_card()` 永久 defer → 完全无声卡。
8. **zram 从未生效**：`fstab.enableswap`、`init.ago.rc:16 swapon_all`、`ro.config.low_ram` 都在，
   但 `mgk.config:554` 的 `ZRAM=m`/`ZSMALLOC=m` 既不在 `BOARD_VENDOR_KERNEL_MODULES` 也不在任何 `modules.load`；
   设备上 `/proc/swaps` 空、`/dev/block/zram0` 不存在，唯一症状是 LMK 提前杀应用。→ 改 `=y`。
9. **`wusb3801x`**：ROLE strap 引脚在本板**未接**，`CONTROL0` 上电随机锁存，可能起来就是 sink-only，
   那样该芯片永不驱动 `IDDIG`，**USB host 静默失效** → 内建（=y）。
10. **触摸 t-base-tui**：`t-base-tui.ko`(`CONFIG_TRUSTONIC_TRUSTED_UI`) 需要 `tpd_enter_tui`/`tpd_exit_tui`；
    goodix 驱动曾导出，**CST816D 不导出** → 用通用 provider（无驱动调 `register_tpd_tui_request()` 时是 no-op）。
11. **`cfg80211` 必须内建**：作为模块需在 `wlan_drv_gen4m` 之前从 `/vendor` insmod，而 `init.wlan_drv.rc` 不做，
   于是 gen4m 报 `Unknown symbol cfg80211_classify8021d`。
12. **`TCPC_CLASS`**：`mgk.config` 的 `=m` 让 `extcon-mtk-usb` 编 `#if IS_ENABLED(CONFIG_TCPC_CLASS)` 分支，
   加载时报 `Unknown symbol tcpc_dev_get_by_name`——`tcpc_class.ko` 不发货，发货还会拖进不存在的 `pd_dbg_info`。本板无 Type-C/TCPC。
13. **BTF / bpfloader**：Android 17 `/system/bin/bpfloader` 是 Rust+libbpf-rs CO-RE，
   缺 `/sys/kernel/btf/vmlinux` 时 `libbpf: kernel BTF is missing ... was CONFIG_DEBUG_INFO_BTF enabled?`，
   **整个对象 abort** → `timeInState` 15 个 map 全丢，`dumpsys batterystats --checkin` 没有 `,l,ctf,` 行、`pwi,cpu,0,0,0,0`。
   代价实测：`.BTF` 段 4,235,278 B 常驻、`Image.gz` +~1.36MB、`boot.img` 余量 2,011,136 B → ~650KB。
   注：per-uid user/system CPU 时间不受影响（走 `/proc/uid_cputime`）。
14. **`disable-unused` 两次硬件事故**（`mt6765-disable-unused.dtsi`）：整表开 → 显示 CRTC 注册不上，
    `hwcomposer.mt6765.so` 解空指针 `DrmModeCrtc::getPlaneNum()+0`，`SIGSEGV fault addr 0xe58`，
    composer 崩溃循环 → SurfaceFlinger 无限重启 → SystemUI 起不来；GPU 一直正常（PowerVR GE8320 GLES 3.2 上下文正常）。
   只留 `camsys/imgsys/vcodecsys + pd-vdec` → `cmdq_timeout_handler → cmdq_util_dump_smi →
   mtk_smi_dbg_hang_detect → mtk_emidbg_dump`（spinlock，~1ms 间隔，350s→748s 不停），
   `rcu_preempt kthread starved for 84045 -> 131310 jiffies`，USB 能枚举但 system_server 永不注册。
   根因是 CAM/ISP 是 DIS 的子域、共享 SMI 总线，`pm_runtime_get/put` 动的是**总线保护**不是电源状态。
   两个 `.ko` 已从 `BoardConfig.mk` 移除，整个节点 inert；"The power win was never quantified -- do not retry by this route"。
15. **时钟双注册**：`COMMON_CLK_MT6765` 的 `of_match_clk_mt6765[]` 已覆盖 audsys/camsys/imgsys/mipi0a/mmsys_config/vcodecsys，
   再开独立的 `COMMON_CLK_MT6765_{AUDIOSYS,CAMSYS,IMGSYS,MIPI0ASYS,MMSYS,VCODECSYS}` 会**双重注册 of_clk provider**；
   mmsys 那次还会把 `clk-mt6765-mm.c`(`mediatek,mt6765-mmsys`) 绑到 `dispsys_config@14000000`，
   而那正是 `mtk_drm_drv.c` 要的节点 → **显示直接坏**。`GCESYS` 连源文件都没有。`MFGSYS` 是真独立驱动（`mediatek,mfgcfg`），GPU 需要，保持 `=m`。
16. **LPM 与 SPM 冲突**：`MTK_SPM_V0` 与 `mtk-lpm.ko` 都导出 `mtk_lp_sysfs_entry_func_create`
    （`spm/common/mtk_idle_fs/mtk_lp_sysfs.c:30` vs `lpm/mtk_lpm_fs/`）→ `FATAL: modpost ... exported twice`。
    树内 LPM 平台全是 6983/6893/6879/6895/6855/6789，**没有 MT6765**，`mtk-lpm.ko` 是死重量 → 关掉。
    SPM 的 idle 路径调 `mt_power_gs_t_dump_sodi3/dpidle/suspend`，在 `power_gs_v1/` 后面 → 配 `MTK_POWER_GS_LEGACY_V2`。
17. **modem 不存在**：SPM 的 sleep/suspend 调 CCCI 三个符号（`mtk_sleep_init.c:36-43`、`common_v0/mtk_spm_suspend.c:313,325`），
    没有 modem 就没有 `ccci_set_spm_mdsrc_cb`/`exec_ccci_kern_func_by_md_id`/`mdpm_register_md_status_cb` →
    `MTK_INTERNAL_SPM: Unknown symbol ... (err -2)`，所以 `MTK_MDPM_LEGACY`/`MTK_ECCCI_DRIVER`/`MTK_CCCI_DEVICES` 都关。
    同理 `MTK_MDDP_SUPPORT` 关（gen4m `wlan/core/gen4m/Makefile:549` keys off 它，会拉 `mddp_drv_attach`/`mtk_ccci_register_md_state_cb`）。
18. **connectivity 平台泄漏**：6833/6855 从 `mgk.config`/`entry_level.config` 漏进来会把 `mt6833.o`+`mt6855.o`
    塞进 `wmt_drv.ko`，`mt6833.c:2130` 调 `get_smem_phy_start_addr()` 拖进 `ccci_md_all` 依赖链 →
    关 `MTK_COMBO_CHIP_CONSYS_6833/6855`（`mt6765.o` 由 `CONNSYS_PLATFORM` 无条件加入）。
19. **传感器判断反了**（代价：一次完整 bring-up 弯路）：早期注释断言"有 `reg` 属性就是 AP-direct"，**这是错的**。
    `alsps@48`/`gsensor@18`/`gsensor_1@26` 在 stock DTBO 里确有 `reg`（`stock_dtbo.0.dts:1262-1281`），
    但 stock 4.19 的 `CUSTOM_KERNEL_ALSPS` 没开，那三个 i2c client **在 stock 上也是 unbound** 的
    k65v1 EVB 参考板残留；`i2cdetect -y -r 1` 只有 0x0c 应答。真实器件是 i2c1 0x0c 的 **AF6133E** 磁力计
    （PID 0x68，`i2cget -y 1 0x0c 0x00` 读到 0x68 = `AF6133E_PID`，`af6133e.h:33`）和 **QMI8658** 加速度+陀螺，
    后者是 **SPI 接在 SCP 上**，AP 完全够不到。传感器是 SCP 托管，不是 AP-direct。
    另：5.10 的 `stk3x1x.c:3296` `client->addr = *hw->i2c_addr;` 因 `anvil.dts` 缺 MTK cust 属性而为 0 →
    访问 slave 0x00，dmesg 里 "addr: 0, transfer ACK error"。
    每个 hub 需要**类符号 + hub 符号**两个都开，只开一个会静默不编译。
20. **传感器栈字符串陷阱**：`drivers/misc/mediatek/Makefile:104-108` 用
    `ifeq ($(subst $(quote),,$(CONFIG_MTK_SENSOR_ARCHITECTURE)), 1.0)` 选栈，该符号是**字符串**、默认 `"dummy"`
    （`mediatek/Kconfig:298`）→ 不设就进 `sensor/`（2.0/SCP 栈）而非 sensors-1.0，一个 sensor 对象都不编，
    于是 `/dev/hwmsensor`、`/dev/m_*_misc`、`/dev/sensorlist` 全缺，三个 i2c client unbound（i2c-core 按 DT 节点建 client，与驱动是否存在无关）。
21. **SVS/EEM 三个修复**（2026-08-17 实测：CPU OPP 按 efuse 重标定，L 簇 2.2GHz 从 1.2000V 降到 0.9875V，-212mV；
    1.75GHz 从 0.850V 到 0.78125V；动态功耗 ~V²，顶部 OPP 约省 32%）：
    (1) `ppm_v3/inc/mtk_ppm_platform_6765.h` 在头文件里定义 **weak 函数体**，GKI 2.0 下每个包含它的模块各链一份返回 0 的副本，
    不导入真实导出符号 → EEM 读到 Vproc=0，`volt_2_eem(0)=0x0068DB3C` 永远不等于 VBOOT `0x30`；
    (2) `eem_v2/common_v2/mtk_eem.c` 用 `ppm_v3` 助手覆盖了 ptpod fix-index 回调，该助手分支在被打桩的
    `mt_cpufreq_get_cpu_level()` 上 → 死钉 850mV 而非 VBOOT 的 800mV；
    (3) 5.10 移植把 EEM IRQ 翻成 `IRQF_TRIGGER_HIGH`，而 4.19 与 `mt6765.dts` 都是 LOW → 处理函数永远看不到真实断言。
    依赖链四个都要：`MTK_PTPOD_LEGACY` → thermal 的 `tscpu_get_temp_by_bank`、upower 的
    `upower_update_volt_by_eem`（`#if 1` 未加守护）、`mt_spower_get_leakage`、以及 PPM。
22. **slab 破坏猎 bug 的教训**：`SLUB_DEBUG_ON` 会**掩盖**这类 bug（freepointer 移出对象体，小越界不再落到 freelist entry）；
    全 236 个 cache 强制 `validate` 干净也不证明什么；`DEBUG_OBJECTS{,_FREE,_TIMERS,_WORK,_RCU_HEAD}`+`DEBUG_LIST` 干净
    → 不是 freed-with-armed-timer/queued-work/list；`KFENCE` 1ms 采样 16383 对象池从未命中；
    **KASAN 装不下**（见 5）。真正有效的是**硬件上二分 + 用 ≥9 次启动测比率**（故障率约 55%，单次干净启动毫无意义，
    这个错误曾毁掉整轮二分）。根因：accdet "Headset Jack" 注册与 accdet 已激活的 threaded IRQ 竞争
    （`sound/soc/mediatek/common_int/mtk-soc-machine.c`）。诊断选项最终全部回退，**不得出货**。
23. **accdet / PMIC 族冲突**：全树没有 `CONFIG_SND_SOC_MT6357` 符号、也没有 `sound/soc/codecs/mt6357.c`，
    只有 `SND_SOC_MT6357_ACCDET`（`sound/soc/codecs/Kconfig:1862`）；真 codec 是 `CONFIG_SND_SOC_CODEC_MT6357`（编 `sound/soc/mediatek/codec/`）。
    留一行 `SND_SOC_MT6357` 会被 olddefconfig **静默丢掉**，读起来像开了第二个 codec。
24. **`MTK_CM_MGR_MT6765` 关**；`MEDIATEK_CPU_DVFS` 必须显式开：MT6765 驱动本就在树内但没编
    ——它的 Kconfig 依赖 `MEDIATEK_CPU_DVFS`，未设时 kconfig 把子符号整个丢掉，设备**完全没有 cpufreq policy**。
    MT6765 的 CPU DVFS 是 SSPM-hybrid，`cpufreq_v2/src/Makefile:89-91` 选 v0 IPI API（`-DUSE_SSPM_VER_V1`）；
    V3 是 SCMI/6789 变体，`sspm/v3/sspm_helper.c:158` 要 `mbox_share` reg-name，`mt6765.dts` 没有 → 无法 probe。
    `MTK_TINYSYS_MCUPM_SUPPORT` 也必须关（MT6765 无 MCUPM；`USE_SSPM_VER_V1` 下 `mtk_cpufreq_hybrid.c:1039` 走 MCUPM 分支，
    而 `:50-63` 只在 V1/V2 未定义时才包含 `mcupm_ipi_id.h` → 编译失败）。
25. **相机不存在**：唯一光学件是 VL53L4CD ToF。`mgk.config:250` 留 `MTK_IMGSENSOR=m` 且 `:252` 是 MT6853 平台变体（根本不是这 SoC），
    从未有 imgsensor `.ko` 发到 `/vendor/lib/modules` → 关掉，让板子事实显式化。
26. **boot.img 余量**：加 zram 前 647,168 B，"CHECK IT after building"；加 BTF 后从 2,011,136 B 降到 ~650KB（32MiB 分区）。
27. **hung task**：`DETECT_HUNG_TASK=y` 只打印不动作（`hung_task_panic=0`），设备卡死只能长按断电，还毁掉 ramoops；
    eMMC 超时曾让 `zygote64` 永久 D 状态。运行时超时实际 720s（`CONFIG_DEFAULT_HUNG_TASK_TIMEOUT=120` 被抬高），
    长超时也不排除误报（SSPM CPU-DVFS log receiver 曾在健康设备上触发，已改为 interruptible wait）→
    **任何新 vendor 线程不得在 D 状态空闲**。刻意不开 `SOFTLOCKUP_DETECTOR`（每 CPU 周期 watchdog 定时器正是刚移除的唤醒源）。
28. **看门狗**：`/dev/watchdog` 交给 AOSP `watchdogd`，`NOWAYOUT` 让守护进程丢失就重启；
    `watchdog_stop_on_reboot()`/`mtk_wdt_suspend` 走 `ops->stop()` 直接调用，不受 nowayout 影响；
    `SYSFS` 只为 `bootstatus`（判断是看门狗复位还是长按断电）。
29. **`mTK_SWPM`/`MMINFRA`/`FREQ_HOPPING`** 作为前述关闭项的消费者一并关掉。
30. **`MTK_VOW_SUPPORT`、`MTK_CONN_SCP`、`MTK_SCP_AUDIO`、`MTK_IMGSENSOR`** 关；`MT6853` 变体 `MTK_IMGSENSOR` 结构相同。

---

## 5. 从"能启动"到"能用"：仍未完成项

`todo.md` 已从仓库移除，以下按代码内注释反推（带 ★ 的是明确"还没签字"的）：

1. ★ **SVS/EEM**：三个修复已做在树内，但 `mediatek_eem.ko` **刻意不进 modprobe 清单** ——
   "load it by hand so a hang costs a reboot, not an unbootable image"。需手动 insmod 验证后才敢上电即加载。
2. ★ **MCDI / 深层 idle**：`MTK_SPM_V0`+`MEDIATEK_MCDI`+`MEDIATEK_CPUIDLE` 三个 `=m`，
   注册后不重启即可 insmod 试；但这属于两步：先验证不挂，再谈 idle 省电。stock 83% idle 在 MCDI，本机 0%。
3. ★ **传感器栈待签字**：`I2C_CHARDEV` 明写 "Keep it until the sensor stack is signed off"；
   QMI8658 在 SCP 上、AP 够不到，`sensorhub/nanohub` 链路需实机验证 `m_acc_misc`/`m_gyro_misc`/`m_mag_misc`。
4. ★ **LTO / CFI**：`LTO_NONE=y` 是钉住的已知good；原文 "turning LTO/CFI on is worth doing, but as its own change
   with its own hardware verification" —— 会换 vermagic/KMI，并使树外 MTK 驱动常被 CFI 拦。
5. ★ **SPM 无可用变体**：`scp_dvfs.c` 里留了 **weak stubs**，"no buildable SPM variant satisfies this driver on MT6765"。
6. ★ **boot.img 余量**：zram + BTF 之后要复测（余量从 2.0MB 降到 ~650KB）；KASAN 这条路被 33MB 分区彻底堵死。
7. **无相机**（设计上就没有）；**USB host** 受 `wusb3801x` ROLE strap 未接影响，可能静默不可用；
   **充电温度/占空比**归因已纠正：由充电电流决定，不是 idle 电流（2026-08-13 测）。
8. **"MB 级省电"类优化**：`disable-unused` 路线被两次硬件事故否决，"The power win was never quantified --
   do not retry by this route. If it is wanted, disable the camera/ISP devices outright"。

---

## 6. 附：抓取脚本

`_fetch.ps1`（本目录）：`param(Path, OutName, Dest)`，用 `curl/8.5.0` UA 取 `?format=TEXT`，
base64 解码、去 BOM、原样写字节，打印 `OK|字节数|路径|sha256 前12|行数` 或 `MISS|状态码|路径`。
日志追加到 `_fetch.log`。复查用：`& _fetch.ps1 -Path 'arch/arm64/configs/' -OutName 'x.listing.txt'`。
