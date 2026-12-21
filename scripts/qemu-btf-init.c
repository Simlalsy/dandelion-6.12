// SPDX-License-Identifier: GPL-2.0
/*
 * Read-only BTF format checker used by both the T90 guest probe and
 * test-btf-image.c.  The host self-test compiles this section with
 * BTF_HOST_TEST and does not include any guest syscall code.
 */
#define BTF_MAGIC_VALUE 0xeb9fU
#define BTF_HEADER_BYTES 24U
#define BTF_KIND_LIMIT 19U

enum btf_check_result {
	BTF_CHECK_OK = 0,
	BTF_CHECK_TRUNCATED,
	BTF_CHECK_MAGIC,
	BTF_CHECK_VERSION,
	BTF_CHECK_FLAGS,
	BTF_CHECK_HDR_LEN,
	BTF_CHECK_EMPTY,
	BTF_CHECK_LAYOUT,
	BTF_CHECK_STR_FIRST,
	BTF_CHECK_STR_LAST,
	BTF_CHECK_TYPE_TRUNCATED,
	BTF_CHECK_INFO,
	BTF_CHECK_KIND,
	BTF_CHECK_KFLAG,
	BTF_CHECK_VLEN,
	BTF_CHECK_NAME,
	BTF_CHECK_REF,
	BTF_CHECK_REQUIRED,
};

struct btf_summary {
	unsigned int version;
	unsigned int flags;
	unsigned int hdr_len;
	unsigned int type_off;
	unsigned int type_len;
	unsigned int str_off;
	unsigned int str_len;
	unsigned int big_endian;
	unsigned long long bytes;
	unsigned int types;
	unsigned int counts[BTF_KIND_LIMIT + 1];
	unsigned int type1_kind;
	const unsigned char *type1_name;
};

static const char *const btf_kind_names[BTF_KIND_LIMIT + 1] = {
	"UNKN", "INT", "PTR", "ARRAY", "STRUCT", "UNION", "ENUM", "FWD",
	"TYPEDEF", "VOLATILE", "CONST", "RESTRICT", "FUNC", "FUNC_PROTO",
	"VAR", "DATASEC", "FLOAT", "DECL_TAG", "TYPE_TAG", "ENUM64",
};

static const char *btf_error_name(enum btf_check_result result)
{
	switch (result) {
	case BTF_CHECK_OK: return "ok";
	case BTF_CHECK_TRUNCATED: return "truncated";
	case BTF_CHECK_MAGIC: return "magic";
	case BTF_CHECK_VERSION: return "version";
	case BTF_CHECK_FLAGS: return "flags";
	case BTF_CHECK_HDR_LEN: return "hdr_len";
	case BTF_CHECK_EMPTY: return "empty";
	case BTF_CHECK_LAYOUT: return "layout";
	case BTF_CHECK_STR_FIRST: return "str_first";
	case BTF_CHECK_STR_LAST: return "str_last";
	case BTF_CHECK_TYPE_TRUNCATED: return "type_truncated";
	case BTF_CHECK_INFO: return "info";
	case BTF_CHECK_KIND: return "kind";
	case BTF_CHECK_KFLAG: return "kflag";
	case BTF_CHECK_VLEN: return "vlen";
	case BTF_CHECK_NAME: return "name";
	case BTF_CHECK_REF: return "ref";
	case BTF_CHECK_REQUIRED: return "required";
	}
	return "unknown";
}

static unsigned int btf_u16(const unsigned char *p, int big_endian)
{
	if (big_endian)
		return ((unsigned int)p[0] << 8) | p[1];
	return p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int btf_u32(const unsigned char *p, int big_endian)
{
	if (big_endian)
		return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
		       ((unsigned int)p[2] << 8) | p[3];
	return p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) |
	       ((unsigned int)p[3] << 24);
}

static int btf_check_blob(const unsigned char *data, unsigned long long len,
			  struct btf_summary *out)
{
	unsigned long long type_start, type_end, str_start, str_end, offset;
	unsigned int magic, version, flags, hdr_len, type_off, type_len, str_off, str_len;
	unsigned int total = 0, max_ref = 0;
	int big_endian;
	struct btf_summary local = {0};

