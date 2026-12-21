// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t dma_addr_t;
typedef int irqreturn_t;
struct completion { unsigned int done; };
struct i2c_msg { u16 addr, flags, len; u8 *buf; };
struct i2c_adapter { unsigned long timeout; };
struct i2c_adapter_quirks { unsigned int flags, max_num_msgs, max_comb_1st_msg_len, max_comb_2nd_msg_len; };
struct i2c_timings { unsigned int bus_freq_hz; };
struct clk_bulk_data { void *clk; };
#define __iomem
#define IRQ_HANDLED 1
#define I2C_M_RD 1
#define I2C_AQ_COMB_WRITE_THEN_READ 1
#define I2C_AQ_NO_ZERO_LEN 2
#define I2C_MAX_STANDARD_MODE_FREQ 100000U
#define I2C_MAX_FAST_MODE_FREQ 400000U
#define I2C_MAX_FAST_MODE_PLUS_FREQ 1000000U
#define upper_32_bits(addr) ((u32)((addr) >> 32))
#define i2c_8bit_addr_from_msg(msg) (((msg)->addr << 1) | ((msg)->flags & I2C_M_RD))
#define dev_dbg(...) ((void)0)
#define dev_err(...) ((void)0)
#define i2c_dump_register(i2c) ((void)0)
#define udelay(us) ((void)0)
#define readw_poll_timeout(addr, val, cond, delay, limit) ((val) = 0, (cond) ? 0 : -ETIMEDOUT)
#define I2C_MAX_HIGH_SPEED_MODE_FREQ 3400000U
#define MTK_SIP_SMC_CMD(n) (n)
#define DIV_ROUND_UP(x, d) (((x) + (d) - 1) / (d))
#include <types.inc>

struct device { struct mtk_i2c *bus; };
struct device_node { u32 id, div, speed; int id_cells; };
struct arm_smccc_res { unsigned long a0; };
static struct {
	bool available, rejected, clock_failure, prepared, enabled, suspended;
	unsigned int calls, id;
} hw;
#define IS_ENABLED(x) (hw.available)
#define dev_get_drvdata(dev) ((dev)->bus)
#define i2c_mark_adapter_suspended(adap) (hw.suspended = true)
#define i2c_mark_adapter_resumed(adap) (hw.suspended = false)
#define i2c_parse_fw_timings(...) ((void)0)
#define of_property_read_bool(np, key) false

static int of_property_read_u32(struct device_node *np, const char *key, u32 *val)
{
	if (!strcmp(key, "clock-div")) *val = np->div;
	else if (!strcmp(key, "clock-frequency")) {
		if (!np->speed) return -EINVAL;
		*val = np->speed;
	} else {
		assert(!strcmp(key, "mediatek,secure-id") && np->id_cells == 1);
		*val = np->id;
	}
	return 0;
}

static int of_property_count_u32_elems(struct device_node *np, const char *key)
{
	assert(!strcmp(key, "mediatek,secure-id"));
	return np->id_cells;
}

static bool of_property_present(struct device_node *np, const char *key)
{
	assert(!strcmp(key, "mediatek,secure-id"));
	return np->id_cells >= 0;
}

static void arm_smccc_smc(unsigned int command, unsigned int id, unsigned int offset,
			 unsigned int mode, int a, int b, int c, int d, struct arm_smccc_res *res)
{
	assert(hw.available && hw.enabled && hw.prepared && command == 0x2a0);
	assert(id == hw.id && offset == 0xf8c && mode == 2 && !a && !b && !c && !d);
	hw.calls++;
	res->a0 = hw.rejected;
}

static int clk_bulk_prepare_enable(int n, struct clk_bulk_data *clks)
{
	assert(n == I2C_MT65XX_CLK_MAX && !hw.enabled && !hw.prepared);
	if (hw.clock_failure) return -EIO;
	hw.enabled = hw.prepared = true;
	return 0;
}

static void clk_bulk_disable(int n, struct clk_bulk_data *clks)
{
	assert(hw.enabled && hw.prepared);
	hw.enabled = false;
}

