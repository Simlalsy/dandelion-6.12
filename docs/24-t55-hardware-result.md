# T55 真机结果：SCPSYS 探针定位到 mfg 总线保护的空 regmap（2026-12-20）

## 结论

**T55 证明了 T54 新增的时钟补齐后，SCPSYS 的 DPY、DISP、ISP、CAM、VCODEC、IFR、MFG_ASYNC 等电源域都能依次执行到上电完成；真正的故障点是随后处理 `mfg` 域时，`scpsys_bus_protect_clear()` 向空的 `pd->infracfg` 调 `regmap_write()`，触发内核 NULL 指针 Oops。** 这不是寄存器写挂死，也不是 T47 那种无日志停住；日志已给出完整调用栈。

根因与离线修复方向明确：ACK 6.12 的 `mtk-pm-domains.c` 从**每个 domain 子节点**读取旧式属性 `mediatek,infracfg`，但 mt6765.dtsi 中带 INFRA 总线保护配置的 MD1、CONN、MFG 三个域没有该属性（顶层 `spm` 只有新式 `access-controllers = <&infracfg>`）。T55 在 `mfg` 上通电后释放总线保护时 `pd->infracfg == NULL`，导致崩溃。已开始离线准备只补这三个 DTS 引用的 T56，尚未刷入。

## 授权与实际恢复方式（重要更正）

- 用户在 T55 离线候选完成后明确选择“授权测试 T55，我可手动恢复”。
- **用户反馈：T55 上机后设备反复重启，最后由用户手动长按回到 recovery。** 工具侧在 106.6 秒轮询看到 recovery，只是手动恢复后的检测时刻，**不能解释为设备自行稳定恢复或自动回滚**。日志显示的崩溃会导致内核 panic；`ro.bootreason=reboot_longkey` 与手动长按恢复一致。此前会话文字中“自行回到 recovery、无需手动按键”的表述错误，以本条和用户反馈为准。
- 多次重启期间 expdb 可能被后续循环覆盖；下面保存的是回连后抓取的原始镜像和其中可解码的一份崩溃日志，不把轮询时长当作单次启动耗时或自动恢复时间。

## 写机前基线与候选

- 写入前设备 `EEV845AA9LBQ8X85`，`recovery`，adbd root；原厂三分区哈希为已知基线：`boot` `70b75d62…3bbaa80721`、`recovery` `4d39e59f…bd551`、`vbmeta` `0038b749…a606`。
- 本次重新备份 `/dev/block/by-name/boot` → `out/pre-t55-boot.img`，67,108,864 字节，SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`，与设备原厂哈希一致。
- T55 候选 `out/boot-t55-scpsys-probe-diag.img`：11,091,968 字节，SHA-256 `545d3b474215daf951c4ea689d68e94e5a7dc1b330f34dd11a91d04013f89fdd`；设备 `/tmp/t55-boot.img` 哈希一致。
- 写入块数按实际大小重新计算为 **5,416** 块（11,091,968 / 2,048 = 5,416，余数 0）；离线文档最初写成 5,415 是笔误，正确已用值为 5,416。只执行 `dd if=/tmp/t55-boot.img of=/dev/block/by-name/boot bs=2048 count=5416 conv=fsync; sync`，设备 `dd_rc=0`，写入 11,091,968 字节。
- 回读前缀哈希等于候选 `545d3b47…13f89fdd`；完整 boot 分区哈希（含旧尾部）为 `6065e96245a848d866bf075e4b41a6ead1468f96352b673d218a518c91037f2f`。`recovery`/`vbmeta` 仍为原厂哈希。

## 取证与还原

- 用户手动恢复到 recovery 后，工具读到 `ro.bootmode=recovery`、`ro.bootreason=reboot_longkey`；`/sys/fs/pstore` 为空；`boot` 仍是写入后的 `6065e962…1037f2f`，保护分区不变。
- 拉取 `out/expdb-after-t55.bin`：20,971,520 字节，SHA-256 `2706664d23d0873e4e709785bb2eb4a9bb3ca5775bf152eaebf959b157e2d256`。
- 解码 `out/t55-kernel-log.txt`：29,676 字节，362 行；banner `#67 SMP PREEMPT Sun Dec 20 12:03:45 CST 2026`。LK 记录 `kernel real kernel_sz=0x00a72570`（10,954,096 = T55 Image.gz 大小），证明 T55 实际加载运行。
- 取证后立即推送本次备份并完整还原原厂 boot，`dd_rc=0`。最终设备 `ro.bootmode=recovery`，`boot` `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`；`recovery` `4d39e59f4585e7bbfc846631ccb45b5bb116a2d551744c3e89f6560f484bd551`；`vbmeta` `0038b749ffee172a32bdb03e52804ba4507ce072cac36f9a63d5adfa7c76a606`。设备已安全回到原厂 boot/recovery。

## 真机日志：探针按域推进

探针前缀均由 `mtk-power-controller 10006000.clock-controller:power-controller:` 输出，关键时间线：

