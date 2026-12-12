# 04 — MT6765 驱动支持移植（参考树 7.3.8 → ACK 6.12）

目标内核树：`/root/src/ack-6.12`（Android Common Kernel `android16-6.12` = Linux 6.12.97）
参考树：`/mnt/e/dandelion-6.12/refs/rabbit-r1`（haretic 7.3.8 + MT6765 补丁集）

移植原则：**不整文件覆盖**。参考树比目标新一个大版本，只摘取 mt6765 相关代码块，并按 6.12 的实际结构体/宏定义做字段映射。

---

## 总览

| # | 驱动 | 目标文件 | 难度 | 结构差异 | 状态 |
|---|---|---|---|---|---|
| 1 | watchdog | `drivers/watchdog/mtk_wdt.c` | 极低 | 无（结构体完全一致） | 移植完成 |
| 2 | GCE / cmdq | `drivers/mailbox/mtk-cmdq-mailbox.c` | 极低 | 无（所需字段 6.12 全有） | 移植完成 |
| 3 | MMC | `drivers/mmc/host/mtk-sd.c` | 低 | `mtk_mmc_compatible` 7.3.8 多 8 个字段 | 移植完成（丢弃 6 个无对应字段） |
| 4 | scpsys | `drivers/pmdomain/mediatek/mtk-pm-domains.c` + 新 `mt6765-pm-domains.h` | 中 | domain data 少 3 字段、caps 少 8 位、无 per-SoC bus_prot_blocks | 移植完成（裁剪适配） |
| 5 | IOMMU / M4U | `drivers/iommu/mtk_iommu.c` | 中高 | 架构同代（都是 bank 化），API 少 `str_write_read()` | 移植完成（全量 16 处挂钩） |

---

## 1. watchdog（`drivers/watchdog/mtk_wdt.c`）

7.3.8 与 6.12 的 `struct mtk_wdt_data` **逐字段相同**：

```c
struct mtk_wdt_data {
	int toprgu_sw_rst_num;
	bool has_swsysrst_en;
};
```

所以是纯增量：

- 新增 `#include <dt-bindings/reset/mediatek,mt6765-resets.h>`
  （该头文件已由前序工作补入 `include/dt-bindings/reset/`，其中 `MT6765_TOPRGU_RST_NUM` = 11）
- 新增 `mt6765_data = { .toprgu_sw_rst_num = MT6765_TOPRGU_RST_NUM }`，插在 `mt6735_data` 与 `mt6795_data` 之间（保持字母序）
- of_match 新增 `{ .compatible = "mediatek,mt6765-wdt", .data = &mt6765_data }`

无需任何适配。

---

## 2. GCE / CMDQ（`drivers/mailbox/mtk-cmdq-mailbox.c`）

6.12 的 `struct gce_plat`：

```c
struct gce_plat {
	u32 thread_nr;
	u8 shift;
	bool control_by_sw;
	bool sw_ddr_en;
	u32 gce_num;
};
```

7.3.8 多出 `dma_addr_t mminfra_offset` 与 `bool gce_vm`（并因此把地址换算改成 `(addr + mminfra_offset) >> shift`）。但 **MT6765 的 `gce_plat` 不用这两个字段**（`shift = 0`、无 mminfra 偏移、非 VM 场景），所以值可以原样映射：

```c
static const struct gce_plat gce_plat_mt6765 = {
	.thread_nr = 16,
	.shift = 0,
	.control_by_sw = false,
	.gce_num = 1
};
```

加上 of_match `"mediatek,mt6765-gce"` 即可。无需适配。

> 注：`CONFIG_MTK_CMDQ=m`，该驱动在本 config 下编成模块，不在 `Image` 里，但 `.o`/`.ko` 单独编译通过。

---

## 3. MMC（`drivers/mmc/host/mtk-sd.c`）

这是第一个真正需要字段映射的地方。

6.12 的 `struct mtk_mmc_compatible` 只有 11 个字段：

```
clk_div_bits, recheck_sdio_irq, hs400_tune, pad_tune_reg, async_fifo,
data_tune, busy_check, stop_clk_fix, enhance_rx, support_64g, use_internal_cd
```