static void clk_bulk_unprepare(int n, struct clk_bulk_data *clks)
{
	assert(!hw.enabled && hw.prepared);
	hw.prepared = false;
}

static void clk_bulk_disable_unprepare(int n, struct clk_bulk_data *clks)
{
	clk_bulk_disable(n, clks);
	clk_bulk_unprepare(n, clks);
}

enum direction { DMA_TO_DEVICE, DMA_FROM_DEVICE };
enum fault { NONE, TX_ALLOC, TX_MAP, RX_ALLOC, RX_MAP };
enum { SENTINEL = 0xa5, MAX_LEN = 9 };
struct mapping {
	struct i2c_msg *msg;
	u8 *bounce;
	dma_addr_t token;
};
static struct {
	struct mtk_i2c bus;
	u16 regs[0x2000 / sizeof(u16)];
	u32 dma[0x100 / sizeof(u32)];
	struct mapping map[2];
	u8 fifo[8];
	unsigned int pushed, popped, tx, rx, acquired, released, mapped, unmapped;
	unsigned int starts, dma_starts, resets, soft_resets, irq_calls;
	u16 status;
	int expected;
	enum fault fault;
	bool use_dma, failed_setup, waited;
} mock;

static u16 *reg(u16 bank, enum I2C_REGS_OFFSET index)
{
	unsigned int offset = bank + mt6765_compat.regs[index];
	assert(offset % 2 == 0 && offset < sizeof(mock.regs));
	return &mock.regs[offset / 2];
}

#define active(index) (*reg(mock.bus.ch_offset, index))
#define dma_reg(offset) mock.dma[(offset) / sizeof(u32)]

static u16 readw(const void *p)
{
	return *(const u16 *)p;
}

static void writew(u16 value, void *p)
{
	u16 *r = p;
	if (r == &active(OFFSET_INTR_STAT) || r == reg(0, OFFSET_INTR_STAT)) {
		*r &= ~value;
		return;
	}
	if (r == reg(0, OFFSET_SOFTRESET) && (value & I2C_SOFT_RST))
		mock.soft_resets++;
	if (r == &active(OFFSET_START) && (value & I2C_TRANSAC_START)) {
		assert(!mock.starts++ && !mock.failed_setup);
		assert(active(OFFSET_MCU_INTR) == I2C_MCU_INTR_EN);
		assert(active(OFFSET_INTR_MASK) & I2C_TRANSAC_COMP);
		assert(active(OFFSET_INTR_STAT) == 0);
		assert(mock.dma_starts == mock.use_dma);
		assert(mock.pushed == (mock.use_dma ? 0 : mock.tx));
	}
	*r = value;
}

static void writeb(u8 value, void *p)
{
	assert(p == &active(OFFSET_DATA_PORT) && !mock.use_dma && !mock.starts);
	assert(mock.pushed < sizeof(mock.fifo));
	mock.fifo[mock.pushed++] = value;
}

static u8 readb(const void *p)
{
	assert(p == &active(OFFSET_DATA_PORT) && !mock.use_dma && mock.waited);
	assert(!mock.expected && !active(OFFSET_INTR_MASK) && mock.popped < mock.rx);
	return 0x80 + mock.popped++;
}

static void writel(u32 value, void *p)
{
	if (p == &dma_reg(OFFSET_RST) && value == I2C_DMA_HARD_RST) {
		assert(!active(OFFSET_INTR_MASK));
		if (mock.starts) {
			assert(mock.waited && mock.expected && !mock.unmapped && !mock.released);
			mock.resets++;
		}
	}
	if (p == &dma_reg(OFFSET_EN) && value == I2C_DMA_START_EN) {
		assert(mock.use_dma && !mock.dma_starts++ && !mock.starts);
		assert(mock.mapped == (mock.tx && mock.rx ? 2U : 1U));
	}
	*(u32 *)p = value;
}

