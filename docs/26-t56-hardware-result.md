# T56 真机结果：SCPSYS 完整注册，SMI/LARB/M4U 全部绑定（2026-12-20）

## 结论

**T56 的修复成功了，且这次不是 T55 那种内核空指针崩溃。** 真机上 `#68` 内核运行到 SCPSYS 探针输出 `scpsys provider added`，`mfg` 与嵌套 `mfg_core0` 均完成上电并注册；此后 M4U 成功绑定四个 SMI LARB，SMI common、四个时钟驱动也全部绑定，诊断结束时 `/sys/kernel/debug/devices_deferred` 为 **0 行**，完整诊断走完 `records=643`。

设备仍有“反复重启”的实际现象：按用户反馈，T56 再次不断重启，最后由用户手动长按回到 recovery。日志给出了清楚的解释方向：**T56 本身没有报错退出，而是诊断 ramdisk 的 PID 1 按设计打印 `9999 DONE ... exiting-pid1` 后正常退出，内核因此触发 `Attempted to kill init` panic；boot 分区里仍是 T56，每次重启都再次运行同一诊断并退出，形成循环，直到用户手动恢复到 recovery。** 这与 T55 在 `mfg` 驱动探测中途 NULL Oops 是根本不同的阶段。复测仍应视为有风险的手动恢复实验，不能宣称自动稳定恢复。

用户同时观察到：**T56 期间出现与之前类似的黑屏，但背光仍亮。** 本次日志确有好消息也有关联线索：SCPSYS 注册完成后，首次看到 `isp`、`vcodec`、`cam`、`disp` 域在运行时被成功关断（`power_off done`、`ack_ret=0`）。时间上这与 device power management 正式生效吻合，可能解释“屏幕黑但背光仍亮”（显示域被关、Linux 尚无 DRM/背光控制去关闭由 LK/PMIC 点亮的背光）；这是与现象的合理关联，尚未通过显示输出/背光硬件测量证实。设备已经还原原厂 boot，但仍停在 recovery、未重新正常启动到原系统；屏幕状态请以用户在设备上的实际观察为准，不能把日志成功等同于显示正常。

## 授权、基线与实际恢复方式

- 用户明确选择“授权测试 T56”。写入前设备为 recovery，`ro.bootreason=reboot_longkey`；三分区为原厂已知哈希，pstore 空。
- 重新从设备备份 `/dev/block/by-name/boot` → `out/pre-t56-boot.img`，67,108,864 字节，SHA-256 `70b75d62ba2b10624f5bd57f6399a5a1dcebdf2fc7b84202c2fc0e3bbaa80721`，与设备原厂 boot 一致。
- T56 候选 `out/boot-t56-scpsys-infracfg-diag.img`：11,091,968 字节，SHA-256 `f50d19a0b1bfa38d5088ac35b3703b585bad3d16e514f0228ccd7e09c40c61d4`；设备 `/tmp/t56-boot.img` 哈希完全一致。写入前再次通过 boot/内核静态验收。
- 用户反馈：T56 启动后设备反复重启，最后由用户手动重启至 recovery；并观察到之前类似的黑屏、背光仍亮。工具侧 118.9 秒只是轮询到手动恢复后 recovery 的时间（`adb reboot` 12:11:45.882 起，12:13:44.822 见 recovery），**不是自动回连耗时或自动回滚证据**。日志中的 `reboot_longkey` 与手动恢复相符。
- 手动恢复后立即取证：`ro.bootmode=recovery`、`ro.bootreason=reboot_longkey`、`/sys/fs/pstore` 为空；设备 boot 仍是 T56 写入后的哈希。然后才还原；最终 boot 恢复原厂 `70b75d62…3bbaa80721`，recovery `4d39e59f…484bd551`，vbmeta `0038b749…7c76a606`，写后读回一致。

## 原样记录用户观察：黑屏但背光仍亮

用户原话（消息 m02429）：**“设备反复重启，已被我手动重启至rec，且出现了之前一样的黑屏情况，但被背光仍有”**。这里仅记录用户观察，工具没有摄像或背光测量，不能把“看到文字”当作已被工具直接验证的视觉事实。本次日志新增的证据和可能解释见下文“运行时关断”；是否是先前 T47 黑屏同一原因仍未证实，至少当前有明确的 genpd 关断事件可对照。

## 写入与取证