	if (len < BTF_HEADER_BYTES)
		return BTF_CHECK_TRUNCATED;
	if (data[0] == 0x9f && data[1] == 0xeb)
		big_endian = 0;
	else if (data[0] == 0xeb && data[1] == 0x9f)
		big_endian = 1;
	else
		return BTF_CHECK_MAGIC;
	magic = btf_u16(data, big_endian);
	version = data[2];
	flags = data[3];
	hdr_len = btf_u32(data + 4, big_endian);
	type_off = btf_u32(data + 8, big_endian);
	type_len = btf_u32(data + 12, big_endian);
	str_off = btf_u32(data + 16, big_endian);
	str_len = btf_u32(data + 20, big_endian);
	if (magic != BTF_MAGIC_VALUE)
		return BTF_CHECK_MAGIC;
	if (version != 1)
		return BTF_CHECK_VERSION;
	if (flags != 0)
		return BTF_CHECK_FLAGS;
	if (hdr_len != BTF_HEADER_BYTES)
		return BTF_CHECK_HDR_LEN;
	if (!type_len || !str_len)
		return BTF_CHECK_EMPTY;
	type_start = (unsigned long long)hdr_len + type_off;
	type_end = type_start + type_len;
	str_start = (unsigned long long)hdr_len + str_off;
	str_end = str_start + str_len;
	/* Both sections must follow the header, never overlap, and cover the blob exactly. */
	if (type_end > str_start || str_end != len)
		return BTF_CHECK_LAYOUT;
	for (offset = type_end; offset < str_start; offset++)
		if (data[offset])
			return BTF_CHECK_LAYOUT;
	if (data[str_start] != 0)
		return BTF_CHECK_STR_FIRST;
	if (data[str_end - 1] != 0)
		return BTF_CHECK_STR_LAST;