static u8 *i2c_get_dma_safe_msg_buf(struct i2c_msg *msg, unsigned int threshold)
{
	bool read = msg->flags & I2C_M_RD;
	struct mapping *m = &mock.map[read ? DMA_FROM_DEVICE : DMA_TO_DEVICE];
	assert(mock.use_dma && !m->bounce && msg->len >= threshold);
	if (mock.fault == (read ? RX_ALLOC : TX_ALLOC)) {
		mock.failed_setup = true;
		return NULL;
	}
	m->msg = msg;
	m->bounce = malloc(msg->len);
	assert(m->bounce);
	memcpy(m->bounce, msg->buf, msg->len);
	mock.acquired++;
	return m->bounce;
}

static dma_addr_t dma_map_single(struct device *dev, u8 *buf, size_t len, enum direction dir)
{
	struct mapping *m = &mock.map[dir];
	assert(buf && buf == m->bounce && !m->token && len == m->msg->len);
	if (mock.fault == (dir == DMA_FROM_DEVICE ? RX_MAP : TX_MAP)) {
		mock.failed_setup = true;
		return 0;
	}
	mock.mapped++;
	m->token = 0x100000100ULL + dir * 0x100;
	return m->token;
}

#define dma_mapping_error(dev, addr) (!(addr))

static void dma_unmap_single(struct device *dev, dma_addr_t addr, size_t len, enum direction dir)
{
	struct mapping *m = &mock.map[dir];
	assert(addr && m->token == addr && m->bounce && m->msg->len == len);
	assert(!active(OFFSET_INTR_MASK) && (mock.failed_setup || mock.waited));
	if (mock.waited && mock.expected)
		assert(mock.resets && !dma_reg(OFFSET_RST));
	m->token = 0;
	mock.unmapped++;
}

static void i2c_put_dma_safe_msg_buf(u8 *buf, struct i2c_msg *msg, bool xferred)
{
	bool read = msg->flags & I2C_M_RD;
	struct mapping *m = &mock.map[read ? DMA_FROM_DEVICE : DMA_TO_DEVICE];
	assert(buf && m->bounce == buf && !m->token && m->msg == msg);
	assert(xferred == !mock.expected);
	if (read && xferred)
		memcpy(msg->buf, buf, msg->len);
	free(buf);
	m->bounce = NULL;
	mock.released++;
}

static void reinit_completion(struct completion *c) { c->done = 0; }
static void complete(struct completion *c) { assert(!c->done++); }
static irqreturn_t mtk_i2c_irq(int irqno, void *dev_id);

static void interrupt(u16 bits)
{
	active(OFFSET_INTR_STAT) |= bits;
	assert(mtk_i2c_irq(1, &mock.bus) == IRQ_HANDLED);
	assert(!active(OFFSET_INTR_STAT));
	mock.irq_calls++;
}

static unsigned long wait_for_completion_timeout(struct completion *c, unsigned long timeout)
{
	bool combo = mock.tx && mock.rx;
	u16 control = active(OFFSET_CONTROL);
	assert(timeout && !c->done && mock.starts == 1 && !mock.waited);
	assert(!!(control & I2C_CONTROL_DMA_EN) == mock.use_dma);
	assert(!!(control & I2C_CONTROL_DIR_CHANGE) == combo);
	assert(!!(control & I2C_CONTROL_RS) == combo);
	assert(active(OFFSET_TRANSFER_LEN) == (mock.tx ? mock.tx : mock.rx));
	assert(active(OFFSET_TRANSAC_LEN) == (combo ? 2 : 1));
	if (combo)
		assert(active(OFFSET_TRANSFER_LEN_AUX) == mock.rx);
	if (mock.use_dma && mock.tx) {
		struct mapping *tx = &mock.map[DMA_TO_DEVICE];
		assert(dma_reg(OFFSET_TX_LEN) == mock.tx && tx->token);
		assert(dma_reg(OFFSET_TX_MEM_ADDR) == (u32)tx->token && dma_reg(OFFSET_TX_4G_MODE) == 1);
		assert(!memcmp(tx->bounce, tx->msg->buf, mock.tx));
	}
	if (mock.use_dma && mock.rx) {
		struct mapping *rx = &mock.map[DMA_FROM_DEVICE];
		assert(dma_reg(OFFSET_RX_LEN) == mock.rx && rx->token);
		assert(dma_reg(OFFSET_RX_MEM_ADDR) == (u32)rx->token && dma_reg(OFFSET_RX_4G_MODE) == 1);
		for (unsigned int i = 0; i < mock.rx; i++)
			rx->bounce[i] = 0x80 + i;
	}
	if (mock.status) {
		interrupt(mock.status);
		if (mock.bus.ch_offset && (mock.status == I2C_ACKERR || mock.status == I2C_HS_NACKERR)) {
			assert(!c->done && active(OFFSET_INTR_MASK));
			interrupt(I2C_TRANSAC_COMP);
		}
		assert(c->done == 1);
		if (mock.bus.ch_offset)
			assert(!active(OFFSET_INTR_MASK));
	}
	mock.waited = true;
	return c->done;
}

