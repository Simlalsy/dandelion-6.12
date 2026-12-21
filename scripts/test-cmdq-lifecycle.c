// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64, dma_addr_t;
struct device { struct cmdq *q; };
struct mbox_controller { struct device *dev; struct mbox_chan *chans; };
struct mbox_chan {
	struct mbox_controller *mbox;
	void *cl, *active_req, *con_priv;
	unsigned int msg_count, lock;
};
struct list_head { struct list_head *next, *prev; };
#define __iomem
#define BIT(n) (1UL << (n))
#define USEC_PER_MSEC 1000UL
#define READ_ONCE(x) (x)
#define IS_ALIGNED(x, n) (!((x) & ((n) - 1)))
#define INIT_LIST_HEAD(h) do { (h)->next = (h); (h)->prev = (h); } while (0)
#define list_empty(h) ((h)->next == (h))
#define list_is_last(e, h) ((e)->next == (h))
#define entry(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define list_first_entry_or_null(h, t, m) (list_empty(h) ? NULL : entry((h)->next, t, m))
#define list_last_entry(h, t, m) entry((h)->prev, t, m)
#define list_next_entry(e, m) entry((e)->m.next, typeof(*(e)), m)
#define next_or_null(e, h, m) (list_is_last(&(e)->m, h) ? NULL : list_next_entry(e, m))
#define list_for_each_entry(e, h, m) \
	for ((e) = list_first_entry_or_null(h, typeof(*(e)), m); (e); (e) = next_or_null(e, h, m))
#define list_for_each_entry_safe(e, tmp, h, m) \
	for ((e) = list_first_entry_or_null(h, typeof(*(e)), m); \
	     (e) && (((tmp) = next_or_null(e, h, m)), 1); (e) = (tmp))
static void list_del(struct list_head *e)
{
	e->next->prev = e->prev;
	e->prev->next = e->next;
	e->next = e->prev = NULL;
}
static void list_move_tail(struct list_head *e, struct list_head *h)
{
	list_del(e);
	e->prev = h->prev;
	e->next = h;
	h->prev->next = e;
	h->prev = e;
}
#define spin_lock_irqsave(p, f) do { assert(!*(p)); *(p) = 1; (f) = 1; } while (0)
#define spin_unlock_irqrestore(p, f) do { assert(*(p) && (f)); *(p) = 0; } while (0)
#define dev_get_drvdata(d) ((d)->q)
#define dev_err(...) ((void)0)
#define dev_err_ratelimited(...) ((void)0)
#define WARN_ON(x) ((void)(x))
#define EXPORT_SYMBOL_GPL(x)
#define smp_mb() ((void)0)
#define dma_sync_single_for_cpu(d, ...) ((void)(d))
#define dma_sync_single_for_device(d, ...) ((void)(d))
#include <types.inc>

static struct {
	struct cmdq q;
	struct gce_plat plat;
	struct device dev;
	struct cmdq_thread thread;
	struct mbox_chan chan;
	struct cmdq_pkt pkt[3];
	u64 commands[3][4];
	u32 regs[CMDQ_THR_SIZE / 4];
	int rc[3], callbacks[3], order[3], total, live, power, starts, resets;
	int fail_reset, fail_suspend, fail_pm, retries;
	bool fail_alloc, interrupt_on_retry;
	u64 timeout_us;
} m;
static int failures;
static const char *label;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", label, __LINE__, #x); failures++; } } while (0)
#define reg(n) m.regs[(n) / 4]
#define queue (&m.thread.task_busy_list)
#define kzalloc(n, gfp) allocate(n)
static void *allocate(size_t n)
{
	assert(n == sizeof(struct cmdq_task));
	if (m.fail_alloc) return NULL;
	m.live++;
	return calloc(1, n);
}
static void kfree(void *ptr) { assert(ptr && m.live > 0); m.live--; free(ptr); }

