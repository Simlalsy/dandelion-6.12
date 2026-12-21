// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

struct list_head { struct list_head *next, *prev; };
struct file;
typedef unsigned int u32;
#include <ut_drv.h>
#include <teei_ioc.h>

#define BIT(n) (1U << (n))
#define TEEI_BOOT_OK 0
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, val) ((x) = (val))
#define TEEI_BOOT_FOOTPRINT(s) ((void)0)
#define complete(p) ((void)0)
#define wake_up(p) ((void)0)
#define IMSG_ERROR(...) ((void)0)
#define IMSG_DEBUG(...) ((void)0)
#define IMSG_WARN(...) ((void)0)
#define IMSG_INFO(...) ((void)0)
#define IMSG_PRINTK capture
#define mutex_lock(p) assert(!locked++)
#define mutex_unlock(p) assert(locked-- == 1)
#define kfree free
#define kzalloc(n, gfp) (no_alloc ? NULL : calloc(1, n))
#define copy_to_user copy_from_user
#define entry_of(p) ((struct ut_drv_entry *)((char *)(p) - offsetof(struct ut_drv_entry, list)))
#define list_for_each_entry(obj, head, member) \
	for (struct list_head *it = (head)->next; it != (head) && ((obj) = entry_of(it)); it = it->next)

static struct list_head ut_drv_list = { &ut_drv_list, &ut_drv_list };
struct task_struct { int id; } caller;
#define current (&caller)
struct tee_context {
	struct task_struct *load_owner;
	const char *load_source;
	int load_err;
};
static struct tee_context tee;
static struct TEEC_Context ut_drv_context;
static bool is_context_init, no_alloc;
static unsigned int spi_ready_flag, teei_flags;
static int teei_init_started, locked, framework_rc, framework_calls;
static unsigned int opens, closes, invokes, origin = TEEC_ORIGIN_TEE;
static TEEC_Result context_rc, open_rc, invoke_rc;
static char records[MAX_DRV_UUIDS + 1][160], begin[MAX_DRV_UUIDS][64];
static unsigned int lines, started;
static const char *backend = "reply";
static int backend_err;

static void list_add_tail(struct list_head *item, struct list_head *head)
{
	item->prev = head->prev;
	item->next = head;
	head->prev->next = item;
	head->prev = item;
}

static void list_del(struct list_head *item)
{
	item->next->prev = item->prev;
	item->prev->next = item->next;
}

static int atomic_cmpxchg(int *ptr, int old, int value)
{
	int before = *ptr;
	if (before == old)
		*ptr = value;
	return before;
}

static int copy_from_user(void *dest, const void *src, size_t n)
{
	if (!src || !dest)
		return 1;
	memcpy(dest, src, n);
	return 0;
}

static int is_teei_ready(void) { return teei_flags; }
static int init_teei_framework(void) { framework_calls++; return framework_rc; }