#include <transfer.inc>

static void run(unsigned int tx, unsigned int rx, bool dma, u16 bank, u16 status,
		int expected, enum fault fault)
{
	u8 out[MAX_LEN], in[MAX_LEN];
	struct i2c_msg msgs[] = {
		{ .addr = 0x32, .len = tx, .buf = out },
		{ .addr = 0x32, .len = rx, .buf = in, .flags = I2C_M_RD },
	};
	memset(in, SENTINEL, sizeof(in));
	for (unsigned int i = 0; i < MAX_LEN; i++)
		out[i] = 0x20 + i;
	memset(&mock, 0, sizeof(mock));
	mock.tx = tx;
	mock.rx = rx;
	mock.expected = expected;
	mock.use_dma = dma;
	mock.fault = fault;
	mock.status = status;
	mock.bus = (struct mtk_i2c) {
		.base = mock.regs, .pdmabase = mock.dma, .ch_offset = bank,
		.dev_comp = &mt6765_compat, .adap.timeout = 1, .speed_hz = 400000,
		.op = tx ? (rx ? I2C_MASTER_WRRD : I2C_MASTER_WR) : I2C_MASTER_RD,
		.irq_stat = I2C_ARB_LOST, .msg_complete.done = 1,
	};
	active(OFFSET_INTR_STAT) = I2C_ACKERR | I2C_TRANSAC_COMP;
	int rc = mtk_i2c_do_transfer(&mock.bus, msgs + !tx, (tx && rx) ? 2 : 1, 0);
	if (rc != expected)
		fprintf(stderr, "tx=%u rx=%u bank=%u status=%u fault=%d rc=%d expected=%d\n",
			tx, rx, bank, status, fault, rc, expected);
	assert(rc == expected && !active(OFFSET_INTR_MASK));
	assert(mock.failed_setup == (fault != NONE));
	assert(mock.acquired == mock.released && mock.mapped == mock.unmapped);
	assert(!mock.map[DMA_TO_DEVICE].bounce && !mock.map[DMA_FROM_DEVICE].bounce);
	assert(!mock.map[DMA_TO_DEVICE].token && !mock.map[DMA_FROM_DEVICE].token);
	if (fault) {
		assert(!mock.starts && !mock.dma_starts && !mock.waited && !mock.irq_calls);
		if (tx && (fault == RX_ALLOC || fault == RX_MAP))
			assert(mock.unmapped == 1);
	} else {
		bool split_ack = bank && (status == I2C_ACKERR || status == I2C_HS_NACKERR);
		unsigned int maps = tx && rx ? 2U : 1U;
		assert(mock.starts == 1 && mock.waited && mock.dma_starts == dma);
		assert(mock.irq_calls == (split_ack ? 2U : !!status));
		assert(mock.resets == !!expected);
		if (split_ack)
			assert(!mock.soft_resets);
		if (expected == -ETIMEDOUT || status == I2C_BUS_ERR)
			assert(mock.soft_resets == 1);
		assert(mock.mapped == (dma ? maps : 0U));
		assert(mock.popped == (!dma && !expected ? rx : 0));
		if (!dma)
			assert(!mock.acquired && !memcmp(mock.fifo, out, tx));
	}
	for (unsigned int i = 0; i < MAX_LEN; i++) {
		assert(out[i] == 0x20 + i);
		assert(in[i] == (!expected && i < rx ? 0x80 + i : SENTINEL));
	}
}

