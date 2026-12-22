// SPDX-License-Identifier: GPL-2.0
#include <TEEI.h>

#ifdef ABI_FIXTURE
/* Synthetic directory fields, not a firmware opcode or a real directory token. */
const struct {
	struct TEEI_vfs_command command;
	union TEEI_vfs_response response;
} fixture __attribute__((section(".fixture"))) = {
	.command = {
		.func = 1, .cmd_size = sizeof(struct TEEI_vfs_command),
		.args.func_readdir_args = { .p_dir = 17, .read_count = 9 },
	},
#if __SIZEOF_LONG__ == 4
	.response.p_dir = 23,
#else
	.response.p_dir = (1UL << 32) + 23,
#endif
};
#else
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <queue.inc>

#define __user
#define ERESTARTSYS 512
#define IMSG_ERROR(...) ((void)0)
#define ATOMIC_INIT(n) ATOMIC_VAR_INIT(n)
#define atomic_inc(p) ((void)atomic_fetch_add(p, 1))
typedef atomic_uint atomic_t;
struct file;
struct bdrv_work_struct;
static unsigned char *daulOS_VFS_share_mem;
static unsigned long boot_vfs_addr;
static struct { void *param_buf; unsigned int sysno; } vfs_handler;
static struct { bool nt_t_mutex; } g_nq_stat;
static struct {
	struct NQ_head head;
	struct NQ_entry slots[2];
} queue;
_Static_assert(sizeof(struct NQ_head) == NQ_BLOCK_SIZE && sizeof(struct NQ_entry) == NQ_BLOCK_SIZE,
	       "unexpected notify queue layout");
static unsigned long nt_t_bdrv_buffer;
#define mutex_lock(lock) do { assert(!*(lock)); *(lock) = true; } while (0)
#define mutex_unlock(lock) do { assert(*(lock)); *(lock) = false; } while (0)
#define smp_mb() atomic_thread_fence(memory_order_seq_cst)
#define rmb() atomic_thread_fence(memory_order_acquire)

enum { N_ACK_T_LOAD_IMG, N_INVOKE_T_NQ, N_ADD_TRIGGER_IRQ_COUNT };
enum phase { BOOT, SERVICE };
enum scenario { NORMAL, READ_RETRY, WAIT_INTERRUPTED, FULL_REPLY, LONG_READ,
		WRITE_COPY_FAULT, READ_COPY_FAULT, SCENARIOS };
static enum phase phase;
static enum scenario scenario;
static unsigned int VFS_rd_comp, VFS_wr_comp;
static unsigned int reads, writes, work, triggers, switches, interruptions;
static unsigned int service_acks, boot_acks, early_acks;
static unsigned int cases[SCENARIOS], short_acks, wide_acks, field_differences;
static unsigned int read_faults, write_faults;
static bool fail_write;
static unsigned char request[24], peer_reply[8], full_reply[8];
static const unsigned char *response;
static size_t req_len, resp_len, read_len, sender_width, peer_width;
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian host required");
static union { struct TEEI_vfs_command align; unsigned char bytes[VFS_SIZE]; } buffers[2];
static unsigned char expected[2][VFS_SIZE];
static uint64_t token;

static void complete(unsigned int *pending)
{
	assert(!*pending && daulOS_VFS_share_mem == buffers[phase].bytes);
	if (pending == &VFS_wr_comp)
		assert(writes == 1 && !memcmp(buffers[phase].bytes, response, resp_len));
	else
		assert(pending == &VFS_rd_comp && !reads && !writes);
	++*pending;
}

static int wait_for_completion_interruptible(unsigned int *pending);

static int copy_to_user(void *dst, const void *src, size_t n)
{
	assert(src == buffers[phase].bytes && n == read_len && !reads);
	if (scenario == READ_COPY_FAULT) {
		read_faults++;
		return n;
	}
	reads++;
	memcpy(dst, src, n);
	return 0;
}

static int copy_from_user(void *dst, const void *src, size_t n)
{
	assert(dst == buffers[phase].bytes && n == resp_len && reads == 1 && !writes);
	if (fail_write) {
		write_faults++;
		/* copy_from_user zero-pads only the uncopied portion of the requested span. */
		memcpy(dst, src, n / 2);
		memset((unsigned char *)dst + n / 2, 0, n - n / 2);
		return n - n / 2;
	}
	writes++;
	memcpy(dst, src, n);
	return 0;
}