static void capture(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void capture(const char *fmt, ...)
{
	va_list args;
	assert(!locked && lines <= MAX_DRV_UUIDS);
	va_start(args, fmt);
	int n = vsnprintf(records[lines], sizeof(records[0]), fmt, args);
	va_end(args);
	assert(n > 0 && (size_t)n < sizeof(records[0]));
	if (!strncmp(records[lines], "TEEI load begin ", 16)) {
		assert(started == lines && started < MAX_DRV_UUIDS && (size_t)n < sizeof(begin[0]));
		memcpy(begin[started++], records[lines], n + 1);
		return;
	}
	assert(tee.load_owner == NULL);
	lines++;
}

static void note(const char *source, int err)
{
	if (!tee.load_owner)
		return;
	assert(locked && tee.load_owner == current && started == lines + 1);
	assert(!strcmp(tee.load_source, "client") && !tee.load_err);
	tee.load_source = source;
	tee.load_err = err;
}

TEEC_Result TEEC_InitializeContext(const char *name, struct TEEC_Context *ctx)
{
	assert(!strcmp(name, "bta_loader") && ctx == &ut_drv_context);
	ctx->tee = context_rc ? NULL : &tee;
	return context_rc;
}

TEEC_Result TEEC_OpenSession(struct TEEC_Context *ctx, struct TEEC_Session *session,
		const struct TEEC_UUID *uuid, u32 method, const void *data,
		struct TEEC_Operation *op, u32 *from)
{
	assert(ctx == &ut_drv_context && method == TEEC_LOGIN_PUBLIC && !data && !op && from);
	*from = origin;
	note(open_rc ? backend : "reply", open_rc ? backend_err : 0);
	if (!open_rc) {
		session->ctx = ctx;
		opens++;
	}
	return open_rc;
}

TEEC_Result TEEC_InvokeCommand(struct TEEC_Session *session, u32 command,
		struct TEEC_Operation *op, u32 *from)
{
	const struct ut_drv_param zero = { .cmd_id = UT_DRV_GET_DRIVER_ID };
	assert(session->ctx == &ut_drv_context && command == UT_DRV_GET_DRIVER_ID && from);
	assert(op->paramTypes == TEEC_PARAM_TYPES(TEEC_MEMREF_TEMP_INPUT,
			TEEC_VALUE_OUTPUT, TEEC_NONE, TEEC_NONE));
	assert(op->params[0].tmpref.size == sizeof(zero));
	assert(!memcmp(op->params[0].tmpref.buffer, &zero, sizeof(zero)));
	invokes++;
	note(backend, backend_err);
	*from = origin;
	op->params[1].value.a = 47;
	return invoke_rc;
}

void TEEC_CloseSession(struct TEEC_Session *session)
{
	assert(session->ctx == &ut_drv_context);
	session->ctx = NULL;
	assert(++closes <= opens);
}

static unsigned int sampled;

static inline void teei_vfs_checkpoint(unsigned int after)
{
	assert(!locked && teei_flags && after == lines && after == started);
	assert(after <= MAX_DRV_UUIDS && after == sampled);
	sampled++;
}

#include <loader.inc>

static long start(struct init_param *arg)
{
	return teei_config_ioctl(NULL, TEEI_CONFIG_IOCTL_INIT_TEEI, (unsigned long)arg);
}

static void expect(const char *stage, int rc, u32 gp, u32 from)
{
	const char *source = !strcmp(stage, "open") || !strcmp(stage, "id") ? backend : "none";
	const char *err = !backend_err ? "none" : backend_err == -ENOMEM ? "nomem" :
		backend_err == -EINVAL ? "invalid" : "other";
	char suffix[64] = {0}, expected[160];
	if (traced) {
		assert(started == 1 && !strcmp(begin[0], "TEEI load begin slot=1 kind=drv\n"));
		snprintf(suffix, sizeof(suffix), " source=%s err=%s", source, err);
	}
	snprintf(expected, sizeof(expected),
		"TEEI load slot=1 kind=drv stage=%s rc=%d gp=0x%08x origin=%u%s\n",
		stage, rc, gp, from, suffix);
	assert(lines == 1 && !strcmp(records[0], expected));
	started = lines = 0;
	assert(!locked && opens == closes && ut_drv_list.next == &ut_drv_list);
}

int main(int argc, char **argv)
{
	struct init_param arg = {0};
	for (unsigned int i = 0; i < MAX_DRV_UUIDS; i++)
		snprintf(arg.uuids[i], sizeof(arg.uuids[i]), "%032x", i + 1);
	assert(start(NULL) == -EINVAL);
	arg.uuid_count = MAX_DRV_UUIDS + 1;
	assert(start(&arg) == -EINVAL);
	arg.uuid_count = 1;
	char *id = arg.uuids[0];
	id[UUID_LEN] = 'x';
	assert(start(&arg) == -EINVAL);
	id[UUID_LEN] = 0;
	id[0] = 'g';
	assert(start(&arg) == -EINVAL && !framework_calls && !lines);
	id[0] = '0';
	framework_rc = 5;
	assert(start(&arg) == 5 && !teei_flags && !lines);
	assert(start(&arg) == -EBUSY && framework_calls == 1);
	teei_init_started = framework_rc = 0;
	assert(tz_load_request(id, false, 1) == -EBUSY);
	expect("not_ready", -EBUSY, 0, 0);
	teei_flags = 1;
	context_rc = TEEC_ERROR_ITEM_NOT_FOUND;
	assert(tz_load_request(id, false, 1) == -EINVAL);
	expect("context", -EINVAL, context_rc, 0);
	context_rc = 0;
	no_alloc = true;
	assert(tz_load_request(id, false, 1) == -ENOMEM);
	expect("alloc", -ENOMEM, 0, 0);
	no_alloc = false;
	open_rc = TEEC_ERROR_COMMUNICATION;
	for (origin = 0; origin <= 5; origin++) {
		assert(tz_load_request(id, false, 1) == -EIO);
		expect("open", -EIO, open_rc, origin <= 4 ? origin : 0);
	}
	if (traced) {
		origin = TEEC_ORIGIN_COMMS;
		backend = "forward";
		backend_err = -ENOMEM;
		assert(tz_load_request(id, false, 1) == -EIO);
		expect("open", -EIO, open_rc, origin);
		backend = "unpack";
		backend_err = -EINVAL;
		assert(tz_load_request(id, false, 1) == -EIO);
		expect("open", -EIO, open_rc, origin);
		backend = "pack";
		backend_err = -ERANGE;
		open_rc = TEEC_ERROR_GENERIC;
		assert(tz_load_request(id, false, 1) == -EIO);
		expect("open", -EIO, open_rc, origin);
		backend = "reply";
		backend_err = 0;
	}
	open_rc = 0;
	origin = TEEC_ORIGIN_TRUSTED_APP;
	invoke_rc = TEEC_ERROR_GENERIC;
	assert(tz_load_request(id, false, 1) == -EIO);
	expect("id", -EIO, invoke_rc, origin);
	assert(closes == 1 && invokes == 1);
	struct TEEC_UUID other = { .timeLow = 7 };
	invoke_rc = 0;
	assert(!tz_load_drv(&other) && !lines);
	assert(find_ut_drv_entry_by_uuid(&other)->driver_id == 47);
	assert(!unload_ut_drv(&other) && opens == closes);
	teei_flags = 0;
	arg.uuid_count = MAX_DRV_UUIDS;
	arg.flag = BIT(0) | BIT(29);
	memcpy(arg.uuids[1], arg.uuids[0], UUID_LEN + 1);
	invoke_rc = TEEC_ERROR_GENERIC;
	assert(!start(&arg) && arg.flag == 1 && framework_calls == 2);
	assert(lines == 31 && opens == 31 && invokes == 29 && closes == 29);
	assert(started == (traced ? 30U : 0U));
	for (unsigned int i = 0; i < 30; i++) {
		const char *kind = i == 0 || i == 29 ? "ta" : "drv";
		const char *stage = i == 1 ? "duplicate" : i == 0 || i == 29 ? "linked" : "id";
		bool failed = i >= 2 && i < 29;
		char want[160];
		if (traced) {
			snprintf(want, sizeof(want), "TEEI load begin slot=%u kind=%s\n", i + 1, kind);
			assert(!strcmp(begin[i], want));
		}
		snprintf(want, sizeof(want),
			"TEEI load slot=%u kind=%s stage=%s rc=%d gp=0x%08x origin=%u%s\n",
			i + 1, kind, stage, failed ? -EIO : 0, failed ? invoke_rc : 0,
			failed ? origin : 0, !traced ? "" : i == 1 ?
			" source=none err=none" : " source=reply err=none");
		assert(!strcmp(records[i], want));
	}
	assert(!strcmp(records[30], "TEEI load requests=30 failed=27\n"));
	assert(!start(&arg) && lines == 31 && framework_calls == 2);
	assert(sampled == (checkpoints ? 31U : 0U));
	for (unsigned int i = 0; i < lines; i++) {
		assert(!strstr(records[i], id));
		if (argc == 2) {
			if (checkpoints)
				printf("T92: VFS after=%u notify=%u read=%u write=%u intr=0\n",
				       i, i + 7, i + 7, i + 7);
			if (i < started)
				fputs(begin[i], stdout);
			fputs(records[i], stdout);
		}
	}
	while (ut_drv_list.next != &ut_drv_list)
		unload_ut_drv(&entry_of(ut_drv_list.next)->uuid);
	assert(!locked && opens == closes && closes == 31);
	if (argc == 1)
		puts("PASS loader: validation, re-entry, 7 stages, origins, mixed 30 (27 failures), session cleanup");
	return 0;
}
