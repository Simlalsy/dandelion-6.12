// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/types.h>
#include <TEEI.h>

#define __user
#define ERESTARTSYS 512
typedef atomic_int atomic_t;
#define ATOMIC_INIT(n) ATOMIC_VAR_INIT(n)
#define atomic_read(p) atomic_load(p)
#define atomic_inc(p) ((void)atomic_fetch_add(p, 1))

struct file;
static unsigned char *daulOS_VFS_share_mem;
static struct signal_state {
	unsigned int pending;
	bool interrupt;
} rd, wr;
static bool fail_copy;
static unsigned int flushes;
static size_t flushed;

static int take(struct signal_state *s, int interrupted)
{
	if (s->interrupt) {
		s->interrupt = false;
		return interrupted;
	}
	assert(s->pending);
	s->pending--;
	return 0;
}

#ifdef VFS_RDWR_SEM
#define VFS_rd_sem rd
#define VFS_wr_sem wr
#define up(s) ((s)->pending++)
#define down_interruptible(s) take(s, -EINTR)
#else
#define VFS_rd_comp rd
#define VFS_wr_comp wr
#define complete(s) ((s)->pending++)
#define wait_for_completion_interruptible(s) take(s, -ERESTARTSYS)

static unsigned int read_interrupts;

static void IMSG_ERROR(const char *fmt, const char *fn, int line)
{
	assert(!strcmp(fmt, "[%s][%d] wait_for_completion was interrupt\n"));
	assert(!strcmp(fn, "tz_vfs_read") && line > 0);
	read_interrupts++;
}
#endif

static size_t copy_user(void *dst, const void *src, size_t n)
{
	if (fail_copy)
		return n;
	memcpy(dst, src, n);
	return 0;
}

#define copy_to_user(dst, src, n) (assert((src) == daulOS_VFS_share_mem), copy_user(dst, src, n))
#define copy_from_user(dst, src, n) (assert((dst) == daulOS_VFS_share_mem), copy_user(dst, src, n))

static void Flush_Dcache_By_Area(unsigned long start, unsigned long end)
{
	assert(start == (unsigned long)daulOS_VFS_share_mem && end >= start);
	flushed = end - start;
	flushes++;
}

static bool expecting;
static unsigned int expected[5];

static void IMSG_PRINTK(const char *fmt, unsigned int after, unsigned int notify,
		unsigned int reads, unsigned int writes, unsigned int intr)
{
	assert(expecting);
	assert(!strcmp(fmt, "T92: VFS after=%u notify=%u read=%u write=%u intr=%u\n"));
	assert(after == expected[0] && notify == expected[1] && reads == expected[2]);
	assert(writes == expected[3] && intr == expected[4]);
	expecting = false;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include <vfs-trace.inc>
#pragma GCC diagnostic pop

static void expect(unsigned int after, unsigned int notify, unsigned int reads,
		unsigned int writes, unsigned int intr)
{
	expected[0] = after;
	expected[1] = notify;
	expected[2] = reads;
	expected[3] = writes;
	expected[4] = intr;
	expecting = true;
	teei_vfs_checkpoint(after);
	assert(!expecting);
}

int main(void)
{
	static union {
		struct TEEI_vfs_command cmd;
		unsigned char bytes[VFS_SIZE];
	} shared;
	static char user[VFS_SIZE];
	const size_t n = sizeof(shared.cmd);
	const size_t lengths[] = { n, VFS_SIZE, 0 };

	memset(shared.bytes, 0x5a, sizeof(shared.bytes));
	shared.cmd.cmd_size = 1;
	daulOS_VFS_share_mem = shared.bytes;
	expect(0, 0, 0, 0, 0);
	assert(tz_vfs_read(NULL, NULL, n, NULL) == -EINVAL);
	assert(tz_vfs_write(NULL, NULL, n, NULL) == -EINVAL);
	assert(tz_vfs_read(NULL, user, VFS_SIZE + 1, NULL) == -EINVAL);
	assert(tz_vfs_write(NULL, user, VFS_SIZE + 1, NULL) == -EINVAL);
	daulOS_VFS_share_mem = NULL;
	assert(notify_vfs_handle() == 0);
	assert(tz_vfs_read(NULL, user, n, NULL) == -EINVAL);
	assert(tz_vfs_write(NULL, user, n, NULL) == -EINVAL);
	daulOS_VFS_share_mem = shared.bytes;
	expect(1, 1, 0, 0, 0);
	wr.interrupt = true;
	assert(wait_for_vfs_done() == 0 && !wr.interrupt);
	expect(2, 1, 0, 0, 1);

	fail_copy = true;
	assert(notify_vfs_handle() == 0);
	assert(tz_vfs_read(NULL, user, n, NULL) == -EFAULT);
	assert(tz_vfs_write(NULL, user, n, NULL) == -EFAULT);
	assert(!flushes && !wr.pending && !rd.pending);
	expect(3, 2, 0, 0, 1);
	fail_copy = false;

	for (unsigned int i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
		size_t length = lengths[i];
		assert(notify_vfs_handle() == 0 && rd.pending == 1);
		expect(4 + i, 3 + i, i, i, 1);
		assert(tz_vfs_read(NULL, user, length, NULL) == (ssize_t)length);
		assert(!rd.pending && !memcmp(user, shared.bytes, length));
		expect(4 + i, 3 + i, i + 1, i, 1);
		memset(user, 0x31 + i, length);
		assert(tz_vfs_write(NULL, user, length, NULL) == 0);
		assert(flushes == i + 1 && flushed == length && !memcmp(user, shared.bytes, length));
		assert(wr.pending == 1);
		expect(4 + i, 3 + i, i + 1, i + 1, 1);
		assert(wait_for_vfs_done() == 0 && !wr.pending);
	}
	expect(21, 5, 3, 3, 1);
	rd.interrupt = true;
#ifdef VFS_RDWR_SEM
	/* The original semaphore read ignores -EINTR and continues copying. */
	assert(tz_vfs_read(NULL, user, n, NULL) == (ssize_t)n);
	expect(22, 5, 4, 3, 1);
#else
	assert(tz_vfs_read(NULL, user, n, NULL) == -ERESTARTSYS);
	assert(read_interrupts == 1);
	expect(22, 5, 3, 3, 1);
#endif
	assert(!rd.interrupt && !rd.pending);
	return 0;
}