- 仅写 boot 覆盖的 5,416 个块（11,091,968 / 2,048 = 5,416）：设备 `dd if=/tmp/t56-boot.img of=/dev/block/by-name/boot bs=2048 count=5416 conv=fsync; sync`，`dd_rc=0`，写入 11,091,968 字节。
- 回读前缀 SHA-256 精确等于候选 `f50d19a0…9c40c61d4`；完整 boot 分区（含旧尾部）哈希 `f8a7ead6c8cac091bd7ad6e44e11da98ba56ea75f489cd0f36efd61c74828239`；recovery `4d39e59f…484bd551`、vbmeta `0038b749…7c76a606` 未变。
- 用户手动恢复到 recovery 后，拉取 `out/expdb-after-t56.bin`：20,971,520 字节，SHA-256 `15a2ef4de4ced6343bfa6b322b1b1b2d41265ac239300428e956f7892d925d95`。
- 立即推送本次备份并还原原厂 boot，`dd_rc=0`；最终设备 boot `70b75d62…3bbaa80721`、recovery `4d39e59f…484bd551`、vbmeta `0038b749…7c76a606`，均为原厂哈希；设备在 recovery。
- 从 expdb 解码 `out/t56-kernel-log.txt`：117,206 字节，1,056 行；banner `Linux version 6.12.97-gf9211ef4472f-dirty ... #68 SMP PREEMPT Sun Dec 20 12:10:21 CST 2026`。LK 记录中包含新内核大小 `0x00a72537` = 10,954,039 字节，正好等于 T56 Image.gz；还保留前次 `0x00a72570`(T55) 与 recovery `0x00d4368d` 的历史记录。expdb 是回连后保存的最近可见一轮日志，不代表循环中每一轮都单独取证。

## 真机证据一：T56 修复了 T55 的空 regmap 并完成全部 SCPSYS 探测

所有前缀为 `mtk-power-controller 10006000.clock-controller:power-controller:`。与 T55 对照：

- T55：`mfg ... sram_ready` → `regmap_write` NULL Oops，无 `mfg power_on done`、无 provider 注册、无 M4U/SMI 绑定。
- T56：`mfg pwr_ack_ret=0 → mfg sram_ready → mfg power_on done → added mfg`（0.345–0.348 s）。
- 随后嵌套 `mfg_core0`：`power_on enter → clocks_ready → pwr_set_begin → pwr_set_done → pwr_ack_ret=0 → sram_ready → power_on done → added mfg_core0`（0.351–0.360 s）。
- 0.361397 s：**`T55: scpsys provider added`**。之前 DPY、DISP、ISP、CAM、VCODEC、IFR、MFG_ASYNC 已经完成上电注册。
- 日志中不再有 `Unable to handle kernel NULL pointer dereference`、`Internal error: Oops` 或 BUS_PROT 相关错误。新增的三条 `mediatek,infracfg` phandle 被证明真正进入了运行时使用的 32,157 字节 DTB，且被 ACK 6.12 旧式驱动正确消费；无需移植 rabbit 的新 genpd 驱动。

## 真机证据二：genpd 运行时关断首次实际执行（与黑屏/背光观察的可能关联）

provider 注册后、用户态诊断启动前，驱动回调出现 T55 从未到达的新日志：

| 域 | 运行时日志结果 |
|---|---|
| `cam` | `power_off enter → bus_protect_done → sram_off_done → power_off ack_ret=0 → power_off done` |
| `isp` | 同样完整 `power_off done`，`bus_protect_done`、`sram_off_done`、`ack_ret=0` |
| `vcodec` | 同样完整 `power_off done`，`bus_protect_done`、`sram_off_done`、`ack_ret=0` |
| `disp` | 0.473011 `power_off enter → bus_protect_done → sram_off_done → power_off ack_ret=0 → power_off done` 0.486151 |

也就是说，SCPSYS genpd 不只是“绑定成功”或只探测上电，它在真机上已实际执行了一批成功的总线保护/关断 ack。随后内核打印 `clk: Not disabling unused clocks`、`PM: genpd: Not disabling unused power domains`；这不与前面各域已由驱动 sync_state 关闭相矛盾，前者是禁用时钟/域清理阶段，后者是更早的消费者同步回调。日志未见 `mfg`/`mfg_core0` 被关断（仍为默认开启/被内核使用状态）。

这可能直接解释用户看到的“黑屏、背光仍亮”：以前 SCPSYS 根本不工作，DPY/DISP 等状态主要由 LK 留存；T56 让 Linux 第一次真正关掉当前无消费者使用的 DISP/ISP/CAM/VCODEC 域，显示管线被断电；而本阶段没有启用的 DRM 显示驱动和背光框架，无法同时关闭 LK 留下的背光，所以外观是黑屏且有背光。**这是基于日志时序和驱动状态的合理假设，不是已证明的因果。** 后续若加入真正 DRM/背光或给显示域正确的消费者，现象可能改变；当前不以“能看到画面”作为 T56 验收，T56 验收是 SCPSYS/SMI/M4U 驱动层成功。