	local.version = version;
	local.flags = flags;
	local.hdr_len = hdr_len;
	local.type_off = type_off;
	local.type_len = type_len;
	local.str_off = str_off;
	local.str_len = str_len;
	local.big_endian = (unsigned int)big_endian;
	local.bytes = len;
	offset = type_start;
	while (offset < type_end) {
		unsigned long long base, end;
		unsigned int name_off, info, size_type, kind, vlen, kflag, payload = 0;
		unsigned int i;

		if (type_end - offset < 12)
			return BTF_CHECK_TYPE_TRUNCATED;
		name_off = btf_u32(data + offset, big_endian);
		info = btf_u32(data + offset + 4, big_endian);
		size_type = btf_u32(data + offset + 8, big_endian);
		if (info & 0x60ff0000U)
			return BTF_CHECK_INFO;
		kind = (info >> 24) & 0x1fU;
		vlen = info & 0xffffU;
		kflag = info >> 31;
		if (kind < 1 || kind > BTF_KIND_LIMIT)
			return BTF_CHECK_KIND;
		if (kflag && kind != 4 && kind != 5 && kind != 6 && kind != 7 && kind != 19)
			return BTF_CHECK_KFLAG;
		if (name_off >= str_len)
			return BTF_CHECK_NAME;

		switch (kind) {
		case 1: /* INT */
		case 2: /* PTR */
		case 7: /* FWD */
		case 8: /* TYPEDEF */
		case 9: /* VOLATILE */
		case 10: /* CONST */
		case 11: /* RESTRICT */
		case 16: /* FLOAT */
		case 18: /* TYPE_TAG */
			if (vlen)
				return BTF_CHECK_VLEN;
			if (kind == 1)
				payload = 4;
			break;
		case 3: /* ARRAY */
			if (vlen)
				return BTF_CHECK_VLEN;
			payload = 12;
			break;
		case 4: /* STRUCT */
		case 5: /* UNION */
			payload = 12U * vlen;
			break;
		case 6: /* ENUM */
			payload = 8U * vlen;
			break;
		case 12: /* FUNC: vlen is the linkage, not a payload count. */
			if (vlen > 2)
				return BTF_CHECK_VLEN;
			break;
		case 13: /* FUNC_PROTO */
			payload = 8U * vlen;
			break;
		case 14: /* VAR */
			if (vlen)
				return BTF_CHECK_VLEN;
			payload = 4;
			break;
		case 15: /* DATASEC */
			payload = 12U * vlen;
			break;
		case 17: /* DECL_TAG */
			if (vlen)
				return BTF_CHECK_VLEN;
			payload = 4;
			break;
		case 19: /* ENUM64 */
			payload = 12U * vlen;
			break;
		}
		base = offset + 12;
		end = base + payload;
		if (end > type_end)
			return BTF_CHECK_TYPE_TRUNCATED;

		switch (kind) {
		case 2: /* PTR may point to type 0 (void). */
			if (size_type > max_ref)
				max_ref = size_type;
			break;
		case 3: {
			unsigned int elem = btf_u32(data + base, big_endian);
			unsigned int index = btf_u32(data + base + 4, big_endian);
			if (!elem || !index)
				return BTF_CHECK_REF;
			if (elem > max_ref)
				max_ref = elem;
			if (index > max_ref)
				max_ref = index;
			break;
		}
		case 4:
		case 5:
			for (i = 0; i < vlen; i++) {
				const unsigned char *m = data + base + 12U * i;
				unsigned int member_name = btf_u32(m, big_endian);
				unsigned int member_type = btf_u32(m + 4, big_endian);
				if (member_name >= str_len)
					return BTF_CHECK_NAME;
				if (!member_type)
					return BTF_CHECK_REF;
				if (member_type > max_ref)
					max_ref = member_type;
			}
			break;
		case 6:
			for (i = 0; i < vlen; i++)
				if (btf_u32(data + base + 8U * i, big_endian) >= str_len)
					return BTF_CHECK_NAME;
			break;
		case 8:
		case 9:
		case 10:
		case 11:
		case 18: /* Qualifiers and typedefs may wrap type 0, e.g. const void. */
			if (size_type > max_ref)
				max_ref = size_type;
			break;
		case 12:
		case 14:
		case 17:
			if (!size_type)
				return BTF_CHECK_REF;
			if (size_type > max_ref)
				max_ref = size_type;
			break;
		case 13: /* FUNC_PROTO return and variadic argument may use type 0. */
			if (size_type > max_ref)
				max_ref = size_type;
			for (i = 0; i < vlen; i++) {
				const unsigned char *p = data + base + 8U * i;
				unsigned int param_name = btf_u32(p, big_endian);
				unsigned int param_type = btf_u32(p + 4, big_endian);
				if (param_name >= str_len)
					return BTF_CHECK_NAME;
				if (param_type > max_ref)
					max_ref = param_type;
			}
			break;
		case 15: /* DATASEC */
			for (i = 0; i < vlen; i++) {
				const unsigned char *s = data + base + 12U * i;
				unsigned int var_type = btf_u32(s, big_endian);
				if (!var_type)
					return BTF_CHECK_REF;
				if (var_type > max_ref)
					max_ref = var_type;
			}
			break;
		case 19:
			for (i = 0; i < vlen; i++)
				if (btf_u32(data + base + 12U * i, big_endian) >= str_len)
					return BTF_CHECK_NAME;
			break;
		}
		if (kind == 14) {
			unsigned int linkage = btf_u32(data + base, big_endian);
			if (linkage > 2)
				return BTF_CHECK_VLEN;
		}
		if (!total) {
			local.type1_kind = kind;
			local.type1_name = data + str_start + name_off;
		}
		local.counts[kind]++;
		total++;
		offset = end;
	}
	if (offset != type_end)
		return BTF_CHECK_TYPE_TRUNCATED;
	if (max_ref > total)
		return BTF_CHECK_REF;
	/* Reject empty placeholder tables, not just header-only blobs. */
	if (!local.counts[1] || !local.counts[2] || !local.counts[3] ||
	    !local.counts[4] || !local.counts[12] || !local.counts[13] ||
	    !local.counts[14] || !local.counts[15])
		return BTF_CHECK_REQUIRED;
	local.types = total;
	if (out)
		*out = local;
	return BTF_CHECK_OK;
}

#ifndef BTF_HOST_TEST
#include <linux/errno.h>
#include <linux/mman.h>
#include "qemu-probe.h"