static u32 readl(const void *p) { return *(const u32 *)p; }
static void writel(u32 v, void *ptr)
{
	u32 *p = ptr;
	assert(p >= m.regs && p < m.regs + CMDQ_THR_SIZE / 4);
	if (p == &reg(CMDQ_THR_IRQ_STATUS)) { *p &= v; return; }
	*p = v;
	if (p == &reg(CMDQ_THR_WARM_RESET) && v) {
		m.resets++;
		if (m.fail_reset) { m.fail_reset--; return; }
		memset(m.regs, 0, sizeof(m.regs));
	}
	if (p == &reg(CMDQ_THR_SUSPEND_TASK)) {
		if (v && m.fail_suspend) { m.fail_suspend--; return; }
		reg(CMDQ_THR_CURR_STATUS) = v ? CMDQ_THR_STATUS_SUSPENDED : 0;
	}
	if (p == &reg(CMDQ_THR_ENABLE_TASK) && v) m.starts++;
}
#define readl_poll_timeout_atomic(ptr, v, cond, delay, us) ({ \
	if ((ptr) == (void *)&reg(CMDQ_THR_ENABLE_TASK)) m.timeout_us = (us); \
	(v) = readl(ptr); (cond) ? 0 : -ETIMEDOUT; })

static int pm_get(bool legacy)
{
	assert(!m.chan.lock);
	if (m.fail_pm) { m.fail_pm--; m.power += legacy; return -EIO; }
	m.power++;
	return 0;
}
#define pm_runtime_get_sync(dev) pm_get(true)
#define pm_runtime_resume_and_get(dev) pm_get(false)
#define pm_runtime_mark_last_busy(dev) assert(m.power > 0)
#define pm_runtime_put_autosuspend(dev) do { assert(m.power > 0); m.power--; } while (0)
static void interrupt(u32 status, dma_addr_t pc);
static inline void msleep(unsigned int ms)
{
	assert(!m.chan.lock && !m.power && ms > 0 && ++m.retries < 8);
	CHECK(!m.total && !list_empty(queue));
	if (m.interrupt_on_retry) {
		m.interrupt_on_retry = false;
		interrupt(CMDQ_THR_IRQ_DONE, m.pkt[0].pa_base + m.pkt[0].cmd_buf_size);
	}
}
static void mbox_chan_received_data(struct mbox_chan *chan, struct cmdq_cb_data *data)
{
	struct cmdq_task *task;
	int id = data->pkt - m.pkt;
	assert(chan == &m.chan && chan->lock && id >= 0 && id < 3 && m.total < 3);
	CHECK(m.callbacks[id] == 0);
	list_for_each_entry(task, queue, list_entry) CHECK(task->pkt != data->pkt);
	if (reg(CMDQ_THR_ENABLE_TASK)) {
		dma_addr_t pc = (dma_addr_t)reg(CMDQ_THR_CURR_ADDR) << m.plat.shift;
		CHECK(pc < m.pkt[id].pa_base || pc >= m.pkt[id].pa_base + m.pkt[id].cmd_buf_size);
		CHECK(!list_empty(queue));
	}
	CHECK(!reg(CMDQ_THR_WARM_RESET));
	m.callbacks[id]++;
	m.rc[id] = data->sta;
	m.order[m.total++] = id;
}
#include <driver.inc>