## 真机证据三：四个时钟之后，SMI/LARB/M4U 全部绑定

- 0.499–0.502 s 内核直接打印四条：`mtk-iommu 10205000.m4u: bound 14003000.memory-controller (ops mtk_smi_larb_component_ops)`，并绑定 `17010000.memory-controller`、`15021000.memory-controller`、`1a002000.memory-controller`。M4U 的 component master 收齐所有 LARB 后才 bind，证明 SCPSYS 提供域后 SMI LARB 真正 probe 成功。
- `/proc/device-tree`/诊断平台摘要：`10205000.m4u -> mtk-iommu`；`14002000.smi_common -> mtk-smi-common`；`14003000/17010000/15021000/1a002000.memory-controller -> mtk-smi-larb`；`14000000 -> clk-mt6765-mm`、`15020000 -> clk-mt6765-img`、`17000000 -> clk-mt6765-vcodec`、`1a000000 -> clk-mt6765-cam` 全部 bound。
- `T49DIAG: PLATSUMMARY total=63 bound=29 unbound=34`。T54 为 total62 bound22 unbound40；新增 SCPSYS 平台设备为 bound，加上 M4U、SMI common、四个 LARB 解除 deferred，与统计相符。
- `T49DIAG: FILE /sys/kernel/debug/devices_deferred` → `END ... lines=0`。T54 的 M4U `mm dts parse fail`、SMI common/LARB `power-controller not ready` 全部消失。运行时电源状态行可见 `17010000/1a002000/15021000/14002000/14003000` 为 suspended；SMI common/LARB 时钟已进入 common clk 树（如 `mm_smi_common/larb0`、`venc_set0/1_larb`、`img_larb2`、`cam_larb3` 等）。

## 诊断结束与重启循环

- `T49DIAG: 9999 DONE records=643 storage_mounted=no exiting-pid1` 在 3.437 s；T54 是 622 条、T52 是 569 条，T56 的拓扑/时钟信息更多。
- 4.438 s `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`，CPU3 PID1 `Comm: init`，调用栈是 `invoke_syscall → do_exit → do_group_exit → dump_stack → panic`，不是驱动恐慌或非法内存访问。随后 `SMP: stopping secondary CPUs` 与预期 panic 结束日志。
- 这是 ramdisk 诊断程序 **有意退出 PID1** 的结果（之前 T50b/T52/T54 的成功诊断也有同样结束 panic）；为什么本轮表现为反复重启、而早期轮次工具只看到 recovery，现有证据不足以断言 bootloader/充电/电量/复位原因计数器差异。能确定的是：T56 日志的驱动探测和诊断已经走完；boot 分区未清，重启后会再次进入同一 diag 并退出；用户手动恢复终止了循环。后续若要继续自动迭代，可让诊断在完成后直接 `adb`/硬件看门狗回恢复或准备可自动切回原厂的方案，但属于新改动且需授权，不能把本轮重启循环当成功自动回滚。
- 剩余日志错误均为更早已知且非本轮新驱动失败：socinfo ENOENT、sound 找不到 of_node、musb 缺 dr_mode -22、pstore ramoops 写入 -28（无持久存储）、旧 QEMU probe 的 mt6516/cirq 基线项等。另见 `ramoops: already initialized` / `47c90000.ramoops probe -22`、平台出现 `47c90000.ramoops -> [unbound]` 与 `ramoops -> ramoops`；这是回连后 ramoops 名称绑定与已 early 注册 backend 的现状，pstore 仍为空，不影响 T56 主要驱动结论，后续清理项单独跟踪。

## 阶段总结与下一步

T56 是本项目第一次在真机上同时拿到 **SWIOTLB-force 下正常 eMMC、四个媒体时钟 provider、完整 SCPSYS genpd provider、SMI common/LARB 与 M4U IOMMU 全部绑定且 deferred 清零**。T55 暴露的“T54 加时钟/SMI 没用、硬件挂死”的疑虑已澄清：只差三个正确的 infra 总线保护 regmap 引用。下一阶段应从纯驱动探测转向真正用户态启动：诊断 ramdisk 挂载/根文件系统与 Android init、显示 DRM+背光真正控制、把 T55 探针整理成正式可合入补丁并验证运行时电源管理。当前设备已回原厂 boot/recovery，未获新授权不继续刷写。