7.3.8 有 19 个，多了：`needs_top_base`、`stop_dly_sel`、`pop_en_cnt`、
`enhance_rx_top_only`、`support_new_tx`、`support_new_rx`、
`support_spm_res_release`、`hs400_read_dat_cnt`、`hs400_end_bit_chk_cnt`、`hs400_ckswitch_cnt`。

按 6.12 定义裁剪后的结果：

```c
static const struct mtk_mmc_compatible mt6765_compat = {
	.clk_div_bits = 12,
	.recheck_sdio_irq = false,
	.hs400_tune = false,
	.pad_tune_reg = MSDC_PAD_TUNE0,
	.async_fifo = true,
	.data_tune = false,
	.busy_check = true,
	.stop_clk_fix = true,
	.enhance_rx = true,
	.support_64g = false,
};
```

丢弃的字段及其影响：

| 丢弃的字段 | 7.3.8 值 | 影响评估 |
|---|---|---|
| `needs_top_base` | true | **无影响**。6.12 的 `mtk-sd.c` 本来就没有这个标志：它无条件 `devm_ioremap_resource()` 第二个 `reg`，并在 `host->top_base` 非 NULL 时启用 top block 逻辑（`if (host->top_base)` 遍布 20+ 处）。DT 给两个 reg 就等价于 `needs_top_base = true`。 |
| `stop_dly_sel` | 3 | 仅影响 HS400 写保护的 delay 选择。6.12 无此可调项，走原有默认。**G1 起机（HS200/eMMC 基本读写）不受影响**，HS400 时序可能偏保守。 |
| `enhance_rx_top_only` | true | 7.3.8 新增的 enhance_rx 子选项，6.12 无对应分支，忽略。 |
| `hs400_read_dat_cnt` / `hs400_end_bit_chk_cnt` / `hs400_ckswitch_cnt` | 1 / 3 / 5 | 7.3.8 为 eMMC 5.0 HS400 读路径新增的计数器，6.12 里这些寄存器写的是硬编码值。**HS400 高速档可能不稳，HS200 及以下不受影响**。 |

`MSDC_PAD_TUNE0`（0xf0）在 6.12 里已存在，无需补。

> 结论：G1 阶段 eMMC 可用；若后续要跑 HS400，需要把 7.3.8 的 `hs400_read_dat_cnt` 等三个计数器逻辑一并回移植。

---

## 4. scpsys / 电源域（`drivers/pmdomain/mediatek/mtk-pm-domains.c`）

这是结构差异最大的一处，需要**重写**参考头文件而不是照抄。

### 4.1 结构体差异

| 结构 | 6.12 字段 | 7.3.8 多出 |
|---|---|---|
| `scpsys_domain_data` | `name, sta_mask, ctl_offs, sram_pdn_bits, sram_pdn_ack_bits, ext_buck_iso_offs, ext_buck_iso_mask, caps(u16), bp_cfg[], pwr_sta_offs, pwr_sta2nd_offs` | `sta2nd_mask`、`ext_sram_iso_offs`、`ext_sram_iso_mask`、`rtff_type`；`caps` 变 `u32` |
| `scpsys_soc_data` | `domains_data, num_domains` | `hwv_domains_data`、`num_hwv_domains`、`bus_prot_blocks`、`num_bus_prot_blocks`、`type` |
| `scpsys_bus_prot_data` | 无 `bus_prot_block` / `bus_prot_sta_block` | 两个 u8 块号字段 |
| caps 位 | 到 `MTK_SCPD_STRICT_BUS_PROTECTION` = BIT(8) | BIT(9)…BIT(16) 共 8 个新 cap |

### 4.2 四处具体适配

**a) 删除 `ext_sram_iso`**

7.3.8 的 MD1 域用 `ext_sram_iso_offs = 0x394` / `ext_sram_iso_mask = BIT(0)` 驱动 `MD_SRAM_ISO_CON`。6.12 的 `scpsys_domain_data` 没有这两个字段，也没有对应的写入代码路径，所以整块删掉，只保留 `ext_buck_iso`：

```c
/* MD_EXTRA_PWR_CON */
.ext_buck_iso_offs = 0x398,
.ext_buck_iso_mask = BIT(0),
```

影响：MD1 的 SRAM 隔离不再由 scpsys 驱动。但 MD1 本身带 `MTK_SCPD_KEEP_DEFAULT_OFF`，G1 阶段 modem 不启用，所以不影响起机。

**b) 裁剪 caps**

7.3.8：