static void interrupt(u32 status, dma_addr_t pc)
{
	unsigned long flags;
	reg(CMDQ_THR_IRQ_STATUS) = status;
	reg(CMDQ_THR_CURR_ADDR) = pc >> m.plat.shift;
	spin_lock_irqsave(&m.chan.lock, flags);
	cmdq_thread_irq_handler(&m.q, &m.thread);
	spin_unlock_irqrestore(&m.chan.lock, flags);
}
static void init(const char *name, u8 shift)
{
	assert(!m.live && !m.chan.lock);
	memset(&m, 0, sizeof(m));
	label = name;
	m.dev.q = &m.q;
	m.plat.shift = shift;
	m.q.pdata = &m.plat;
	m.q.mbox.dev = &m.dev;
	m.q.mbox.chans = &m.chan;
	m.q.thread = &m.thread;
	m.thread.chan = &m.chan;
	m.thread.base = m.regs;
	m.chan = (struct mbox_chan){ &m.q.mbox, &m.dev, MBOX_NO_MSG, &m.thread, 0, 0 };
	INIT_LIST_HEAD(queue);
	for (int i = 0; i < 3; i++) {
		m.pkt[i].pa_base = (shift ? 0x100000000ULL : 0) + 0x1000UL * (i + 1);
		m.pkt[i].va_base = m.commands[i];
		m.pkt[i].cmd_buf_size = m.pkt[i].buf_size = sizeof(m.commands[i]);
	}
	assert(!cmdq_mbox_startup(&m.chan));
}
static void enqueue(int i) { assert(!cmdq_mbox_send(&m.chan, &m.pkt[i])); }
static void finish(int total)
{
	cmdq_mbox_stop(&m.chan);
	cmdq_mbox_shutdown(&m.chan);
	CHECK(m.total == total && list_empty(queue) && !m.live && !m.power && !m.chan.lock);
	CHECK(!reg(CMDQ_THR_ENABLE_TASK));
}

