# Anvil（MT6765/MT6762 同族）移植材料抓取摘要

## 一、抓到（`E:\9a\kernel\refs\anvil\`，字节）
`build.config.anvil` 5856、`anvil_defconfig` 1395、`gki_defconfig` 17908、`mt6765_device.config` 43721（835 行）、`mgk.config` 21 与 `entry_level.config` 42（**均为符号链接**）、`mgk_64_k510_defconfig` 19875、`k65v1_64_bsp_k510`/`k62v1_64_bsp_k510` 8591/8739、`anvil.dts` 66530、`cust_mt6765_msdc.dtsi` 8043、`mt6765-disable-unused.dtsi` 11151、`mt6765.dts` 140075、目录列表 5412/2059/16378。
**404**：`todo.md` 及 22 个候选名（master、4.19 均无）；`README.md` 是 ACK 原文非项目文档；`device/mediateksample/mt6762_l32_tf/` 与整个 `device/` 不存在（纯 ACK 树）。但注释 5 处引用 todo.md（msdc pinmux、SVS/EEM、P0 充电、slab），说明已被移除。

## 二、配置策略
`gki_defconfig` → `mgk.config`(→mgk_64_k510_defconfig，MTK 平台/connectivity/GPU DDK) → `entry_level.config`(→kernel/configs/) → `mt6765_device.config`（唯一设备增量）。要点：不在 build.sh 里逐个展开 fragment，而在 `PRE_DEFCONFIG_CMDS` 中一次 `merge_config.sh -m` 合并四个再 `olddefconfig`——逐个展开时 Kbuild 每步重解依赖，会丢 `"mt6765"` 字符串值、误开 LTO/CFI、潜入 `DEVAPC_ARCH_MULTI=m`（modpost: `register_devapc_vio_callback` exported twice）。

## 三、模块化
`=y` 进 Image：`LTO_NONE`、`WUSB3801X`、`I2C_CHARDEV`（否则无 `/dev/i2c-*`）、`CFG80211`（gen4m 依赖）、`ZRAM`+`ZSMALLOC`（避开 modprobe 与 swapon_all 竞态）、`SND_SOC_NEW_ARCH`、`SHA1_ARM64_CE`（verity 早于 /vendor）、`DEBUG_INFO_BTF`、SCP CM4、nanohub 全族。
`=m` 落 `/vendor`（vendor_dlkm）：`DRM_MEDIATEK`+MMSYS+CMDQ+IOMMU+SMI+`PANEL_ICNA3311`、CST816D 触摸、MT6357 电池/调压/充电类型、`HL7005`、CPU_DVFS、MCDI、SPM_V0、`OZOBOT_GPIO/CHARDEV/TOF`、BTIF/COMBO。GPU 走 `EXT_MODULES` 出 `pvrsrvkm_mt6765.ko`；vendor_boot 不放 `.ko`。

## 四、坑（原文术语）
1. `mediatek,msdc` 用 AUX2 路由，pinmux 必须显式给——"do not rely on preloader pin state"（`hs400_tune` 本树未出现）。
2. 禁 `CHARGER_MT6357`：真路径是 `HL7005`(i2c6@0x6a)；MT6357 装上 CHG_EN=1/ICHG=1000mA 却不走电流，还抢 `primary_chg`。
3. `mtk_spk_get_type` 被 SMART_PHONE 与 common_int 同时 `EXPORT_SYMBOL` → exported twice；`devapc` 同理。
4. `KASAN`：Image.gz 16.3→20.7MB，boot.img 37894144 对 **33484800（33MB）** 分区装不下；`KASAN_HW_TAGS` 在 A53 上 INERT。
5. MCDI：DT `entry-latency-us` 3s 让深层 idle 全废，手改 latch 会在 ~2.086s 硬挂，须由 `mtk_mcdi_state.c` 运行时改写。
6. `wusb3801x` ROLE strap 未接 → 可能 sink-only，USB host 静默失效。
7. `AUDIO_DSP=m` 令 OFFLOAD dai_link 引用不注册的 driver → 无 soundcard；CST816D 不导出 tpd_enter_tui。
8. `disable-unused` 两次事故：整表开→composer SIGSEGV 崩溃循环；只留 camsys/imgsys→CMDQ 超时+SMI dump 饿死 RCU。

## 五、还差什么
`mediatek_eem.ko` 出货但刻意不进 modprobe（先手动 insmod）；MCDI/SPM 仍需 insmod 试（`scp_dvfs.c` 留 weak stubs）；传感器栈待签字（`I2C_CHARDEV` 为诊断保留，QMI8658 在 SCP 上）；LTO/CFI 待独立变更+硬件验证；zram 与 BTF 后 boot.img 余量 2.0MB→~650KB 需复测；无相机。
