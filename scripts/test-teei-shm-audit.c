// SPDX-License-Identifier: GPL-2.0
/*
 * Host audit harness for the TEEI tee_core/tee_shm/soter boundary.
 * The Python runner extracts the real functions from the kernel tree into
 * shm-audit.inc. The definitions below are host-only mirrors of the vendor
 * headers, with locking, IDR lookup, refcounts and the dma-buf release
 * callback replaced by observable stubs.
 */
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sanitizer/asan_interface.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef u64 phys_addr_t;
#define BIT(n) (1U << (n))
#define __aligned(n) __attribute__((aligned(n)))
#define __user
#include <tee.h>
#include <tee_client_api.h>
#include <optee_msg.h>

/* Mirrors of the subsets of tee_drv.h and tee_private.h used by the extracted code. */
#define TEE_SHM_MAPPED		BIT(0)
#define TEE_SHM_DMA_BUF		BIT(1)

struct tee_shm;
struct host_mutex { int locked; };
struct host_idr { struct tee_shm *slot[16]; };
struct tee_device { struct host_mutex mutex; struct host_idr idr; };
struct tee_context { struct tee_device *teedev; };
struct dma_buf { int refs; struct tee_shm *owner; };

struct tee_shm {
	struct tee_device *teedev;
	struct tee_context *ctx;
	phys_addr_t paddr;
	void *kaddr;
	size_t size;
	struct dma_buf *dmabuf;
	u32 flags;
	int id;
};

struct tee_param {
	u64 attr;
	union {
		struct {
			size_t shm_offs;
			size_t size;
			struct tee_shm *shm;
		} memref;
		struct { u64 a, b, c; } value;
	} u;
};

static unsigned int host_get_refs;
static unsigned int host_puts;
static unsigned int host_private_frees;
static unsigned int host_dma_releases;

static void host_mutex_lock(struct host_mutex *m)
{
	assert(!m->locked);
	m->locked = 1;
}

static void host_mutex_unlock(struct host_mutex *m)
{
	assert(m->locked);
	m->locked = 0;
}

#define mutex_lock(m) host_mutex_lock(m)
#define mutex_unlock(m) host_mutex_unlock(m)
#define ERR_PTR(e) ((void *)(intptr_t)(long)(e))
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095L)
#define PTR_ERR(p) ((long)(intptr_t)(p))
#define copy_from_user(dst, src, n) (memcpy((dst), (src), (n)), 0)

static struct tee_shm *idr_find(struct host_idr *idr, int id)
{
	if (id < 0 || id >= (int)(sizeof(idr->slot) / sizeof(idr->slot[0])))
		return NULL;
	return idr->slot[id];
}

static inline void get_dma_buf(struct dma_buf *dmabuf)
{
	assert(dmabuf && dmabuf->refs > 0);
	dmabuf->refs++;
	host_get_refs++;
}

/* Release callback normally reached from fput() -> dma_buf_release(). */
static void dma_buf_put(struct dma_buf *dmabuf)
{
	assert(dmabuf && dmabuf->refs > 0);
	host_puts++;
	if (--dmabuf->refs == 0) {
		host_dma_releases++;
		free(dmabuf->owner);
	}
}

/* The vendor driver frees private (non-dma-buf) shm synchronously. */
static void tee_shm_release(struct tee_shm *shm)
{
	assert(!(shm->flags & TEE_SHM_DMA_BUF));
	host_private_frees++;
	free(shm);
}

#include "shm-audit.inc"

#define BOUND_ID 7
#define PRIVATE_ID 9
#define DMA_ID 10
#define SHM_SIZE ((u64)4096)
#define SHM_PADDR ((phys_addr_t)0x10000000)