static void exercise(u8 shift)
{
	init("stop", shift);
	enqueue(0);
	m.fail_reset = 1;
	cmdq_mbox_stop(&m.chan);
	CHECK(m.retries == 1 && m.rc[0] == -ECONNABORTED);
	finish(1);

	init("power-failure", shift);
	enqueue(0);
	m.fail_pm = 1;
	m.interrupt_on_retry = true;
	cmdq_mbox_stop(&m.chan);
	CHECK(m.retries == 1 && !m.rc[0]);
	finish(1);

	init("done", shift);
	enqueue(0);
	dma_addr_t end = m.pkt[0].pa_base + m.pkt[0].cmd_buf_size;
	interrupt(CMDQ_THR_IRQ_DONE, end - CMDQ_INST_SIZE);
	CHECK(m.total == 1 && m.rc[0] == 0 && !reg(CMDQ_THR_ENABLE_TASK));
	interrupt(CMDQ_THR_IRQ_DONE, end);
	finish(1);

	init("unknown-pc", shift);
	enqueue(0);
	interrupt(CMDQ_THR_IRQ_DONE, end + 64);
	CHECK(!m.total && m.live == 1 && !reg(CMDQ_THR_SUSPEND_TASK));
	finish(1);

	init("redirect", shift);
	enqueue(0); enqueue(1); enqueue(2);
	interrupt(CMDQ_THR_IRQ_ERROR, m.pkt[1].pa_base + CMDQ_INST_SIZE);
	CHECK(m.total == 2 && m.order[0] == 0 && m.order[1] == 1 && m.rc[0] == 0 && m.rc[1] == -ENOEXEC);
	CHECK(reg(CMDQ_THR_CURR_ADDR) == m.pkt[2].pa_base >> shift);
	interrupt(CMDQ_THR_IRQ_DONE, m.pkt[2].pa_base + m.pkt[2].cmd_buf_size);
	CHECK(m.total == 3 && !m.rc[2]);
	finish(3);

	init("irq-reset", shift);
	enqueue(0);
	m.fail_reset = 1;
	interrupt(CMDQ_THR_IRQ_DONE, end);
	CHECK(!m.total && m.live == 1);
	finish(1);

	init("wfe", shift);
	enqueue(0);
	reg(CMDQ_THR_WAIT_TOKEN) = CMDQ_THR_IS_WAITING;
	CHECK(!cmdq_mbox_flush(&m.chan, 20));
	CHECK(m.total == 1 && m.rc[0] == -ECONNABORTED && !m.power);
	finish(1);

	init("flush-timeout", shift);
	enqueue(0);
	CHECK(cmdq_mbox_flush(&m.chan, 23) == -ETIMEDOUT);
	CHECK(m.timeout_us == 23000 && !m.power && !m.total);
	finish(1);

	init("flush-pm", shift);
	m.fail_pm = 1;
	CHECK(cmdq_mbox_flush(&m.chan, 1) == -EIO && !m.power);
	finish(0);

	init("submit-reset", shift);
	m.fail_reset = 1;
	CHECK(cmdq_mbox_send(&m.chan, &m.pkt[0]) == -EFAULT && !m.live && !m.starts);
	finish(0);

	init("submit-refusal", shift);
	m.q.suspended = true;
	CHECK(cmdq_mbox_send(&m.chan, &m.pkt[0]) == -EHOSTDOWN);
	m.q.suspended = false;
	m.fail_alloc = true;
	CHECK(cmdq_mbox_send(&m.chan, &m.pkt[0]) == -ENOMEM);
	m.fail_alloc = false;
	CHECK(!m.starts && !m.live && !m.total);
	enqueue(0);
	CHECK(cmdq_mbox_send(&m.chan, &m.pkt[0]) == -EBUSY);
	CHECK(m.live == 1 && !m.total);
	finish(1);

	init("multiple-retries", shift);
	enqueue(0); enqueue(1);
	m.fail_pm = 1;
	m.fail_reset = 2;
	cmdq_mbox_stop(&m.chan);
	CHECK(m.retries == 3 && m.total == 2 && m.order[0] == 0 && m.order[1] == 1);
	CHECK(m.rc[0] == -ECONNABORTED && m.rc[1] == -ECONNABORTED);
	finish(2);

	init("irq-suspend", shift);
	enqueue(0);
	m.fail_suspend = 1;
	interrupt(CMDQ_THR_IRQ_DONE, end);
	CHECK(m.live == 1 && !m.total && !reg(CMDQ_THR_SUSPEND_TASK));
	interrupt(CMDQ_THR_IRQ_DONE, end);
	CHECK(m.total == 1 && m.rc[0] == 0);
	finish(1);

	init("irq-next-packet", shift);
	enqueue(0); enqueue(1);
	interrupt(CMDQ_THR_IRQ_DONE, m.pkt[1].pa_base + CMDQ_INST_SIZE);
	CHECK(m.total == 1 && !m.rc[0] && m.live == 1 && reg(CMDQ_THR_ENABLE_TASK));
	interrupt(CMDQ_THR_IRQ_ERROR, m.pkt[1].pa_base + CMDQ_INST_SIZE);
	CHECK(m.rc[1] == -ENOEXEC && !m.live);
	finish(2);

	init("wfe-failure", shift);
	enqueue(0);
	reg(CMDQ_THR_WAIT_TOKEN) = CMDQ_THR_IS_WAITING;
	m.fail_suspend = 1;
	CHECK(cmdq_mbox_flush(&m.chan, 4) == -EFAULT && !m.total && !m.power);
	m.fail_reset = 1;
	CHECK(cmdq_mbox_flush(&m.chan, 4) == -EFAULT && !m.total && !m.power);
	reg(CMDQ_THR_WAIT_TOKEN) = 0;
	CHECK(cmdq_mbox_flush(&m.chan, 4) == -EAGAIN && !m.total && !m.power);
	finish(1);

	init("submit-suspend", shift);
	enqueue(0);
	m.fail_suspend = 1;
	CHECK(cmdq_mbox_send(&m.chan, &m.pkt[1]) == -EFAULT && m.live == 1);
	CHECK(!reg(CMDQ_THR_SUSPEND_TASK));
	finish(1);
}

int main(void)
{
	exercise(0);
	exercise(3);
	if (failures) { printf("FAIL CMDQ: %d lifecycle checks\n", failures); return 1; }
	puts("PASS CMDQ: IRQ, redirect, stop, reset retry, flush, PM and 32/35-bit DMA");
	return 0;
}
