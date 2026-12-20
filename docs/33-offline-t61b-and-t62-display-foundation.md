# T61b 与 T62 离线进展：受限根目录发现与版本化 APEX 回退、MT6765 显示基础编译链接（2026-12-20）

> **历史离线报告（其后已真机验证 T61b）：** 本文保留当时发布时的离线状态与原文，不改写历史。此后用户恢复真机操作，T61b 已在真机验证并发现实际是 exploded APEX 布局，T61c、T61d 继续推进；**T61d 已让真实 Android 13 动态 toybox 正常退出 0**。最新真机结论见 **[T61d 真实动态 toybox 报告](34-real-dynamic-toybox.md)**。本文中“T61b 尚未上机/等待 ADB”等表述只适用于当时；T62 仍仅离线编译链接，未上机、未点亮。

**这两条线目前都只是离线成果，未上机、未点亮。** T61 的五个规范只读根与 chroot 控制流真机部分成功仍是本仓库最新硬件结果；T61b 仅构建了等待真机验证的发现增强候选，T62 仅完成显示基础代码的选择性回移、对象编译与模块链接。二者都没有写入或运行于真机，也没有改变“T61 动态 APEX/toybox 未完成、Android 未启动”的结论。

**用户现已要求完全不要碰 ADB**：另一台手机正在用于排查，最终真机测试暂停。本轮仅整理已完成的离线证据与发布文档，没有调用 ADB、写入设备、重编内核或点亮显示。只有用户之后明确恢复 ADB/真机窗口，才可先安排 T61b 的只读发现；T62 仍属于后续集成，不是当前可上机的显示驱动成品。

## 状态总表：真机、离线候选与后续严格分开

| 工作线 | 当前状态 | 已取得的证据 | 未完成或不能声称 |
|---|---|---|---|
| T61 规范根（既有硬件基线） | **真机部分成功**，按用户新约定保留测试 `boot`；最终整分区回读 `a35b8661…f01667` | 五分区经独立只读 loop 同时挂入 `/newroot`；自有子进程 `CHROOT ret=0`、父进程回收；反向清理全0；APEX `apex_open err=-2` 与 toybox `EXEC ret=-2`、退出127如实记录 | runtime APEX 未挂载、动态 toybox 未加载成功；不是 Android 已启动。详见 [T61 真机报告](32-t61-canonical-root.md) |
| T61b 根目录发现/回退 | **仅离线候选，已构建，尚未真机写入或验证**；ADB 暂停 | 代码已合入并推送；新 ELF/ramdisk/boot 候选摘要与 boot 校验；QEMU 回归与私有增强夹具验证发现/回退路径 | 没有真机发现输出，未证明当前手机存在 `com.android.runtime@1.apex` 或任何候选名，未证明能挂载实际 APEX 或执行动态 toybox |
| T62 显示基础 | **仅离线编译与模块链接，已合入推送补丁**；真机未验证 | 选择性回移九文件补丁、配置片段与脱敏笔记入库；五个对象编译、三个模块链接并增量重链 `vmlinux` | 未合入当前真机 `#69` 内核、未刷写；显示未点亮，任何路由/时钟/MUTEX/D-PHY/DSI/面板/背光行为均未硬件验证 |
| 当前真机计划 | **暂停，完全不要碰 ADB** | 用户最新指示优先于此前“可保留 boot 连续实验”的测试约定 | 文档中的离线通过不转化为真机结果；恢复 ADB 后先做 T61b 的只读发现，而不是直接跳到显示或 Android 启动 |

## T61b：受限只读发现与版本化 APEX 回退

实现提交 `9b6dc88c3a74ac008b119663a9583b2f2c28bfe8`（`feat(t61): add bounded root discovery and versioned APEX fallback`）已合入并推送 `main`。它只在 [`scripts/user-storage-init.c`](../scripts/user-storage-init.c) 中增加条件宏 `T61_ROOT_DISCOVERY`；该宏须与 `T61_CANONICAL_ROOT` 同时开启才编入增强分支，默认与旧 T57–T61 路径不改变。全部发现、回退准备与输出都由自写只读诊断 PID 1 完成，不执行厂商代码。