#define BTF_MAX_BYTES (256ULL * 1024 * 1024)

static int logfd;
static char logbuf[768];
static unsigned int logn;

void *memset(void *ptr, int value, __SIZE_TYPE__ len)
{
	unsigned char *p = ptr;
	while (len--)
		*p++ = (unsigned char)value;
	return ptr;
}

void *memcpy(void *dst, const void *src, __SIZE_TYPE__ len)
{
	unsigned char *d = dst;
	const unsigned char *s = src;
	while (len--)
		*d++ = *s++;
	return dst;
}

int memcmp(const void *left, const void *right, __SIZE_TYPE__ len)
{
	const unsigned char *a = left, *b = right;
	while (len--) {
		if (*a != *b)
			return *a - *b;
		a++;
		b++;
	}
	return 0;
}

static void add_char(char c)
{
	if (logn + 1 < sizeof(logbuf))
		logbuf[logn++] = c;
}

static void add_text(const char *s)
{
	while (*s)
		add_char(*s++);
}

static void add_dec(unsigned long long value)
{
	char digits[24];
	unsigned int n = 0;
	do {
		digits[n++] = '0' + value % 10;
		value /= 10;
	} while (value);
	while (n)
		add_char(digits[--n]);
}

static void add_signed(long value)
{
	if (value < 0) {
		add_char('-');
		add_dec((unsigned long long)(-value));
	} else {
		add_dec((unsigned long long)value);
	}
}

static void begin_log(void)
{
	logn = 0;
	add_text("<5>BTF: ");
}

static void finish_log(void)
{
	add_char('\n');
	call(write, logfd, logbuf, logn, 0, 0);
	logn = 0;
}

static __attribute__((noreturn)) void fail_now(void)
{
	finish_log();
	poweroff();
	__builtin_unreachable();
}

static __attribute__((noreturn)) void fail_errno(const char *operation, long error)
{
	begin_log();
	add_text("failed: ");
	add_text(operation);
	add_text(" errno=");
	add_signed(error);
	fail_now();
}

static __attribute__((noreturn)) void fail_check(const char *what, enum btf_check_result result)
{
	begin_log();
	add_text("failed: ");
	add_text(what);
	add_char('-');
	add_text(btf_error_name(result));
	fail_now();
}

static __attribute__((noreturn)) void fail_length(unsigned long long expected,
						 unsigned long long actual)
{
	begin_log();
	add_text("failed: length expected=");
	add_dec(expected);
	add_text(" actual=");
	add_dec(actual);
	fail_now();
}

