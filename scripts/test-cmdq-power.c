// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t dma_addr_t;
typedef int irqreturn_t;
struct device { struct cmdq *q; };
struct platform_device { struct device dev; };
struct mbox_chan { void *con_priv; int lock; };
struct mbox_controller {
	struct device *dev;
	struct mbox_chan *chans;
	int num_chans;
	const void *ops, *of_xlate;
	bool txdone_irq, txdone_poll;
};
struct list_head { bool busy; };
#define __iomem
#define BIT(n) (1UL << (n))
#define GENMASK(h, l) ((BIT((h) + 1) - 1) & ~(BIT(l) - 1))
#define DMA_BIT_MASK(n) ((1ULL << (n)) - 1)
#define INIT_LIST_HEAD(h) ((h)->busy = false)
#define list_empty(h) (!(h)->busy)
#define IS_ENABLED(x) (x)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define smp_load_acquire(p) (*(p))
#define smp_store_release(p, v) (*(p) = (v))
#define smp_mb() ((void)0)
#define dev_get_drvdata(d) ((d)->q)
#define platform_get_drvdata(p) ((p)->dev.q)
#define platform_set_drvdata(p, q) (platform_get_drvdata(p) = (q))
#define dev_err(...) ((void)0)
#define dev_dbg(...) ((void)0)
#define dev_err_probe(dev, err, ...) (err)
#define IRQ_NONE 0
#define IRQ_HANDLED 1
#define for_each_clear_bit(i, x, n) for ((i) = 0; (i) < (n); (i)++) if (!(*(x) & BIT(i)))
#define spin_lock_irqsave(p, f) do { assert(m.registered && !*(p)); *(p) = 1; (f) = 1; } while (0)
#define spin_unlock_irqrestore(p, f) do { assert(*(p) && (f)); *(p) = 0; } while (0)
#include <types.inc>

enum fault { GOOD, MASK, PREPARE, ACTION, ENABLE, REQUEST, PM, REGISTER, RESUME, SUSPEND };
static struct {
	struct platform_device pdev;
	struct cmdq q;
	struct gce_plat platform;
	struct cmdq_thread threads[16];
	struct mbox_chan channels[16];
	u32 regs[0x1000 / 4];
	int allocations, references, reads, writes, syncs;
	unsigned long handled;
	bool prepared, powered, registered, requested, active, pm_enabled;
	void (*cleanup)(void *);
	enum fault fault;
} m;
static int cmdq_mbox_chan_ops;
#define cmdq_xlate NULL
#define devm_kzalloc(dev, n, gfp) (&m.q)
#define devm_kcalloc(dev, n, size, gfp) array(n, size)
#define devm_platform_ioremap_resource(pdev, n) m.regs
#define IS_ERR(x) false
#define PTR_ERR(x) (-ENOMEM)
#define platform_get_irq(pdev, idx) 23
#define device_get_match_data(dev) (&m.platform)
#define cmdq_get_clocks(dev, q) 0
#define pm_runtime_set_autosuspend_delay(dev, delay) assert((delay) == 100)
#define pm_runtime_use_autosuspend(dev) assert(m.pm_enabled)
#define pm_runtime_mark_last_busy(dev) assert(m.references == 1)
#define pm_runtime_put_autosuspend(dev) assert(m.references-- == 1)
#define devm_request_irq(dev, irq, handler, mode, name, q) request(handler, q)

static void *array(size_t n, size_t size)
{
	assert(n == 16);
	if (!m.allocations++) {
		assert(size == sizeof(*m.channels));
		return m.channels;
	}
	assert(size == sizeof(*m.threads));
	return m.threads;
}
static int dma_set_mask_and_coherent(struct device *dev, uint64_t mask)
{
	assert(mask == (m.platform.shift ? 0x7ffffffffULL : 0xffffffffULL));
	return m.fault == MASK ? -EIO : 0;
}
static int clk_bulk_prepare(int n, void *clks)
{
	assert(!m.prepared);
	if (m.fault == PREPARE) return -EIO;
	m.prepared = true;
	return 0;
}
static int clk_bulk_enable(int n, void *clks)
{
	assert(m.prepared && !m.powered);
	if (m.fault == ENABLE) return -EIO;
	m.powered = true;
	return 0;
}
static void clk_bulk_disable(int n, void *clks)
{
	assert(m.powered && !m.references);
	m.powered = false;
}
static void clk_bulk_unprepare(int n, void *clks)
{
	assert(!m.powered && m.prepared && !m.registered && !m.requested && !m.pm_enabled);
	m.prepared = false;
}
static int devm_add_action_or_reset(struct device *dev, void (*action)(void *), void *data)
{
	assert(m.prepared && !m.cleanup && data == &m.q);
	if (m.fault == ACTION) { action(data); return -ENOMEM; }
	m.cleanup = action;
	return 0;
}
static u32 readl(void *ptr)
{
	assert(m.requested && m.registered && m.powered && m.q.irq_ready);
	assert(m.references == CONFIG_PM && ptr == &m.regs[CMDQ_CURR_IRQ_STATUS / 4]);
	m.reads++;
	return *(u32 *)ptr;
}
static void writel(u32 value, void *ptr)
{
	assert(m.powered && ptr >= (void *)m.regs && ptr < (void *)(m.regs + 1024));
	m.writes++;
	*(u32 *)ptr = value;
}
static void cmdq_thread_irq_handler(struct cmdq *q, struct cmdq_thread *thread)
{
	int i = thread - m.threads;
	assert(q == &m.q && i >= 0 && i < 16 && m.channels[i].lock == 1);
	m.handled |= BIT(i);
}
static int request(irqreturn_t (*handler)(int, void *), struct cmdq *q)
{
	assert(!q->irq_ready && !m.registered && !m.powered && m.prepared);
	if (m.fault == REQUEST) return -EIO;
	m.requested = true;
	assert(handler(q->irq, q) == IRQ_NONE && !m.reads);
	return 0;
}
static void synchronize_irq(int irq)
{
	assert(irq == 23 && m.requested && !m.q.irq_ready && m.q.suspended);
	m.syncs++;
}
static int devm_pm_runtime_enable(struct device *dev)
{
	assert(m.requested && !m.q.irq_ready);
	if (m.fault == PM) return -EIO;
	m.pm_enabled = true;
	return 0;
}
static int devm_mbox_controller_register(struct device *dev, struct mbox_controller *ctl)
{
	assert(m.pm_enabled && !m.q.irq_ready && ctl->num_chans == 16);
	if (m.fault == REGISTER) return -EIO;
	m.registered = true;
	return 0;
}
static int pm_runtime_get_if_active(struct device *dev)
{
	assert(CONFIG_PM && m.pm_enabled && m.q.irq_ready && !m.references);
	if (!m.active) return 0;
	return ++m.references;
}
static int pm_runtime_force_suspend(struct device *dev)
{
	assert(!m.q.irq_ready && m.syncs && !m.references);
	return m.fault == SUSPEND ? -EIO : 0;
}
static int pm_runtime_force_resume(struct device *dev)
{
	assert(!m.q.irq_ready && m.q.suspended);
	return m.fault == RESUME ? -EIO : 0;
}
#include <driver.inc>