| 设计环节 | T61b 实际实现边界 | 证据意义与未证内容 |
|---|---|---|
| 执行时机 | 五个规范只读根挂载成功后、进入 APEX 准备前调用发现；随后仍使用严格只读打开与原有 APEX 处理流程 | 仅增加面向实际根目录布局的发现和选择依据；不改变五个根的只读属性，不写真实分区 |
| 枚举 `/newroot/system/apex` | `getdents64` 仅接受安全 basename，最多记录 32 条；汇总 `match`、`total`、`shown`，只输出受控名称/计数 | 为版本化 APEX 名称提供线索；有界防溢出，不导出整份原始目录日志，不保证目录已穷尽所有可能位置 |
| 枚举 `/newroot/system/lib64` | `getdents64` 仅筛选 `libc`、`libm`、`libdl`、`libbase`、`libc++`、`bootstrap` 等相关名称 | 针对动态依赖定位；没有加载任何库或解析符号 |
| `readlinkat` 链接观察 | 对 12 个预设目标（toybox、linker64、linker、bootstrap linker64、libc、libm、libdl、libbase、libc++、system APEX、runtime APEX、build.prop）记录返回值、目标或负 errno；目标安全截断 | 只读观察链接与可达性，不改链接，不因一次 ENOENT 推断永久缺失或损坏 |
| 严格常规文件探测 | 对 13 个预设路径做与 T60 同类的 `openat2` 严格常规文件检查，覆盖 system、toybox、init、linker、基础库、runtime APEX、build.prop 等 | 补足“实际布局在哪里”的文件层证据；未执行这些文件 |
| 版本化 APEX 回退 | 若精确 `system/apex/com.android.runtime.apex` 打不开，且目录发现得到首个安全 `com.android.runtime*.apex`，则仅对该候选再做严格只读打开；成功后才继续原 ZIP 本地头、stored（method 0）`apex_payload.img`、ext4 magic、`/dev/loop5` 只读挂载流程 | 离线增强夹具证明版本名候选可被选择并走通合成路径；**真机是否具有此版本名、是否能打开并挂载，完全未验证** |
| 失败语义 | `ENOENT` 附近明确标记 `note=file_or_interpreter_unreachable` | 只说明该次文件或解释器路径不可达，不等于文件永久缺失、损坏或 Android 本来不能启动 |

### T61b 离线产物与 boot 静态验收

私有二进制不入库、不发布；下表仅为构建产物摘要。内核沿用 T59/T61 的同一份 `#69` `Image.gz`，仅更换诊断 ELF/ramdisk 并重打 boot。

| T61b 离线产物 | 大小 (B) | SHA-256 |
|---|---:|---|
| T61b 诊断 ELF | 34,848 | `418d9e7d74c4021642d0189f65d23adc27d591b185cff641cadd7f0124a07941` |
| newc cpio | 35,204 | `e524e295ed015a8f177250a4374134a67e83a82c95ad56e75e21ad24a0c8f42a` |
| 确定性 gzip ramdisk | 14,242 | `060463c76c3514ae1ee07dc6639ea2ebda7cc2a4b936d8eeb43526d38de3c550` |
| T61b boot 候选 | 11,350,016 | `13ee464d56178ac2b7e7d182269ea3dab9e8da15995649eab246dbd85db8d8cd` |

独立运行通用 `verify-boot-ramdisk` 对 T61b 实际 **11 项全部 PASS**，内核仍为同一份 `#69`，DTB 与尾部保持不变、ramdisk 为新 gzip。旧默认路径与 T57–T61 各路径重建 ELF 的哈希不变，说明默认关闭的增强分支没有改变旧候选字节。

### T61b QEMU：官方四组回归与私有增强夹具

| 验证层 | 离线实际观察 | 可以/不可以推出 |
|---|---|---|
| T61b 新镜像的官方四组用例 | `clean`、`metadata`、`ext4`、`device` 四组 PASS；旧路径回归也 PASS | 新候选保持既有预期行为；不表示真机已运行 T61b |
| 私有增强夹具（未跟踪） | 构造真实五个挂载点，并放入一个 stored ZIP 版本名 `com.android.runtime@1.apex`（2,097,333 B）、2 MiB ext4 payload 与有效符号链接；观察到发现目录、`readlink`、严格检查输出，回退读取 `bytes=2,097,333`，最终 `t61_apex mounted=1 loop=loop5 off=181 bytes=2097152 method=0 magic=ef53 mounts=5`，非 512 对齐的 payload 偏移也可处理，反向卸载全部返回 0 | 证明增强代码在合成环境中能完成目录/链接发现、选择版本化候选、从存储 ZIP 条目只读挂载合成 APEX 并清理；**所有版本名、大小、链接与成功输出都来自合成夹具，不是当前手机读数** |
| 同一增强夹具的 toybox 负向路径 | toybox 初始指向缺失目标时仍明确 `EXEC ret=-2`、日志带 `note=file_or_interpreter_unreachable`、最终退出 127 | 验证即便合成 APEX 挂载成功，缺失/未解析的可执行目标也如实失败；不伪报动态程序已运行，更不证明实机 toybox 路径 |
| 真机 | **没有执行。** ADB 已暂停，没有写入 T61b 候选、没有启动新 ramdisk、没有新控制台或硬件发现结果 | 不得写成真机 PASS、已找到真实 APEX、已挂载成功或动态 toybox 可执行 |