static int test_memref_bounds(struct tee_device *dev, struct tee_context *ctx)
{
	static const struct {
		const char *name;
		u64 offs;
		u64 size;
		bool valid;
	} cases[] = {
		{ "full buffer", 0, SHM_SIZE, true },
		{ "tail ends exactly at size", 64, SHM_SIZE - 64, true },
		{ "size one byte past end", 0, SHM_SIZE + 1, false },
		{ "offset plus oversized length", 64, 5000, false },
		{ "offset equal to size, nonzero length", SHM_SIZE, 1, false },
		{ "offset plus length wraps u64", 64, UINT64_MAX, false },
	};
	struct dma_buf db = { .refs = 1, .owner = NULL };
	struct tee_shm shm;
	int failures = 0;
	size_t i;

	memset(&shm, 0, sizeof(shm));
	shm.teedev = dev;
	shm.ctx = ctx;
	shm.paddr = SHM_PADDR;
	shm.size = SHM_SIZE;
	shm.dmabuf = &db;
	shm.flags = TEE_SHM_MAPPED | TEE_SHM_DMA_BUF;
	shm.id = BOUND_ID;
	dev->idr.slot[BOUND_ID] = &shm;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct tee_ioctl_param ip = {
			.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INPUT,
			.a = cases[i].offs,
			.b = cases[i].size,
			.c = BOUND_ID,
		};
		struct tee_param params[1];
		struct optee_msg_param mp;
		u64 forwarded_size = 0, forwarded_pa = 0;
		bool accepted = false, descriptor_ok = true;
		int rc, pack_rc = 0;

		memset(params, 0, sizeof(params));
		memset(&mp, 0, sizeof(mp));
		assert(db.refs == 1);
		rc = params_from_user(ctx, params, 1, &ip);
		if (!rc) {
			pack_rc = isee_to_msg_param(&mp, 1, params);
			accepted = pack_rc == 0;
			if (accepted) {
				forwarded_size = mp.u.tmem.size;
				forwarded_pa = mp.u.tmem.buf_ptr;
				descriptor_ok =
					mp.attr == OPTEE_MSG_ATTR_TYPE_TMEM_INPUT &&
					forwarded_size == cases[i].size &&
					forwarded_pa == (u64)(SHM_PADDR + cases[i].offs) &&
					mp.u.tmem.shm_ref == (u64)(uintptr_t)&shm;
			}
			assert(params[0].u.memref.shm == &shm);
			isee_shm_put(params[0].u.memref.shm);
		}
		assert(db.refs == 1);
		if (accepted != cases[i].valid || (accepted && !descriptor_ok)) {
			failures++;
			printf("FAIL bounds[%s]: offs=%" PRIu64 " size=%" PRIu64
			       " shm.size=%" PRIu64 ": params_from_user=%d pack=%d"
			       " accepted=%d forwarded_pa=0x%" PRIx64
			       " forwarded_size=%" PRIu64 "\n",
			       cases[i].name, cases[i].offs, cases[i].size, SHM_SIZE,
			       rc, pack_rc, accepted, forwarded_pa, forwarded_size);
		} else if (accepted) {
			printf("PASS bounds[%s]: valid memref packed as tmem pa=0x%" PRIx64
			       " size=%" PRIu64 "\n", cases[i].name, forwarded_pa,
			       forwarded_size);
		} else {
			printf("PASS bounds[%s]: invalid memref rejected (%d)\n",
			       cases[i].name, rc ? rc : pack_rc);
		}
	}
	dev->idr.slot[BOUND_ID] = NULL;
	return failures;
}

static int test_kernel_memref_bounds(void)
{
	static const struct {
		const char *name;
		u64 offs;
		u64 size;
		bool valid;
	} cases[] = {
		{ "kernel full buffer", 0, SHM_SIZE, true },
		{ "kernel tail ends exactly at size", 64, SHM_SIZE - 64, true },
		{ "kernel size one byte past end", 0, SHM_SIZE + 1, false },
		{ "kernel offset plus oversized length", 64, 5000, false },
		{ "kernel offset plus length wraps u64", 64, UINT64_MAX, false },
	};
	struct tee_shm shm;
	int failures = 0;
	size_t i;

	memset(&shm, 0, sizeof(shm));
	shm.paddr = SHM_PADDR;
	shm.size = SHM_SIZE;
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct tee_param p = {
			.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INPUT,
			.u.memref = { .shm_offs = cases[i].offs, .size = cases[i].size, .shm = &shm },
		};
		struct optee_msg_param mp;
		int rc;

		memset(&mp, 0, sizeof(mp));
		rc = isee_to_msg_param(&mp, 1, &p);
		if (cases[i].valid) {
			if (rc || mp.attr != OPTEE_MSG_ATTR_TYPE_TMEM_INPUT ||
			    mp.u.tmem.buf_ptr != SHM_PADDR + cases[i].offs ||
			    mp.u.tmem.size != cases[i].size ||
			    mp.u.tmem.shm_ref != (u64)(uintptr_t)&shm) {
				printf("FAIL bounds[%s]: rc=%d valid descriptor changed\n", cases[i].name, rc);
				failures++;
			} else {
				printf("PASS bounds[%s]: valid descriptor directly accepted\n", cases[i].name);
			}
		} else if (rc != -EINVAL) {
			printf("FAIL bounds[%s]: rc=%d forwarded_size=%" PRIu64 "\n",
			       cases[i].name, rc, (u64)mp.u.tmem.size);
			failures++;
		} else {
			printf("PASS bounds[%s]: invalid descriptor rejected (%d)\n", cases[i].name, rc);
		}
	}
	return failures;
}

