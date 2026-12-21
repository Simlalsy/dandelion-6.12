// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;
typedef u64 phys_addr_t;
#define BIT(n) (1U << (n))
#define __aligned(n) __attribute__((aligned(n)))
#include <tee.h>
#include <tee_client_api.h>
#include <optee_msg.h>

struct task_struct { int unused; };
struct list_head { struct list_head *next; };
struct soter_session { struct list_head list_node; u32 session_id; };
struct soter_context_data { int mutex; struct list_head sess_list; };
struct tee_context {
	struct soter_context_data *data;
	struct task_struct *load_owner;
	const char *load_source;
	int load_err;
};
struct tee_shm { struct optee_msg_arg *msg; };
struct tee_param {
	u64 attr;
	union {
		struct { size_t shm_offs, size; struct tee_shm *shm; } memref;
		struct { u64 a, b, c; } value;
	} u;
};

#define isee_shm_get_pa(...) (abort(), -EINVAL)
#define isee_shm_get_pa_range(...) (abort(), -EINVAL)
#define isee_to_msg_param soter_pack
#include <soter-pack.inc>
#undef isee_to_msg_param

#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, value) ((x) = (value))
#define IS_ERR(p) ((p) == &bad_shm)
#define PTR_ERR(p) (assert(IS_ERR(p)), -ENOSPC)
#define mutex_lock(p) assert(!(*(p))++)
#define mutex_unlock(p) assert((*(p))-- == 1)
#define kzalloc(n, flags) (fault == SESSION ? NULL : calloc(1, n))
#define kfree free
#define teei_capi_ready 1
#define msleep(ms) abort()

enum fault { OK, GP, SHM, PACK, SESSION, FORWARD, UNPACK, BOTH };
enum owner_mode { ACTIVE, OTHER, DISABLED, PRIOR_ERROR };
enum { SESSION_ID = 3, FUNC = 7, TOKEN = 1, CANCEL = 9, N = TEEC_CONFIG_PAYLOAD_REF_COUNT };
_Static_assert(N == 4 && TEE_IOCTL_UUID_LEN == 16, "Soter open request layout");
static const uint8_t target_uuid[TEE_IOCTL_UUID_LEN] = {
	1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
};
static struct task_struct caller, other, *current;
static struct tee_shm shm, bad_shm;
static struct tee_param params[N];
static enum fault fault;
static bool opening;
static unsigned int packed, forwarded, unpacked, closed;

static void list_add(struct list_head *node, struct list_head *head)
{
	assert(!head->next);
	head->next = node;
}

static struct soter_session *find_session(struct soter_context_data *data, u32 id)
{
	struct soter_session *s = (struct soter_session *)data->sess_list.next;
	assert(data->mutex == 1 && id == SESSION_ID);
	return s && s->session_id == id ? s : NULL;
}

static int soter_close_session(struct tee_context *ctx, u32 id)
{
	struct list_head *head = &ctx->data->sess_list;
	struct soter_session *s = (struct soter_session *)head->next;
	assert(opening && !ctx->data->mutex);
	if (!s)
		return -EINVAL;
	assert(s->session_id == id && !closed++);
	head->next = NULL;
	free(s);
	return 0;
}

static struct tee_shm *get_msg_arg(struct tee_context *ctx, size_t count,
		struct optee_msg_arg **msg, phys_addr_t *token)
{
	assert(!ctx->data->mutex && !shm.msg && count == (opening ? N + 2 : N));
	if (fault == SHM)
		return &bad_shm;
	shm.msg = calloc(1, OPTEE_MSG_GET_ARG_SIZE(count));
	assert(shm.msg);
	shm.msg->num_params = count;
	*msg = shm.msg;
	*token = TOKEN;
	return &shm;
}

static void isee_shm_free(struct tee_shm *mem)
{
	assert(mem == &shm && mem->msg);
	free(mem->msg);
	mem->msg = NULL;
}

static int isee_to_msg_param(struct optee_msg_param *dst, size_t n,
		const struct tee_param *src)
{
	assert(!packed++ && src == params && n == N);
	assert(dst == shm.msg->params + (opening ? 2 : 0));
	if (fault == PACK)
		return -ERANGE;
	/* A missing NONE write must not pass just because get_msg_arg() zeroed the buffer. */
	memset(dst, 0xa5, n * sizeof(*dst));
	return soter_pack(dst, n, src);
}

static int soter_do_call_with_arg(struct tee_context *ctx, phys_addr_t token)
{
	struct optee_msg_arg *m = shm.msg;
	assert(!ctx->data->mutex && packed == 1 && !forwarded++);
	assert(token == TOKEN && m && m->cancel_id == CANCEL);
	if (opening) {
		const struct optee_msg_param none = { .attr = OPTEE_MSG_ATTR_TYPE_NONE };
		assert(m->cmd == OPTEE_MSG_CMD_OPEN_SESSION && m->num_params == N + 2);
		/* Vendor Soter puts the destination in both META slots, even for PUBLIC. */
		for (size_t i = 0; i < 2; i++) {
			assert(m->params[i].attr == (OPTEE_MSG_ATTR_TYPE_VALUE_INPUT | OPTEE_MSG_ATTR_META));
			assert(!memcmp(&m->params[i].u.value, target_uuid, sizeof(target_uuid)));
		}
		assert(m->params[0].u.value.c == 0);
		assert(m->params[1].u.value.c == TEE_IOCTL_LOGIN_PUBLIC);
		for (size_t i = 2; i < N + 2; i++)
			assert(!memcmp(&m->params[i], &none, sizeof(none)));
	} else {
		assert(m->cmd == OPTEE_MSG_CMD_INVOKE_COMMAND);
		assert(m->session == SESSION_ID && m->func == FUNC);
	}
	if (fault == FORWARD || fault == BOTH)
		return -EAGAIN;
	m->ret = fault == GP ? TEEC_ERROR_GENERIC : TEEC_SUCCESS;
	m->ret_origin = TEEC_ORIGIN_TRUSTED_APP;
	if (opening && !m->ret)
		m->session = SESSION_ID;
	return 0;
}