私有测试夹具、合成镜像与原始日志原文均不发布入库。增强夹具只证明代码分支和边界处理，不替代用户之后恢复 ADB 后的真机证据。

## T62：MT6765 显示基础的选择性回移与离线编译链接

T62 参考本地 Rabbit R1 的 `haretic/android-kernel-mt6765-rabbitr1` 提交 `61713405`（Linux 7.3.8，驱动文件 GPL-2.0-only），**从新内核选择性回移少量可适配 ACK 6.12 的展示基础设施，不整目录覆盖**。代码提交 `18beb9d20d09010767975d8c033e73286d8c3cb3` 与脱敏文档提交 `16c0737613474b1ab6f4a1236bb6cccdf6fccc5f` 均已合入并推送 `main`。入库材料为 [tc62-display-foundation.patch](../patches/tc62-display-foundation.patch)（9 个内核文件，+377 / −44 行）、[tc62-display-foundation.config](../patches/tc62-display-foundation.config)（5 行配置片段）与 [tc62-display-foundation.notes.md](../patches/tc62-display-foundation.notes.md)（脱敏构建与边界笔记）。

| 模块 | 选择性回移与 6.12 适配 | 不能据此声称 |
|---|---|---|
| MMSYS | 仅在 MT6765 路由表、driver data 与 OF 匹配处接入；保留 ACK 6.12 现有 `cmdq_pkt_write_mask` 路径，不搬入较新内核的 callback 接口改写 | 路由、复位与运行时探测未硬件验证 |
| MUTEX | 加入 MT6765 MOD/SOF，`has_dsi0_mod` 处理 DSI0 bit16，支持可选 reset 并导出 `mtk_mutex_reset`；沿用 ACK MOD 宏，不整体搬入所有 SoC 的 MOD1 重构 | 不证明 DSI0 位、复位或并发同步在真机上正确 |
| MMSYS → `clk-mt6765-mm` | 由 MMSYS 创建子平台设备，时钟驱动改用 ACK 已有 `mtk_clk_pdev_probe()`/`mtk_clk_pdev_remove()` 与 id table 绑定 | 不证明设备模型 probe/remove 顺序已在硬件上成立 |
| MT6765 D-PHY | 新增专门驱动（约 198 行），保留 LK 校准、pre-PLL/post-PLL 时序与参考时钟门控；通用 PHY 只加可选 prepare/unprepare hooks 等最小支持；不夹带无关的 `mt8196` PHY/Kconfig 变更 | 不证明 PLL/lane、校准保持、时钟时序或任何物理输出已生效 |

### T62 离线编译与链接结果

在私有可丢弃 ACK 副本中，以 Ubuntu 24.04、Clang 18、`ARCH=arm64 LLVM=1`、`CONFIG_WERROR=y` 构建；原始真机 bring-up 源码树未修改。跟踪的配置片段包括 `CONFIG_COMMON_CLK_MT6765=y`、`COMMON_CLK_MT6765_MMSYS=y`、`MTK_CMDQ=y`、`MTK_MMSYS=m`、`PHY_MTK_MIPI_DSI=m`。以下对象和模块仅存于私有构建位置，不随仓库发布二进制。

| 已实际生成的对象 | 大小 (B) | 对应链接产物 | 大小 (B) |
|---|---:|---|---:|
| `mtk-mmsys.o` | 195,296 | `mtk-mmsys.ko` | 300,336 |
| `mtk-mutex.o` | 188,952 | `mtk-mutex.ko` | 291,920 |
| `clk-mt6765-mm.o` | 153,912 | 随内核核心/增量重链 `vmlinux` 验证，非独立模块 | — |
| `phy-mtk-mipi-dsi.o` | 212,656 | `phy-mtk-mipi-dsi-drv.ko` | 812,576 |
| `phy-mtk-mipi-dsi-mt6765.o` | 210,520 | 同上 | 同上 |