| 域（DTS 顺序） | 观察到的最后状态 |
|---|---|
| `md1` id0 | 只读检查，KEEP_DEFAULT_OFF；`added md1` |
| `conn` id1 | 只读检查，KEEP_DEFAULT_OFF；`added conn` |
| `dpy` id2 | `power_on enter → clocks_ready → pwr_set_begin → pwr_set_done → pwr_ack_ret=0 → sram_ready → power_on done → added dpy` |
| `disp` id3 | 同样完整 power_on，`pwr_ack_ret=0`，`added disp` |
| `isp` id5（DISP 子域） | 完整 power_on，`pwr_ack_ret=0`，`added isp` |
| `cam` id9 | 完整 power_on，`pwr_ack_ret=0`，`added cam` |
| `vcodec` id10 | 完整 power_on，`pwr_ack_ret=0`，`added vcodec` |
| `ifr` id6 | 完整 power_on，`pwr_ack_ret=0`，`added ifr` |
| `mfg_async` id8 | 完整 power_on，`pwr_ack_ret=0`，`added mfg_async` |
| `mfg` id4（MFG_ASYNC 子域） | `power_on enter → clocks_ready → pwr_set_begin → pwr_set_done → pwr_ack_ret=0 → sram_ready`，此后无 `power_on done`，直接 Oops |

这些真实结果推翻了“T47 可能卡在 DPY 上电或拿不到 mmsys 时钟而无限挂起”的先前假设：在 T54 时钟已补齐的 T55 中，DPY/DISP/ISP/CAM/VCODEC 上电均返回成功，日志探针本身也不导致挂起。T47 的确切停点仍是历史问题，不能把 T55 的 Oops 说成 T47 根因；但 T55 找到了 SCPSYS 在现有 6.12 驱动/DTS 组合下真实且可复现的代码缺陷。

## 崩溃现场与代码根因

- `T55: mfg sram_ready` 后出现 `Unable to handle kernel NULL pointer dereference at virtual address 0000000000000224`，`Internal error: Oops: 0000000096000005 [#1] PREEMPT SMP`；CPU1 PID1 `swapper/0`，未 tainted。
- `pc : regmap_write+0x14/0x7c`，`lr : scpsys_bus_protect_clear+0x6c/0x16c`；`x0 = 0`（map 参数为 NULL）；`x1=0x2a4`、`x2=0x600000`，正是 `BUS_PROT_WR_IGN(INFRA, BIT(25), ...)` 对 MFG 的写。调用栈：`regmap_write → scpsys_bus_protect_clear → scpsys_bus_protect_disable → scpsys_power_on → scpsys_add_one_domain → scpsys_add_subdomain → scpsys_probe → … → scpsys_pm_domain_driver_init`。随后 panic (`Attempted to kill init! exitcode=0x0000000b`)。
- ACK 6.12 中 `scpsys_bus_protect_get_regmap(pd, bpd)`：非 SMI 的组件返回 `pd->infracfg`。`scpsys_add_one_domain()` 用 `syscon_regmap_lookup_by_phandle_optional(node, "mediatek,infracfg")` 给 `pd->infracfg` 赋值；当前 MT6765 dtsi 的 domain 子节点没有该属性，故为 NULL。
- 当前 `mt6765-pm-domains.h` 给 MD1、CONN、MFG 三个域写了 `bp_cfg = { BUS_PROT_WR_IGN(INFRA, …) ... }`。MFG 是第一个走到 `scpsys_bus_protect_disable()` 的带 bp_cfg 域，所以率先崩溃；其他带 bp_cfg 域若以后上电，同样会缺映射。
- 参考 `refs/rabbit-r1/drivers/pmdomain/mediatek/mtk-pm-domains.c` 已改造成新式 `access-controllers`/bus_prot_blocks 模型，故它能使用当前 dtsi 的 access-controllers；ACK 6.12 原驱动不带该支持。最小编译兼容修复是给旧驱动所需三个 DTS 域补 `mediatek,infracfg = <&infracfg>;`，无需引入 rabbit 的 1,000+ 行驱动重构。
- 对照 ACK `mt8183.dtsi` 多个 domain 正是逐个写 `mediatek,infracfg = <&infracfg>;`；MT6765 `infracfg: clock-controller@10001000` 已 compatible `"mediatek,mt6765-infracfg", "syscon"`，可作为 phandle 取 regmap。

## 下一步 T56（离线准备中，尚未刷入）

仅在一次性构建树 `arch/arm64/boot/dts/mediatek/mt6765.dtsi` 给 `MT6765_POWER_DOMAIN_MD1`、`_CONN`、`_MFG` 三个节点补 `mediatek,infracfg = <&infracfg>;`，与 `out/mt6765-t55.dtsi` 的差异只有这三行。保留 T55 探针便于确认真实 probe 成功；新内核与 boot 候选完成离线验收后记账，**真机测试须另行取得用户授权**。预期若修复有效：`T55: mfg power_on done`、`added mfg`、嵌套 `mfg_core0` 成功、最后 `scpsys provider added`，随后 T54 已绑定的时钟/SMI 继续探测，观察 M4U 是否解除 deferred。