static unsigned char *load_expected(unsigned long long *length)
{
	unsigned char *buf;
	long fd, size, used = 0, mapped;

	for (;;) {
		fd = call(openat, AT_FDCWD, "/expected.btf", O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
		if (fd == -EINTR)
			continue;
		break;
	}
	if (fd < 0)
		fail_errno("expected-open", fd);
	size = call(lseek, fd, 0, 2, 0, 0);
	if (size <= 0 || size > (long)BTF_MAX_BYTES) {
		close(fd);
		fail_errno("expected-size", size > 0 ? -size : size);
	}
	if (call(lseek, fd, 0, 0, 0, 0) != 0) {
		close(fd);
		fail_errno("expected-seek", -5);
	}
	mapped = map_fd(-1, (unsigned long)size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, 0);
	if (map_failed(mapped)) {
		close(fd);
		fail_errno("expected-mmap", mapped);
	}
	buf = (unsigned char *)mapped;
	while (used < size) {
		long n = call(read, fd, buf + used, size - used, 0, 0);
		if (n == -EINTR)
			continue;
		if (n <= 0) {
			close(fd);
			if (n < 0)
				fail_errno("expected-read", n);
			fail_errno("expected-eof", -5);
		}
		used += n;
	}
	for (;;) {
		unsigned char extra;
		long n = call(read, fd, &extra, 1, 0, 0);
		if (n == -EINTR)
			continue;
		close(fd);
		if (n != 0)
			fail_errno("expected-extra", n < 0 ? n : -7);
		break;
	}
	*length = (unsigned long long)size;
	return buf;
}

static unsigned long long read_sysfs_btf(unsigned char *buf, unsigned long long capacity)
{
	long fd, n;
	unsigned long long used = 0;

	for (;;) {
		fd = call(openat, AT_FDCWD, "/sys/kernel/btf/vmlinux", O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
		if (fd == -EINTR)
			continue;
		break;
	}
	if (fd < 0)
		fail_errno("sysfs-open", fd);
	for (;;) {
		unsigned long long room = capacity - used;
		if (room > (1ULL << 20))
			room = 1ULL << 20;
		n = call(read, fd, buf + used, (long)room, 0, 0);
		if (n == -EINTR)
			continue;
		if (n < 0) {
			close(fd);
			fail_errno("sysfs-read", n);
		}
		if (!n)
			break;
		used += (unsigned long long)n;
		if (used >= capacity) {
			close(fd);
			fail_length(capacity - 1, used);
		}
	}
	close(fd);
	return used;
}

void _start(void)
{
	unsigned char *expected, *actual;
	unsigned long long expected_len = 0, actual_len, mapped, i;
	struct btf_summary expected_stats, actual_stats;
	unsigned int k;
	enum btf_check_result result;
	long rc;

	call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
	logfd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0);
	if (logfd < 0)
		poweroff();
	rc = call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0);
	if (rc)
		fail_errno("sysfs-mount", rc);

	expected = load_expected(&expected_len);
	mapped = map_fd(-1, (unsigned long)expected_len + 1, PROT_READ | PROT_WRITE,
			MAP_PRIVATE | MAP_ANONYMOUS, 0);
	if (map_failed((long)mapped))
		fail_errno("actual-mmap", (long)mapped);
	actual = (unsigned char *)mapped;
	actual_len = read_sysfs_btf(actual, expected_len + 1);
	if (actual_len != expected_len)
		fail_length(expected_len, actual_len);

	result = btf_check_blob(expected, expected_len, &expected_stats);
	if (result != BTF_CHECK_OK)
		fail_check("expected", result);
	result = btf_check_blob(actual, actual_len, &actual_stats);
	if (result != BTF_CHECK_OK)
		fail_check("sysfs", result);
	for (i = 0; i < expected_len; i++) {
		if (expected[i] != actual[i]) {
			begin_log();
			add_text("failed: content offset=");
			add_dec(i);
			fail_now();
		}
	}

	begin_log();
	add_text("HEADER magic=0xeb9f version=");
	add_dec(actual_stats.version);
	add_text(" flags=");
	add_dec(actual_stats.flags);
	add_text(" hdr_len=");
	add_dec(actual_stats.hdr_len);
	add_text(" endianness=");
	add_text(actual_stats.big_endian ? "big" : "little");
	finish_log();

	begin_log();
	add_text("LAYOUT bytes=");
	add_dec(actual_stats.bytes);
	add_text(" type_off=");
	add_dec(actual_stats.type_off);
	add_text(" type_len=");
	add_dec(actual_stats.type_len);
	add_text(" str_off=");
	add_dec(actual_stats.str_off);
	add_text(" str_len=");
	add_dec(actual_stats.str_len);
	finish_log();

	begin_log();
	add_text("TYPES total=");
	add_dec(actual_stats.types);
	for (k = 1; k <= BTF_KIND_LIMIT; k++) {
		add_char(' ');
		add_text(btf_kind_names[k]);
		add_char('=');
		add_dec(actual_stats.counts[k]);
	}
	finish_log();

	begin_log();
	add_text("IDENT type1_kind=");
	add_text(btf_kind_names[actual_stats.type1_kind]);
	add_text(" type1_name=");
	add_text((const char *)actual_stats.type1_name);
	finish_log();

	begin_log();
	add_text("SYSFS path=/sys/kernel/btf/vmlinux bytes=");
	add_dec(actual_len);
	finish_log();

	begin_log();
	add_text("COMPARE expected=");
	add_dec(expected_len);
	add_text(" actual=");
	add_dec(actual_len);
	add_text(" identical=1");
	finish_log();

	begin_log();
	add_text("DONE parsed=2 identical=1");
	finish_log();
	poweroff();
}
#endif