根代理根据构建报告与 `stat`/`llvm-nm` 确认上述对象、三个模块与关键符号实际存在：包括 `mt6765_mmsys_driver_data`、`mt6765_mipitx_data` 等；执行构建的代理报告 **0 errors / 0 warnings / modpost clean**，并成功增量重链 `vmlinux`。根代理未独立重编全流程，这一限定应与代理构建报告一起陈述。补丁另经核对可正向应用到未修改的原始 ACK `f9211ef` 副本。

### T62 严格边界：编译链接成功不是点亮

| 已有离线证据 | 尚未验证、不得写成结果 |
|---|---|
| 显示基础相关 C 对象被 Clang 18 在 `CONFIG_WERROR=y` 下编译；模块链接、关键符号存在；补丁文本与适配说明已入库 | 未合入当前手机运行的 `#69` 内核，未构建/写入新的显示候选到设备，未刷写；没有硬件寄存器读写或运行日志。MMSYS 路由/复位、MUTEX MOD 与复位、MMSYS→clk-mm 探测顺序、D-PHY PLL/lane/校准、DSI 建链/时序、面板识别与输出、背光、suspend/resume 全部未验证；**不能称为已点亮、已显示、显示驱动可用或 Android 启动进展已到 UI** |

### T62 后续集成方向与面板线索（均为待办或假设）

| 待集成项 | 当前边界 |
|---|---|
| DRM 核心 | 仍需从 Rabbit 新内核选择性移植与 MT6765 相关的 `mtk_dsi`、`mtk_disp_ovl`、`mtk_disp_rdma`、`mtk_crtc`、plane 等；大部分原始差异属于 6.12→7.3.8 漂移或无关 HDMI/DP，不应整包覆盖 |
| CMDQ 接口 | ACK 6.12 当前 mailbox/header 缺少新版 callback API 与 `cmdq_mbox_stop` 等路径；需移植兼容层或继续适配 ACK 接口，不能假定现有基础补丁已解决 |
| 面板/背光与板级 | 尚需集成面板驱动、设备树节点、时钟/复位/电源域/供电/背光与最终启用 `CONFIG_DRM_MEDIATEK`；新的 Rabbit 面板绑定不能直接当作 dandelion 的现成配置 |
| dandelion 板级研究线索 | Vendor GPL 线索指向 GPIO45 `LCM_RST`、GPIO154 `LCD_BL_EN`、GPIO168/173 偏压 `ENP/ENN`、GPIO178 `LCM_PWR_EN`、GPIO20 `TE`、I2C6 地址 `0x3E` 的 `TPS65132`。据此推测更可能走 `CUST_LCM` + MIPI DCS `0x51` 亮度控制 + GPIO154，而不是 `DISP_PWM`；**实装面板型号仍未确认**（曾列官方候选五项、社区十项），这些只是后续调研方向，不是已验证的板级配置 |

## 下一步与恢复真机的前提

| 顺序 | 行动与边界 |
|---|---|
| 现在 | **完全不要碰 ADB。** 不探测设备、不写入 T61b/T62、不把任何离线 PASS 更新成真机结果；保留 T61 已取得的硬件部分成功与测试 boot 记录，等待用户重新开放真机窗口 |
| 恢复 ADB 后优先 | 先由用户明确恢复真机工作，再对 T61b 做只读发现：观察当前实机实际目录、版本化 APEX 候选、链接与严格常规文件；只有实际路径可读才进入回退构建验证，再判断 APEX 与 toybox 动态加载是否可推进。若仍为 ENOENT，继续如实记录并定位，不伪报 |
| T62 后续 | 继续在离线环境选择性移植 DRM 核心、补齐 CMDQ/面板/背光板级，并审阅核验构建；在未合入运行内核、未刷写并取得显示硬件证据前，始终只称“显示基础编译链接通过”，不称显示已成功 |

本次发布只涉及文档，T61b 与 T62 的离线构建证据均来自已有提交与代理报告；没有新增真机授权、没有设备写入，也没有修改运行内核。真机结论仍以 [T61 真机报告](32-t61-canonical-root.md) 与 [T60 当前实机审计](31-t60-live-android-audit.md) 为准。