static void teardown(void)
{
	assert(!m.q.irq_ready && !m.references);
	m.registered = m.pm_enabled = m.requested = false;
	if (m.cleanup) m.cleanup(&m.q);
	assert(!m.prepared && !m.powered && !m.q.clocks_enabled);
}
static void setup(enum fault fault, u8 shift)
{
	memset(&m, 0, sizeof(m));
	m.platform = (struct gce_plat){ .thread_nr = 16, .gce_num = 1, .shift = shift,
				      .control_by_sw = !!shift, .sw_ddr_en = !!shift };
	m.fault = fault;
	int rc = cmdq_probe(&m.pdev);
	if (fault != GOOD) {
		assert(rc == (fault == ACTION ? -ENOMEM : -EIO));
		if (fault <= ENABLE) assert(!m.writes);
		teardown();
		return;
	}
	assert(!rc && m.q.irq_ready && m.registered && !m.references && !m.reads);
	assert(m.q.irq_mask == 0xffff && m.regs[CMDQ_SYNC_TOKEN_UPDATE / 4] == CMDQ_MAX_EVENT);
	assert(m.powered == !CONFIG_PM);
}
static void exercise(u8 shift)
{
	for (enum fault i = MASK; i <= REGISTER; ++i) setup(i, shift);
	setup(GOOD, shift);
	struct device *dev = &m.pdev.dev;
	if (CONFIG_PM) {
		assert(cmdq_irq_handler(23, &m.q) == IRQ_NONE && !m.reads && !m.references);
		m.fault = ENABLE;
		assert(cmdq_runtime_resume(dev) == -EIO && !m.powered && !m.q.clocks_enabled);
		m.fault = GOOD;
		assert(!cmdq_runtime_resume(dev) && m.powered && m.q.clocks_enabled);
		m.active = true;
	}
	m.regs[CMDQ_CURR_IRQ_STATUS / 4] = 0xffff;
	assert(cmdq_irq_handler(23, &m.q) == IRQ_NONE && m.reads == 1 && !m.references);
	m.regs[CMDQ_CURR_IRQ_STATUS / 4] = 0x7ffe;
	assert(cmdq_irq_handler(23, &m.q) == IRQ_HANDLED && m.handled == 0x8001 && !m.references);
	m.threads[15].task_busy_list.busy = true;
	assert(cmdq_suspend(dev) == -EBUSY && !m.syncs && !m.q.suspended && m.q.irq_ready);
	m.threads[15].task_busy_list.busy = false;
	m.fault = SUSPEND;
	assert(cmdq_suspend(dev) == -EIO && m.syncs == 1 && !m.q.suspended && m.q.irq_ready);
	m.fault = GOOD;
	assert(!cmdq_suspend(dev) && m.q.suspended && !m.q.irq_ready && m.syncs == 2);
	assert(cmdq_irq_handler(23, &m.q) == IRQ_NONE && m.reads == 2);
	m.fault = RESUME;
	assert(cmdq_resume(dev) == -EIO && m.q.suspended && !m.q.irq_ready);
	m.fault = GOOD;
	assert(!cmdq_resume(dev) && !m.q.suspended && m.q.irq_ready);
	if (CONFIG_PM && shift) {
		assert(!cmdq_runtime_suspend(dev));
		m.active = false;
	}
	cmdq_remove(&m.pdev);
	assert(!m.q.irq_ready && m.q.suspended && m.syncs == 3 && m.prepared);
	assert(cmdq_irq_handler(23, &m.q) == IRQ_NONE && m.reads == 2);
	teardown();
}
int main(void)
{
	exercise(0);
	exercise(3);
	printf("PASS CMDQ PM=%d: DMA masks, 14 probe failures, IRQ gate, suspend/resume, cleanup\n", CONFIG_PM);
	return 0;
}