static int add_work_entry(int type, int cmd, int a, int b, int c)
{
	assert(type == SMC_CALL_TYPE && cmd == (phase == BOOT ? N_ACK_T_LOAD_IMG : N_INVOKE_T_NQ));
	assert(!a && !b && !c && !work++ && reads == 1 && !VFS_rd_comp && !VFS_wr_comp);
	if (scenario == WAIT_INTERRUPTED) {
		assert(!writes && interruptions == 1);
		early_acks++;
	} else {
		unsigned char *reply = buffers[phase].bytes;
		assert(writes == 1);
		if (resp_len < sender_width) {
			uint64_t observed;
			memcpy(&observed, reply, sizeof(observed));
			assert(observed == ((uint64_t)req_len << 32 | 23));
			assert(memcmp(reply, full_reply, sender_width));
			short_acks++;
		} else {
			assert(!memcmp(reply, full_reply, sender_width));
			if (resp_len > sender_width) {
				assert(memcmp(reply + sender_width, request + sender_width,
					      resp_len - sender_width));
				wide_acks++;
			}
		}
	}
	assert(!memcmp(expected, buffers, sizeof(expected)));
	return 0;
}

static void teei_secure_call(int cmd, int a, int b, int c)
{
	assert(phase == SERVICE && work == 1 && g_nq_stat.nt_t_mutex && !triggers++);
	assert(cmd == N_ADD_TRIGGER_IRQ_COUNT && !a && !b && !c);
	struct NQ_entry *ack = &queue.slots[service_acks % 2];
	assert(queue.head.put_index == (service_acks + 1) % 2);
	assert(ack->cmd_ID == TEEI_BDRV_CALL && ack->sub_cmd_ID == VFS_SYS_NO);
	assert(ack->block_p == token && ack->param[3] == token && ack->param[4] == service_acks);
	assert(!ack->param[0] && !ack->param[1] && !ack->param[2]);
}

