# T55 离线候选：启用 SCPSYS genpd 并插桩定位（尚未刷入）

## 状态

**离线构建完成，尚未获刷写授权，也未在真机启动。** 用户仅同意了 T54 测试；T54 取证后设备已恢复原厂 boot。T55 需要新的明确授权，且本候选可能在早期初始化挂起，执行前须确认用户在场并能手动长按电源键恢复。

## 为什么需要 T55

T54 真机证实四个时钟驱动全部绑定，但 SMI common/LARB 的新 defer 原因都是 `supplier 10006000.clock-controller:power-controller not ready`，即 `spm` 的 SCPSYS genpd 没有注册。T47 曾经启用 `CONFIG_MTK_SCPSYS_PM_DOMAINS=y`，随后停在 `scpsys_pm_domain_driver_init`，T48 起一直关闭该驱动。

## T47 停点的离线再分析（假设，不是新真机结论）

- T47 的 pmsg trace 最后一条是 `scpsys_pm_domain_driver_init` 进入记录，之后没有返回记录；console 也没有该驱动的 `dev_err`。T47 的 System.map 中 `mtk_wdt_driver_init` 链接在 `scpsys_pm_domain_driver_init` 之后，所以若停在 probe 早期，内核看门狗尚未由该驱动启用；这与当时需物理长按恢复的历史一致。
- T47 当时 `CONFIG_COMMON_CLK_MT6765_MMSYS/IMGSYS/VCODECSYS/CAMSYS` 全部未启用，mmsys 等时钟控制器也没有驱动绑定。按 ACK `mtk-pm-domains.c` 的探测顺序，直接子域为 MD1、CONN、DPY、DISP、IFR、MFG_ASYNC。MD1/CONN 标记 KEEP_DEFAULT_OFF，只读状态；DPY 标记 ALWAYS_ON，会先在 `scpsys_power_on` 中初始化；DISP 有 1 个主时钟与 4 个子系统时钟，其中子系统时钟来自当时不存在的 mmsys 提供者，`of_clk_get` 很可能返回 `-EPROBE_DEFER`。
- 该版本 `scpsys_domain_cleanup()` 会对已经登记且 `scpsys_domain_is_on()` 为真的域调用 `scpsys_power_off()`；因此 DPY 已登记后，若 DISP 取时钟延迟，清理路径可能尝试关闭 DPY。对 always-on 的 DRAM 控制域执行该序列存在挂起风险，与 T47 的停点吻合。
- **以上没有细粒度真机 trace 证明。** T54 已让四个时钟驱动成功绑定，改变了 T47 失败时的前提；所以下一步不是直接改电源时序，而是保留原逻辑、加入探针，在真机日志中确定到底停在哪一域、哪一步。

## 实现与构建

