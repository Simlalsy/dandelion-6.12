// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

struct list_head { struct list_head *next, *prev; };
struct completion { unsigned int done; };
#include <tz_dcih.h>

#define SZ_4K 4096U
#define ROUND_UP(n, size) (((n) + (size) - 1) & ~((size) - 1))
#define get_order(size) (assert((size) == SZ_4K), 0U)
#define kzalloc(size, flags) calloc(1, size)
#define kfree free
#define __get_free_pages(flags, order) alloc_page(order)
#define virt_to_phys(ptr) (assert((unsigned long)(ptr) == page), FAKE_PA)
#define init_completion(p) ((p)->done = 0)
#define complete(p) ((p)->done++)
#define IMSG_DEBUG(...) ((void)0)
#define IMSG_INFO(...) ((void)0)
#define IMSG_ERROR(...) ((void)0)
#define LIST_HEAD(name) struct list_head name = { &name, &name }
#define list_for_each_entry(obj, head, member) \
	for (struct list_head *it = (head)->next; it != (head) && \
		((obj) = (struct dcih_reg_info *)((char *)it - offsetof(struct dcih_reg_info, member))); \
		it = it->next)

enum { BUFFER_SIZE = 512, FAKE_PA = 0x2000 };
static struct ut_drv_entry driver = { .driver_id = 1 };
static unsigned long page;
static unsigned int allocations, releases, calls, failures;
static uint32_t expected_cmd, output;
static TEEC_Result result;

static unsigned long alloc_page(unsigned int order)
{
	assert(!order && !page);
	page = (unsigned long)calloc(1, SZ_4K);
	assert(page);
	allocations++;
	return page;
}

static void free_pages(unsigned long addr, unsigned int order)
{
	assert(!order && page && addr == page);
	free((void *)addr);
	page = 0;
	releases++;
}

static void list_add_tail(struct list_head *item, struct list_head *head)
{
	assert(head->next == head && head->prev == head);
	item->prev = head;
	item->next = head;
	head->next = head->prev = item;
}

static void list_del(struct list_head *item)
{
	item->next->prev = item->prev;
	item->prev->next = item->next;
}

struct ut_drv_entry *find_ut_drv_entry_by_driver_id(uint32_t id)
{
	return id == driver.driver_id ? &driver : NULL;
}

TEEC_Result TEEC_InvokeCommand(struct TEEC_Session *session, uint32_t cmd,
		struct TEEC_Operation *op, uint32_t *origin)
{
	assert(page && session == &driver.session && cmd == expected_cmd && origin);
	assert(op->paramTypes == TEEC_PARAM_TYPES(TEEC_MEMREF_TEMP_INPUT,
		TEEC_VALUE_OUTPUT, TEEC_NONE, TEEC_NONE));
	const struct ut_drv_param *param = op->params[0].tmpref.buffer;
	assert(param && op->params[0].tmpref.size == sizeof(*param));
	assert(param->cmd_id == cmd && !op->params[1].value.a);
	if (cmd == UT_DRV_NOTIFY_FROM_REE) {
		assert(!param->u.notify_from_ree.cmd && !param->u.notify_from_ree.data);
	} else {
		assert(param->u.reg_dci_buf.phy_addr == FAKE_PA);
		assert(param->u.reg_dci_buf.buf_size == BUFFER_SIZE);
	}
	calls++;
	*origin = TEEC_ORIGIN_TRUSTED_APP;
	op->params[1].value.a = output;
	return result;
}

#include <dcih.inc>

static int run(uint32_t cmd, TEEC_Result gp, uint32_t value)
{
	unsigned int before = calls;
	int rc;
	expected_cmd = cmd;
	result = gp;
	output = value;
	switch (cmd) {
	case UT_DRV_REGISTER_DCI_BUFFER:
		rc = tz_create_share_buffer(driver.driver_id, BUFFER_SIZE);
		break;
	case UT_DRV_FREE_DCI_BUFFER:
		rc = tz_free_share_buffer(driver.driver_id);
		break;
	case UT_DRV_NOTIFY_FROM_REE:
		rc = tz_notify_driver(driver.driver_id);
		break;
	default:
		abort();
	}
	assert(calls == before + 1);
	return rc;
}

static bool registered(void)
{
	struct dcih_reg_info *info = find_dcih_reg_info(driver.driver_id);
	if (!info) {
		assert(!page && releases == allocations);
		assert(dcih_register_list.next == &dcih_register_list);
		assert(dcih_register_list.prev == &dcih_register_list);
		return false;
	}
	assert(page && allocations == releases + 1);
	assert(info->drv_info == &driver && info->virt_addr == page);
	assert(tz_get_share_buffer(driver.driver_id) == page);
	return true;
}

static void expect_failure(const char *name, int rc, bool keep)
{
	bool linked = registered();
	if (rc != -EIO || linked != keep) {
		fprintf(stderr, "FAIL %s output=0x%08x rc=%d linked=%d expected_rc=%d expected_linked=%d\n",
			name, output, rc, linked, -EIO, keep);
		failures++;
	}
}

static void release_buffer(void)
{
	assert(!run(UT_DRV_FREE_DCI_BUFFER, TEEC_SUCCESS, 0));
	assert(!registered());
}

int main(void)
{
	const uint32_t outputs[] = { 0, 7, 0x80000001U };
	assert(!registered());
	assert(!run(UT_DRV_REGISTER_DCI_BUFFER, TEEC_SUCCESS, 0) && registered());
	assert(!run(UT_DRV_NOTIFY_FROM_REE, TEEC_SUCCESS, 0) && registered());
	release_buffer();
	for (size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); i++) {
		int rc = run(UT_DRV_REGISTER_DCI_BUFFER, TEEC_ERROR_GENERIC, outputs[i]);
		expect_failure("register", rc, false);
		if (registered())
			release_buffer();

		assert(!run(UT_DRV_REGISTER_DCI_BUFFER, TEEC_SUCCESS, 0) && registered());
		unsigned long saved = page;
		rc = run(UT_DRV_NOTIFY_FROM_REE, TEEC_ERROR_GENERIC, outputs[i]);
		expect_failure("notify", rc, true);
		assert(page == saved);
		rc = run(UT_DRV_FREE_DCI_BUFFER, TEEC_ERROR_GENERIC, outputs[i]);
		expect_failure("release", rc, true);
		if (registered()) {
			assert(page == saved);
			release_buffer();
		}
	}
	assert(!registered() && allocations == 7 && releases == allocations);
	if (failures) {
		fprintf(stderr, "FAIL DCIH: %u/9 command failures mishandled\n", failures);
		return 1;
	}
	puts("PASS DCIH: success, 9 GP failures, release retries and balanced cleanup");
	return 0;
}