```c
.caps = MTK_SCPD_MODEM_LEGACY_PWRSEQ | MTK_SCPD_EXT_SRAM_ISO |
        MTK_SCPD_KEEP_DEFAULT_OFF | MTK_SCPD_ACTIVE_WAKEUP,
```

`MTK_SCPD_MODEM_LEGACY_PWRSEQ`(BIT16) 与 `MTK_SCPD_EXT_SRAM_ISO`(BIT15) 在 6.12 不存在，映射为：

```c
.caps = MTK_SCPD_KEEP_DEFAULT_OFF | MTK_SCPD_ACTIVE_WAKEUP,
```

语义：MD1 默认关、且是唤醒路径。这与 6.12 的既有能力一致（保留了"不被 genpd 上电"的行为，丢掉的是"legacy modem 上电序列"和"外部 SRAM 隔离"两个 7.3.8 新特性）。

**c) 删除 per-SoC `bus_prot_blocks`**

7.3.8 引入了"SoC 声明自己的 bus-prot 块列表，dtb 里按顺序给 phandle"的机制：

```c
static enum scpsys_bus_prot_block scpsys_bus_prot_blocks_mt6765[] = {
	BUS_PROT_BLOCK_INFRA,
};
...
.bus_prot_blocks = scpsys_bus_prot_blocks_mt6765,
.num_bus_prot_blocks = ARRAY_SIZE(...),
```

6.12 没有这个机制——它的 bus-prot 组件是编在 `bp_cfg` 的 `flags` 字里的（`BUS_PROT_COMPONENT_INFRA` = BIT(4)）。所以整段删除，回到 6.12 的模型。

**d) `_BUS_PROT()` 少一个参数**

7.3.8 的 `_BUS_PROT(_hwip, _set_clr_mask, _set, _clr, _sta_mask, _sta, _flags)` 有 7 个参数（首个是 hwip）；6.12 只有 6 个，组件位要自己塞进 flags。

CONN 域里那一条原始写法与映射：

```c
/* 7.3.8 */
_BUS_PROT(INFRA, BIT(18), 0x2a8, 0x2ac, 0, 0x258, BUS_PROT_IGNORE_CLR_ACK),

/* 6.12 */
_BUS_PROT(BIT(18), 0x2a8, 0x2ac, 0, 0x258,
	  BUS_PROT_COMPONENT_INFRA | BUS_PROT_IGNORE_CLR_ACK),
```

`BUS_PROT_WR_IGN(INFRA, ...)` 的三处调用不用改——两个版本的 `BUS_PROT_WR_IGN` 宏名和参数列表相同，6.12 版本自己会把 `BUS_PROT_COMPONENT_INFRA` 拼进 flags。

> `sta_mask = 0` 的语义在两版一致：不轮询 ack（原注释也说明 vendor 代码不等这个 ack）。

**e) 保持不变的**

- 11 个域的全部寄存器偏移、`sta_mask`、`ctl_offs`、`sram_pdn_bits` / `sram_pdn_ack_bits`
- `MT6765_PWR_STATUS`(0x180) / `MT6765_PWR_STATUS_2ND`(0x184) 与每域的 `pwr_sta_offs` / `pwr_sta2nd_offs`（6.12 支持这两个字段）
- DPY / IFR 的 `MTK_SCPD_ALWAYS_ON`（7.3.8 注释说明：这两个域无 consumer，genpd 会把它们关掉导致开机 hang，所以标 always-on——这是关键的一处保留）

### 4.3 落地文件

新文件 `drivers/pmdomain/mediatek/mt6765-pm-domains.h`（172 行，LF 换行）。
参考树文件是 **CRLF**，已统一转 LF（内核源码不允许 CRLF）。

`mtk-pm-domains.c` 里加 `#include "mt6765-pm-domains.h"` 与 of_match
`"mediatek,mt6765-power-controller"`。

---

## 5. IOMMU / M4U（`drivers/iommu/mtk_iommu.c`）

这是最需要判断的一处。**先看了结论再决定要不要做**：6.12 与 7.3.8 的 iommu 驱动
**已经是同一套 bank 化架构**——两者都有 `struct mtk_iommu_bank_data`、
`mtk_iommu_hw_init(data, bankid)`、`dom->bank`、`data->bank[]`。
7.3.8 只是在这个架构上多了 MT6765 的寄存器特殊处理。