static int isee_from_msg_param(struct tee_param *dst, size_t n,
		const struct optee_msg_param *src)
{
	assert(forwarded == 1 && !unpacked++ && dst == params && n == N);
	assert(src == shm.msg->params + (opening ? 2 : 0));
	return fault == UNPACK || fault == BOTH ? -EBADMSG : 0;
}

#include <soter-load.inc>

static void check(bool open, enum owner_mode mode, enum fault fail,
		const char *source, int err, int expected_rc, u32 gp, u32 origin)
{
	struct soter_context_data data = {0};
	struct tee_context ctx = { .data = &data };
	struct soter_session existing = { .session_id = SESSION_ID };
	struct tee_ioctl_open_session_arg oa = {
		.num_params = N, .cancel_id = CANCEL, .clnt_login = TEE_IOCTL_LOGIN_PUBLIC,
	};
	struct tee_ioctl_invoke_arg ia = {
		.num_params = N, .cancel_id = CANCEL, .session = SESSION_ID, .func = FUNC,
	};
	memcpy(oa.uuid, target_uuid, sizeof(target_uuid));
	for (size_t i = 0; i < sizeof(oa.clnt_uuid); i++)
		oa.clnt_uuid[i] = 0xff - target_uuid[i];
	opening = open;
	fault = fail;
	packed = forwarded = unpacked = closed = 0;
	current = mode == OTHER ? &other : &caller;
	if (mode != DISABLED) {
		ctx.load_owner = &caller;
		ctx.load_source = "client";
		ctx.load_err = mode == PRIOR_ERROR ? -EBUSY : 0;
	}
	if (!open && fail != SESSION)
		data.sess_list.next = &existing.list_node;
	int rc = open ? soter_open_session(&ctx, &oa, params) : soter_invoke_func(&ctx, &ia, params);
	assert(rc == expected_rc);
	assert((open ? oa.ret : ia.ret) == gp && (open ? oa.ret_origin : ia.ret_origin) == origin);
	assert(!shm.msg && !data.mutex);
	assert(packed == (fail != SHM && (open || fail != SESSION)));
	assert(forwarded == (expected_rc == 0) && unpacked == forwarded);
	if (open && !rc && !gp) {
		assert(oa.session == SESSION_ID && data.sess_list.next && !closed);
		assert(!soter_close_session(&ctx, oa.session));
	} else if (open) {
		assert(!data.sess_list.next && closed == (fail == UNPACK));
	} else {
		assert(data.sess_list.next == (fail == SESSION ? NULL : &existing.list_node));
	}
	if (mode == DISABLED) {
		assert(!ctx.load_owner && !ctx.load_source && !ctx.load_err);
	} else {
		assert(ctx.load_owner == &caller && ctx.load_source);
		assert(!strcmp(ctx.load_source, mode == ACTIVE ? source : "client"));
		assert(ctx.load_err == (mode == ACTIVE ? err : mode == PRIOR_ERROR ? -EBUSY : 0));
	}
}

int main(void)
{
	for (int open = 0; open <= 1; open++) {
		int session_rc = open ? -ENOMEM : -EINVAL;
		for (enum owner_mode mode = ACTIVE; mode <= PRIOR_ERROR; mode++) {
			check(open, mode, OK, "reply", 0, 0, TEEC_SUCCESS, TEEC_ORIGIN_TRUSTED_APP);
			check(open, mode, GP, "reply", 0, 0, TEEC_ERROR_GENERIC, TEEC_ORIGIN_TRUSTED_APP);
			check(open, mode, SHM, "shm", -ENOSPC, -ENOSPC, 0, 0);
			check(open, mode, PACK, "pack", -ERANGE, -ERANGE, 0, 0);
			check(open, mode, SESSION, "session", session_rc, session_rc, 0, 0);
			check(open, mode, FORWARD, "forward", -EAGAIN, 0, TEEC_ERROR_COMMUNICATION, TEEC_ORIGIN_COMMS);
			check(open, mode, UNPACK, "unpack", -EBADMSG, 0, TEEC_ERROR_COMMUNICATION, TEEC_ORIGIN_COMMS);
			check(open, mode, BOTH, "forward", -EAGAIN, 0, TEEC_ERROR_COMMUNICATION, TEEC_ORIGIN_COMMS);
		}
	}
	puts("PASS Soter: 64 open/invoke cases, owner isolation, first error, GP returns and cleanup; "
	     "PUBLIC open: 2 destination META + 4 NONE");
	return 0;
}