#define COUNT(items) (sizeof(items) / sizeof((items)[0]))

static void check_speed(void)
{
	const struct { u32 parent, div, speed; u16 high, low, hs, timeout; } cases[] = {
		{26000000, 5, 100000, 26, 26, 0, 386},
		{26000000, 5, 400000, 6, 8, 0, 1156},
		{26000000, 5, 1000000, 3, 3, 0, 2600},
		{26000000, 5, 3400000, 7, 0x8407, 0x85, 1300},
		{12800000, 1, 100000, 0x11f, 0x5f, 0, 400},
		{102400000, 8, 100000, 0x11f, 0x5f, 0, 400},
	};
	for (size_t i = 0; i < COUNT(cases); i++) {
		struct mtk_i2c bus = { .clk_src_div = cases[i].div, .speed_hz = cases[i].speed };
		assert(!mtk_i2c_set_speed_mt6765(&bus, cases[i].parent));
		assert(bus.timing_reg == cases[i].high && bus.ltiming_reg == cases[i].low);
		assert(bus.high_speed_reg == cases[i].hs && bus.hw_timeout == cases[i].timeout);
		assert(bus.ac_timing.inter_clk_div == (cases[i].div - 1) * 0x101);
	}
	const u32 invalid[][3] = {
		{26000000, 0, 100000}, {26000000, 9, 100000}, {0, 5, 100000},
		{26000000, 5, 0}, {26000000, 5, 999}, {26000000, 5, 3400001},
		{26000000, 5, 1000}, {1000, 1, 100000},
	};
	for (size_t i = 0; i < COUNT(invalid); i++) {
		struct mtk_i2c bus = { .clk_src_div = invalid[i][1], .speed_hz = invalid[i][2],
				      .timing_reg = 0xdead, .ltiming_reg = 0xbeef };
		assert(mtk_i2c_set_speed_mt6765(&bus, invalid[i][0]) == -EINVAL);
		assert(bus.timing_reg == 0xdead && bus.ltiming_reg == 0xbeef);
	}
	for (u32 div = 1; div <= 8; div++) {
		struct mtk_i2c bus = { .clk_src_div = div, .speed_hz = 100000 };
		assert(!mtk_i2c_set_speed_mt6765(&bus, 26000000));
		assert(bus.ac_timing.inter_clk_div == (div - 1) * 0x101);
	}
}