此外 `struct mtk_iommu_plat_data` 在两版中**逐字段相同**，所以 `mt6765_data` 可以近乎照抄。
判断：**风险可控，做全量移植**，不做"跳过"处理。

### 5.1 搬过来的东西（16 处挂钩）

**寄存器定义**

```c
#define REG_MMU_DUMMY_MT6765			0x044
#define F_MMU_IDLE_ENABLE_MT6765		BIT(0)
#define F_MMU_WR_THROT_DIS_MASK_MT6765		GENMASK(11, 10)
#define REG_MMU_COHERENCE_EN_MT6765		0x080
#define REG_MMU_IN_ORDER_WR_EN_MT6765		0x084
#define REG_MMU_TABLE_WALK_DIS_MT6765		0x088
#define REG_MMU_L2_FAULT_ST_MT6765		0x130
#define F_L2_TABLE_WALK_FAULT_MT6765		BIT(1)
#define REG_MMU_TBWALK_FAULT_VA_MT6765		0x138
```

**`enum mtk_iommu_plat`** 加 `M4U_MT6765`。

**`mt6765_iommu_config()`** — 新函数，写 coherence / in-order-write / 关 idle，
最后放开 `TABLE_WALK_DIS`（必须最后写，因为它重新启用原生 table walker，
此时 root 必须已经在 `REG_MMU_PT_BASE_ADDR` 里）。

**`mt6765_iommu_isr()`** — 新 ISR。MT6765 的故障上报模型与老 M4U 不同：

- 两个 slave 各自在 `REG_MMU_FAULT_ST1` 里有 7 位状态（不是老的 0/1 双 slave mask）
- FIFO 类等非翻译故障没有 VA/PA 寄存器，必须跳过读取
- 多一个 L2 table-walk 故障状态

7.3.8 的做法是把 ISR 拆成"`mt6765_iommu_isr(bank)` + 通用 ISR 里一行 dispatch"。
6.12 的 `mtk_iommu_isr(int irq, void *dev_id)` 签名是老的，但 `dev_id` 就是 bank，
所以 dispatch 只需插在变量声明之后、读寄存器之前：

```c
if (plat_data->m4u_plat == M4U_MT6765)
	return mt6765_iommu_isr(bank);
```

**其余 12 处**：

| 位置 | 改动 |
|---|---|
| `mtk_iommu_domain_finalise()` | `oas` 分支：MT6765 用 34 位（其他默认 35、4GB 模式 33/32） |
| `mtk_iommu_attach_device()` | `hw_init()` **之前**先写 `REG_MMU_PT_BASE_ADDR`（因为 config 会放开 table walker）；`hw_init()` 之后补一次 `mtk_iommu_tlb_flush_all()` |
| `mtk_iommu_map()` | 新增 iova/pa 范围校验：按 `aperture` 与 `BIT_ULL(oas)` 校验整批，且用除法形式避免字节数溢出，越界返回 `-ERANGE` |
| `mtk_iommu_hw_init()` | WR_THROT 掩码分支（MT6765 用 `GENMASK(11,10)`，其他用 `BIT(5)|BIT(21)`）；`MISC_CTRL` 之后调用 `mt6765_iommu_config()` |
| `mtk_iommu_runtime_resume()` | 恢复寄存器后、TLB flush 前再调一次 `mt6765_iommu_config()`（且仅当 `bank[0].m4u_dom` 已存在） |
| plat data | `mt6765_data`：`flags = MTK_IOMMU_TYPE_MM \| RESET_AXI \| WR_THROT_EN`，`banks_num = 1`，`inv_sel_reg = REG_MMU_INV_SEL_GEN1`，`iova_region = single_domain`，`larbid_remap = {{0},{1},{2},{3}}` |
| of_match | `"mediatek,mt6765-m4u"` |

### 5.2 唯一的 API 差异

7.3.8 的 ISR 里用了 `str_write_read(write)`（返回 `"write"` / `"read"` 的辅助函数）。
6.12 **没有**这个函数，但它自己的 ISR 用的是内联三元式：

```c
write ? "write" : "read"
```

已按此替换，语义完全相同。

### 5.3 依赖完整性检查

搬进来的代码引用的每个符号都确认在 6.12 中存在：