- 配置片段 `patches/t55-mt6765-scpsys-probe.config` 仅一行 `CONFIG_MTK_SCPSYS_PM_DOMAINS=y`。`out/t55.config` 232,174 字节，SHA-256 `ce47ca260f26c2239a59f647e062153a1a463bfc9fca5e2926dfd9f6d36b7c65`；与 T54 `.config` 仅此一行不同。`CONFIG_MTK_SCPSYS`（旧式独立驱动）仍未启用；PM/GENERIC_DOMAINS/REGMAP 原本已就绪。
- 插桩补丁 `patches/t55-scpsys-probe-instrumentation.patch`，3,514 字节，SHA-256 `495331a36876ad08e2ff3dd15b9c5ae1b18f0625956403ef7b5737a2e107ac9b`；`git apply --reverse --check` 对 T55 构建树通过；相对 T54 的 `drivers/pmdomain/mediatek/mtk-pm-domains.c` 只增加 `dev_info()`，没有删改任何控制流、寄存器值或超时。打点覆盖：`scpsys probe start`、每个 node/id 的 `add node`、`added <name>`、`power_on enter / clocks_ready / pwr_set_begin / pwr_set_done / pwr_ack_ret / sram_ready / power_on done`、`power_off enter / bus_protect_done / sram_off_done / power_off ack_ret / power_off done`、`scpsys provider added`。
- 原有 MT6765 电源域适配（`mt6765-pm-domains.h`、`of_match`）已存在于一次性构建树；T55 不改变其 DPY/IFR always-on、默认关域、OStD 等数据。该适配仍需真机验证，不能仅凭编译通过当作成熟驱动。
- `drivers/pmdomain/mediatek/mtk-pm-domains.o` 单独编译通过；完整 `make ARCH=arm64 LLVM=1 -j16 Image.gz` exit 0，版本 `#67 SMP PREEMPT Sun Dec 20 12:03:45 CST 2026`。
- 产物：`out/Image-t55-scpsys-probe.gz` 10,954,096 字节，SHA-256 `0f0fe3c34ab30041d236bc22852cf0c4e93456252451789a1a677eb6a919348c`；`out/vmlinux-t55` 317,963,568 字节，SHA-256 `1ba7902e51ac899f30b782bf735158f4e2cad87b4e9fc07fd55e9a0f27764f48`；`out/t55-System.map` SHA-256 `3644cad9ccb31e208471f184b79c282abe9427c0d70260f38dba1a48620b9538`。
- 静态验收：仓库 `scripts/verify-kernel-image.py` 通过，vmlinux/解压 Image 各一份 31,905 字节正确 DTB、零份旧 virt DTB，header bundle 一致。vmlinux 中存在 `scpsys_pm_domain_driver_init`、`mt6765_scpsys_data`、`scpsys_probe`、`scpsys_power_on` 及全部 `T55:` 字符串；T54 中这些 SCPSYS 符号不存在。

## Boot 候选

`out/boot-t55-scpsys-probe-diag.img`：11,091,968 字节，SHA-256 `545d3b474215daf951c4ea689d68e94e5a7dc1b330f34dd11a91d04013f89fdd`。在已真机验证的 T54 boot 模板上仅替换 T55 内核；仓库 `scripts/verify-boot-image.py` 全部 PASS：page2048/v2、ramdisk5260@0x51b00000、header/cmdline 不变、内核载荷等于 Image.gz、tail135168 字节 SHA-256 `9539abbfd5f78cfe6137a79463ef08e9a1b62c39ab75d55e2ceb97d01d9454bf` 与 T54 相同，保留 `swiotlb=force`。载荷偏移 10,956,800，比 T54 多 10,240 字节。**未刷入。**

## 若获授权：预期观察与风险

1. 预期 `T55: scpsys probe start`，随后依次出现 MD1/CONN 的 add/added，以及第一个实际 `power_on enter` 的域。日志最后一条 `T55:` 标记就是下一次离线分析起点；如果仅看到 `pwr_set_begin` 而没有 `pwr_set_done`，说明停在对 SPM 控制寄存器的 regmap 写；若出现 `pwr_ack_ret` 非零，可读超时码。
2. 若 probe 成功，应出现 `T55: scpsys provider added`，随后观察 SMI common/LARB 是否绑定、M4U 是否不再 deferred；即使绑定也不代表真实显示供电/时钟切换已验证。
3. 若 probe 走入错误清理，T55 的 `power_off` 与 `power_off ack_ret` 标记会显示是否卡在关闭路径；原始驱动逻辑未修复，所以本候选也可能再次需要物理长按恢复。若真出现这种结果，下一版应禁止对 ALWAYS_ON 域执行 power_on/power_off，且优先设计保守的只读 genpd 诊断。
4. 真机写入仍需单独明确授权；先重新备份本次原厂 boot、设备端核对候选哈希，只写 boot 覆盖的 5,416 个块（11,091,968 / 2,048 = 5,416），回读哈希，重启后短间隔轮询。若约 2 分钟未自动回到 recovery 或 adb，不要反复刷写，由用户长按恢复后只读拉取 expdb；回来后立即完整恢复原厂 boot并核验三分区。