static int test_private_shm_lookup(struct tee_device *dev, struct tee_context *ctx)
{
	unsigned int gets_before = host_get_refs;
	unsigned int frees_before = host_private_frees;
	struct tee_shm *producer, *borrowed;
	unsigned int borrowed_refs;
	struct tee_ioctl_param ip = {
		.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INPUT,
		.a = 0,
		.b = 0,
		.c = PRIVATE_ID,
	};
	struct tee_param params[1];
	bool poisoned;
	int rc;

	/* Same state as get_msg_arg(): TEE_SHM_MAPPED only, idr-allocated id. */
	producer = calloc(1, sizeof(*producer));
	assert(producer);
	producer->teedev = dev;
	producer->ctx = ctx;
	producer->paddr = SHM_PADDR + 0x10000;
	producer->kaddr = (void *)0x20000;
	producer->size = 4096;
	producer->flags = TEE_SHM_MAPPED;
	producer->id = PRIVATE_ID;
	dev->idr.slot[PRIVATE_ID] = producer;

	memset(params, 0, sizeof(params));
	rc = params_from_user(ctx, params, 1, &ip);
	if (rc) {
		printf("PASS shm-ref[private]: ioctl params reject non-dma-buf shm (%d)\n", rc);
		dev->idr.slot[PRIVATE_ID] = NULL;
		free(producer);
		return 0;
	}
	borrowed = params[0].u.memref.shm;
	borrowed_refs = host_get_refs - gets_before;
	assert(borrowed == producer);
	/* The producer finishes its syscall and drops the only ownership. */
	isee_shm_free(borrowed);
	dev->idr.slot[PRIVATE_ID] = NULL;
	assert(host_private_frees - frees_before == 1);
	poisoned = __asan_address_is_poisoned((void *)borrowed);
	if (borrowed_refs == 0 && poisoned) {
		printf("FAIL shm-ref[private]: id=%d TEE_SHM_MAPPED-only shm looked up"
		       " with borrow_refs=%u; producer isee_shm_free freed it and ASan"
		       " reports the returned pointer poisoned (dangling)\n",
		       PRIVATE_ID, borrowed_refs);
		return 1;
	}
	printf("FAIL shm-ref[private]: unexpected refs=%u poisoned=%d\n",
	       borrowed_refs, poisoned);
	return 1;
}

static int test_dma_shm_control(struct tee_device *dev, struct tee_context *ctx)
{
	unsigned int gets_before = host_get_refs;
	unsigned int puts_before = host_puts;
	unsigned int releases_before = host_dma_releases;
	struct dma_buf db = { .refs = 1, .owner = NULL };
	struct tee_shm *shm = calloc(1, sizeof(*shm));
	struct tee_shm *borrowed;
	bool ok = true;

	assert(shm);
	shm->teedev = dev;
	shm->ctx = ctx;
	shm->paddr = SHM_PADDR + 0x20000;
	shm->size = SHM_SIZE;
	shm->dmabuf = &db;
	shm->flags = TEE_SHM_MAPPED | TEE_SHM_DMA_BUF;
	shm->id = DMA_ID;
	db.owner = shm;
	dev->idr.slot[DMA_ID] = shm;

	borrowed = isee_shm_get_from_id(ctx, DMA_ID);
	ok &= borrowed == shm && !IS_ERR(borrowed);
	ok &= db.refs == 2 && host_get_refs - gets_before == 1;
	isee_shm_free(shm);
	ok &= db.refs == 1 && host_dma_releases == releases_before;
	ok &= !__asan_address_is_poisoned((void *)borrowed);
	isee_shm_put(borrowed);
	ok &= db.refs == 0 && host_dma_releases - releases_before == 1;
	ok &= host_puts - puts_before == 2;
	ok &= __asan_address_is_poisoned((void *)borrowed);
	dev->idr.slot[DMA_ID] = NULL;
	if (!ok) {
		printf("FAIL shm-ref[dma-control]: refcount lifecycle did not behave as expected\n");
		return 1;
	}
	printf("PASS shm-ref[dma-control]: get_dma_buf held the DMABUF object across isee_shm_free until isee_shm_put\n");
	return 0;
}

int main(void)
{
	struct tee_device dev;
	struct tee_context ctx;
	int failures = 0;

	memset(&dev, 0, sizeof(dev));
	memset(&ctx, 0, sizeof(ctx));
	ctx.teedev = &dev;
	printf("TEEI shared-memory audit host harness (ASan + UBSan)\n");
	failures += test_memref_bounds(&dev, &ctx);
	failures += test_kernel_memref_bounds();
	failures += test_private_shm_lookup(&dev, &ctx);
	failures += test_dma_shm_control(&dev, &ctx);
	if (failures)
		printf("FAIL: %d audit case(s) reproduced a defect\n", failures);
	else
		printf("PASS: memref bounds and shared-memory lookup reference rules hold\n");
	return failures ? 1 : 0;
}