static void check_setup(void)
{
	struct mtk_i2c_compatible legacy = {0};
	struct device_node np = { .id = 6, .div = 5, .id_cells = 1 };
	struct mtk_i2c other = { .dev_comp = &legacy };
	assert(mtk_i2c_parse_dt(&np, &other) == -EINVAL);
	np.id_cells = -1;
	assert(!mtk_i2c_parse_dt(&np, &other) && !other.ch_offset);
	np.div = 0;
	assert(mtk_i2c_parse_dt(&np, &other) == -EINVAL);
	np.div = 5;
	for (int cells = -1; cells <= 2; cells++) {
		for (unsigned int id = 0; id < 8; id++) {
			bool channel = cells == 1 && (id == 2 || id == 3 || id == 4 || id == 6);
			np.id_cells = cells;
			np.id = id;
			memset(&hw, 0, sizeof(hw));
			memset(&mock, 0, sizeof(mock));
			struct mtk_i2c *bus = &mock.bus;
			struct device dev = { bus };
			*bus = (struct mtk_i2c){ .base = mock.regs, .pdmabase = mock.dma,
				.dev = &dev, .dev_comp = &mt6765_compat };
			int ret = mtk_i2c_parse_dt(&np, bus);
			if (cells != -1 && !channel) {
				assert(ret == -EINVAL && !bus->ch_offset);
				continue;
			}
			assert(!ret && bus->speed_hz == 100000 && bus->clk_src_div == 5);
			assert(bus->ch_offset == (channel ? 0x100 : 0));
			assert(!mtk_i2c_set_speed_mt6765(bus, 26000000));
			hw.id = id;
			hw.clock_failure = true;
			assert(mtk_i2c_prepare_hw(bus) == -EIO && !hw.calls && !bus->clocks_prepared);
			hw.clock_failure = false;
			if (channel) {
				assert(mtk_i2c_prepare_hw(bus) == -EOPNOTSUPP && !hw.calls);
				assert(!hw.prepared && !hw.enabled && !bus->clocks_prepared);
				hw.available = hw.rejected = true;
				assert(mtk_i2c_prepare_hw(bus) == -EIO && hw.calls == 1);
				assert(!mock.soft_resets && !hw.prepared && !hw.enabled && !bus->clocks_prepared);
				hw.rejected = false;
			}
			assert(!mtk_i2c_prepare_hw(bus) && mock.soft_resets == 1);
			assert(hw.calls == (channel ? 2U : 0U));
			assert(hw.prepared && bus->clocks_prepared && !hw.enabled);
			assert(*reg(0, OFFSET_CLOCK_DIV) == 0x404 && *reg(0, OFFSET_HW_TIMEOUT) == 386);
			assert(!mtk_i2c_suspend_noirq(&dev) && !hw.prepared && hw.suspended);
			hw.clock_failure = true;
			assert(mtk_i2c_resume_noirq(&dev) == -EIO && hw.suspended && !hw.prepared);
			hw.clock_failure = false;
			assert(!mtk_i2c_resume_noirq(&dev) && !hw.suspended && hw.prepared && !hw.enabled);
			assert(hw.calls == (channel ? 3U : 0U));
			assert(!mtk_i2c_suspend_noirq(&dev) && !hw.prepared && !bus->clocks_prepared);
		}
	}
}

int main(void)
{
	check_speed();
	check_setup();
	puts("PASS MT6765: timing, DT channel IDs, firmware rejection and clock balancing");
	const struct { unsigned int tx, rx; bool dma; } sizes[] = {
		{1, 0, false}, {8, 0, false}, {0, 1, false}, {0, 8, false},
		{1, 1, false}, {1, 8, false}, {8, 1, false}, {8, 8, false},
		{9, 0, true}, {0, 9, true}, {9, 1, true}, {1, 9, true},
		{9, 8, true}, {8, 9, true}, {9, 9, true},
	};
	const struct { u16 status; int rc; } outcomes[] = {
		{I2C_TRANSAC_COMP, 0}, {I2C_ACKERR, -ENXIO}, {I2C_HS_NACKERR, -ENXIO},
		{I2C_ACKERR | I2C_TRANSAC_COMP, -ENXIO}, {I2C_ARB_LOST, -EAGAIN},
		{I2C_TIMEOUT, -ETIMEDOUT}, {0, -ETIMEDOUT}, {I2C_BUS_ERR, -EIO},
		{I2C_TRANSAC_COMP | I2C_DMAERR, -EIO},
	};
	const u16 banks[] = {0, I2C_AP_CHANNEL_OFFSET};
	unsigned int transfers = 0, failures = 0;
	for (size_t b = 0; b < COUNT(banks); b++) {
		for (size_t i = 0; i < COUNT(sizes); i++) {
			unsigned int tx = sizes[i].tx, rx = sizes[i].rx;
			for (size_t j = 0; j < COUNT(outcomes); j++) {
				run(tx, rx, sizes[i].dma, banks[b], outcomes[j].status, outcomes[j].rc, NONE);
				transfers++;
			}
			if (!sizes[i].dma)
				continue;
			for (enum fault f = TX_ALLOC; f <= RX_MAP; f++) {
				if (f <= TX_MAP ? !tx : !rx)
					continue;
				run(tx, rx, true, banks[b], 0, -ENOMEM, f);
				failures++;
			}
		}
	}
	printf("PASS MT6765: %u FIFO/DMA transfers, %u DMA setup failures, IRQ/recovery and copy-back\n",
	       transfers, failures);
	return 0;
}