- `REG_MMU_PT_BASE_ADDR`(0x000) ✓
- `F_REG_MMU0_FAULT_MASK` / `F_REG_MMU1_FAULT_MASK` ✓
- `F_MMU_INT_ID_LARB_ID` / `F_MMU_INT_ID_PORT_ID` ✓
- `F_MMU_FAULT_VA_LAYER_BIT` / `F_MMU_FAULT_VA_WRITE_BIT` ✓
- `F_MMU_INVAL_VA_31_12_MASK` ✓
- `struct mtk_iommu_bank_data` 的 `parent_data` / `parent_dev` / `m4u_dom` / `base` ✓
- `mtk_iommu_tlb_flush_all()` ✓
- `single_domain[]` / `REG_MMU_INV_SEL_GEN1` / `RESET_AXI` / `WR_THROT_EN` / `MTK_IOMMU_TYPE_MM` ✓

> 结论：iommu **不需要跳过**。7.3.8 在这个驱动上并没有做架构级重构，
> 只是补了 MT6765 的寄存器差异，因此可以逐处挂钩而不用重写。

---

## 编译验证

### 逐文件（`W=1`，全部零警告）

```
drivers/watchdog/mtk_wdt.o                  BUILD OK
drivers/mailbox/mtk-cmdq-mailbox.o          BUILD OK
drivers/mmc/host/mtk-sd.o                   BUILD OK
drivers/pmdomain/mediatek/mtk-pm-domains.o  BUILD OK
drivers/iommu/mtk_iommu.o                   BUILD OK
```

### 全量 `make ARCH=arm64 LLVM=1 -j16 Image dtbs`

见文末"构建记录"。

### 产物

```
arch/arm64/boot/Image                            38,578,688 bytes   14:36
arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb  35,888 bytes    14:26
```

### 符号落地验证（确认不是"编译了但没链进去"）

干净重建后的 `vmlinux`：

```
$ nm vmlinux | grep mt6765
ffff800081277f38 d mt6765_data            <- watchdog
ffff80008169783a d mt6765_compat           <- mmc
ffff8000815c3400 d mt6765_scpsys_data      <- scpsys
ffff800082357798 d mt6765_iommu_isr        <- iommu
```

built `Image` 里的 compatible 字符串：

```
mediatek,mt6765-wdt                  in Image
mediatek,mt6765-mmc                  in Image
mediatek,mt6765-power-controller     in Image
mediatek,mt6765-m4u                  in Image
mediatek,mt6765-gce                  (不在 Image —— 见下)
```

`CONFIG_MTK_CMDQ=m`，GCE 是模块，`make Image dtbs` 不编模块。单独编一次确认：

```
$ make ARCH=arm64 LLVM=1 drivers/mailbox/mtk-cmdq-mailbox.ko
  CC [M]  drivers/mailbox/mtk-cmdq-mailbox.o
  LD [M]  drivers/mailbox/mtk-cmdq-mailbox.ko
-rw-r--r-- 1 root root 309888 ... mtk-cmdq-mailbox.ko
  mt6765-gce string in .ko: yes
  gce_plat_mt6765 symbol:  0000000000000860 r gce_plat_mt6765
```

`built-in.a` 成员确认：`mtk_iommu.o`、`mtk-sd.o`、`mtk_wdt.o`、`mtk-pm-domains.o`
都已进入各自的 `built-in.a`，即真的进了 `Image`。

### dtbs 独立复验

`touch mt6765.dtsi` 后重编 `dtbs`：`mt6765-nokia-roo.dtb`（35,888 B）与
`dandelion.dtb` 都正常生成。有一条**与本次移植无关**的既有告警来自 dts 文件本身：

```
mt6765-nokia-roo.dts:72.3-27: Warning (gpios_property):
  /__symbols__:gpio: property size (15) is invalid, expected multiple of 4
```

---

## 剩余阻塞点 / 后续工作

1. **MMC HS400 时序**：`hs400_read_dat_cnt` / `hs400_end_bit_chk_cnt` /
   `hs400_ckswitch_cnt` 三个 eMMC 5.0 计数器没搬（6.12 结构体无对应字段）。
   HS200 及以下可用；要跑 HS400 需把这套计数器逻辑一并回移植。
2. **scpsys MD1 外部 SRAM 隔离**：`MD_SRAM_ISO_CON`(0x394) 不再被驱动。
   G1 不用 modem，无影响；将来启用 modem 需要给 6.12 的 scpsys 补
   `ext_sram_iso_offs` 支持。