static void teei_notify_switch_fn(void)
{
	assert(!g_nq_stat.nt_t_mutex && !switches++ && work == 1);
	if (phase == BOOT) {
		assert(!triggers);
		boot_acks++;
	} else {
		assert(triggers == 1);
		service_acks++;
	}
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include <vfs.inc>
#pragma GCC diagnostic pop

/* Run the virtual daemon at the backend wait, without hardware or a scheduling race. */
static int wait_for_completion_interruptible(unsigned int *pending)
{
	if (pending == &VFS_rd_comp && !*pending) {
		assert(scenario == READ_RETRY && !interruptions++);
		return -ERESTARTSYS;
	}
	if (pending == &VFS_wr_comp) {
		unsigned char user[32] = {0};
		uint32_t count, declared;
		assert(VFS_rd_comp == 1 && !*pending && read_len <= sizeof(user));
		assert(tz_vfs_read(NULL, (char *)user, read_len, NULL) == (ssize_t)read_len);
		assert(!memcmp(user, expected[phase], read_len));
		memcpy(&declared, user + 4, sizeof(declared));
		memcpy(&count, user + 8 + peer_width, sizeof(count));
		assert(declared == req_len);
		assert(count == (peer_width == sender_width ? 9U : 0U));
		field_differences += count != 9;
		if (scenario == LONG_READ) {
			assert(read_len > declared);
			for (size_t i = declared; i < read_len; i++)
				assert(user[i] == (phase == BOOT ? 0xa5 : 0x5a));
		}
		if (scenario == WAIT_INTERRUPTED) {
			assert(!interruptions++);
			return -ERESTARTSYS;
		}
		if (scenario == WRITE_COPY_FAULT) {
			fail_write = true;
			assert(tz_vfs_write(NULL, (const char *)response, resp_len, NULL) == -EFAULT);
			fail_write = false;
			assert(!*pending && !writes && !work && !triggers && !switches);
			memset(expected[phase], 0, resp_len);
			memcpy(expected[phase], response, resp_len / 2);
			assert(!memcmp(expected, buffers, sizeof(expected)));
#ifdef HAS_VFS_TRACE
			assert(atomic_load(&vfs_writes) == boot_acks + service_acks - early_acks);
#endif
		}
		assert(!tz_vfs_write(NULL, (const char *)response, resp_len, NULL));
		memcpy(expected[phase], response, resp_len);
	}
	assert(*pending == 1);
	--*pending;
	return 0;
}

static void exercise(enum phase path, enum scenario test)
{
	phase = path;
	scenario = test;
	token++;
	struct NQ_entry entry = { .sub_cmd_ID = VFS_SYS_NO, .block_p = token };
	reads = writes = work = triggers = switches = interruptions = 0;
	assert(!VFS_rd_comp && !VFS_wr_comp);
	read_len = test == LONG_READ ? 32 : 16 + peer_width;
	resp_len = test == FULL_REPLY ? sender_width : peer_width;
	response = test == FULL_REPLY ? full_reply : peer_reply;
	memcpy(buffers[path].bytes, request, req_len);
	memcpy(expected[path], request, req_len);
	cases[test]++;
	if (test == READ_COPY_FAULT) {
		/* A failed read consumes the notification; don't fabricate a backend ACK. */
		char user[24] = {0};
		daulOS_VFS_share_mem = buffers[path].bytes;
		assert(!notify_vfs_handle());
		assert(tz_vfs_read(NULL, user, read_len, NULL) == -EFAULT);
		assert(!VFS_rd_comp && !VFS_wr_comp && !reads && !writes && !work && !triggers && !switches);
		assert(!memcmp(expected, buffers, sizeof(expected)));
#ifdef HAS_VFS_TRACE
		assert(atomic_load(&vfs_notifications) == boot_acks + service_acks + read_faults);
		assert(atomic_load(&vfs_reads) == boot_acks + service_acks);
#endif
		return;
	}
	if (test == READ_RETRY) {
		char user[24] = {0};
		assert(tz_vfs_read(NULL, user, read_len, NULL) == -ERESTARTSYS);
		assert(!reads && !writes && !work && !triggers && !switches);
	}
	if (path == BOOT)
		assert(!handle_load_img_call(NULL));
	else
		assert(!vfs_handle(&entry));
	assert(!VFS_rd_comp && !VFS_wr_comp && switches == 1);
	assert(interruptions == (test == READ_RETRY || test == WAIT_INTERRUPTED));
	assert(!memcmp(expected, buffers, sizeof(expected)));
#ifdef HAS_VFS_TRACE
	assert(atomic_load(&vfs_notifications) == boot_acks + service_acks + read_faults);
	assert(atomic_load(&vfs_reads) == boot_acks + service_acks);
	assert(atomic_load(&vfs_writes) == boot_acks + service_acks - early_acks);
	assert(atomic_load(&vfs_interrupted) == early_acks);
#endif
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	for (int i = 1; i < argc; i++)
		assert(!strcmp(argv[i], "4") || !strcmp(argv[i], "8"));
	sender_width = argv[1][0] - '0';
	peer_width = argv[2][0] - '0';
	req_len = 16 + sender_width;
	assert(fread(request, 1, req_len, stdin) == req_len);
	assert(fread(full_reply, 1, sender_width, stdin) == sender_width);
	assert(fread(peer_reply, 1, peer_width, stdin) == peer_width && getchar() == EOF);
	memset(buffers[BOOT].bytes, 0xa5, VFS_SIZE);
	memset(buffers[SERVICE].bytes, 0x5a, VFS_SIZE);
	memcpy(expected, buffers, sizeof(expected));
	boot_vfs_addr = (unsigned long)buffers[BOOT].bytes;
	vfs_handler.param_buf = buffers[SERVICE].bytes;
	vfs_handler.sysno = VFS_SYS_NO;
	nt_t_bdrv_buffer = (unsigned long)&queue;
	queue.head.max_count = 2;
	for (enum scenario test = NORMAL; test < SCENARIOS; test++) {
		exercise(BOOT, test);
		exercise(SERVICE, test);
	}
	assert(boot_acks == 6 && service_acks == 6 && early_acks == 2);
	assert(read_faults == 2 && write_faults == 2 && cases[FULL_REPLY] == 2);
	assert(field_differences == (sender_width != peer_width ? 12U : 0U));
	assert(short_acks == (sender_width > peer_width ? 8U : 0U));
	assert(wide_acks == (sender_width < peer_width ? 8U : 0U));
	printf("{\"normal\":%u,\"read_interrupt_retry\":%u,\"wait_interrupt_ack_without_write\":%u,"
	       "\"full_reply\":%u,\"long_read\":%u,\"write_efault_then_retry\":%u,\"read_efault_only\":%u,"
	       "\"boot_ack\":%u,\"service_ack\":%u,\"short_reply_ack\":%u,\"wide_reply_ack\":%u,"
	       "\"read_count_mismatch\":%u}\n",
	       cases[NORMAL], cases[READ_RETRY], early_acks, cases[FULL_REPLY], cases[LONG_READ],
	       write_faults, read_faults, boot_acks, service_acks, short_acks, wide_acks, field_differences);
	return 0;
}
#endif