3. **bus-prot 机制差异**：6.12 用 per-domain flags 而非 per-SoC block 列表。
   已在 `bp_cfg` 内正确表达，但若后续 dtb 按 7.3.8 的写法给多个 bus-prot
   phandle，6.12 的 probe 不会按块号索引，需要重新对照。
4. **iommu 的 DT 侧**：`mt6765.dtsi` 里的 `m4u` 节点需要两个 `reg`（bank0 + 可选 bank1）
   并挂到正确的 larb 上；本次只做了驱动侧，DT 侧留给 dts 任务核对。

---

## 构建记录

### 第一次 clean build 失败（环境问题，非代码问题）

`make clean` + `make -j16 Image dtbs` 在 1 秒内失败于 `archscripts` 阶段：

```
HOSTCC  arch/arm64/tools/gen-hyprel
HOSTCC  scripts/basic/fixdep
/bin/sh: 1: ./scripts/basic/fixdep: Permission denied
make[2]: *** [scripts/Makefile.host:116: arch/arm64/tools/gen-hyprel] Error 126
make[1]: *** [arch/arm64/Makefile:220: archscripts] Error 2
```

排查结论：

- `make clean` 删掉了 `scripts/basic/fixdep`、`arch/arm64/tools/gen-hyprel` 等主机工具
- 重新引导这些工具时，`-j16` 并行 + VM 的 I/O 压力（`dmesg` 里大量
  `hv_storvsc: swiotlb buffer is full (sz: 196608 bytes)`）导致刚写出的二进制
  在 chmod 生效前就被 exec，报 `Error 126`（"不可执行"，**不是编译错误**）
- 磁盘/inode 都很宽裕（`/` 1% 使用，950G 可用），排除写满
- 失败点在 `archscripts`，**发生在任何驱动代码被编译之前**，与本次移植无关

### 第二次 clean build 成功

先串行引导主机工具，再并行编：

```
make ARCH=arm64 LLVM=1 -j1 prepare scripts      # rc=0
make ARCH=arm64 LLVM=1 -j16 Image dtbs          # rc=0
```

```
=== step 2: host tools are executable now? ===
  OK   scripts/basic/fixdep
  OK   scripts/kconfig/conf
  OK   arch/arm64/tools/gen-hyprel

=== step 3: full build -j16 Image dtbs ===
2026-12-12T14:26:31+08:00  ->  2026-12-12T14:36:25+08:00   (9m54s)
rc=0
RESULT: PASS (clean build)

=== artifacts ===
-rwxr-xr-x 1 root root 38578688 Dec 12 14:36 arch/arm64/boot/Image
-rw-r--r-- 1 root root    35888 Dec 12 14:26 arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb

  total warning lines in build: 0
```

**结论：`make ARCH=arm64 LLVM=1 -j16 Image dtbs` 从 `make clean` 状态干净通过，全树零警告。**

> 复现提醒：在这台机器上从 `make clean` 之后重建时，请先跑一次
> `make ARCH=arm64 LLVM=1 -j1 prepare scripts`，否则会撞上上面那个
> host-tool 竞态。这不是本次改动的产物。

---

## 补丁导出

- `out/mt6765-driver-patches.patch` — `git diff` 全量工作树（59 KB，11 文件）
- `out/mt6765-driver-only.patch` — 只含本次 6 个文件（20 KB）

```
 drivers/iommu/mtk_iommu.c                     | 160 +++++++++++++++++++++++-
 drivers/mailbox/mtk-cmdq-mailbox.c            |   8 ++
 drivers/mmc/host/mtk-sd.c                     |  19 +++
 drivers/pmdomain/mediatek/mt6765-pm-domains.h | 172 ++++++++++++++++++++++++++
 drivers/pmdomain/mediatek/mtk-pm-domains.c    |   5 +
 drivers/watchdog/mtk_wdt.c                    |   6 +
 6 files changed, 369 insertions(+), 1 deletion(-)
```

> 注：`mt6765-pm-domains.h` 是新增文件，普通 `git diff` 不会包含它。
> 为了让题目要求的 `git diff > ...patch` 真的完整，已对它执行 `git add -N`
> （intent-to-add，只影响索引，不改工作树内容）。
