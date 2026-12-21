// SPDX-License-Identifier: GPL-2.0
/* Host test driver for the BTF checker shared with qemu-btf-init.c. */
#define BTF_HOST_TEST 1
#include "qemu-btf-init.c"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *slurp(const char *path, unsigned long long *length)
{
	FILE *file = fopen(path, "rb");
	unsigned char *data;
	long size;
	size_t got;

	if (!file) {
		fprintf(stderr, "FAIL C BTF parser: open %s: %s\n", path, strerror(errno));
		exit(1);
	}
	if (fseek(file, 0, SEEK_END) || (size = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
		fprintf(stderr, "FAIL C BTF parser: size %s: %s\n", path, strerror(errno));
		fclose(file);
		exit(1);
	}
	data = malloc(size ? (size_t)size : 1);
	if (!data) {
		fprintf(stderr, "FAIL C BTF parser: allocation failed\n");
		fclose(file);
		exit(1);
	}
	got = size ? fread(data, 1, (size_t)size, file) : 0;
	if (got != (size_t)size || ferror(file)) {
		fprintf(stderr, "FAIL C BTF parser: read %s\n", path);
		free(data);
		fclose(file);
		exit(1);
	}
	fclose(file);
	*length = (unsigned long long)size;
	return data;
}

static int accept_fixture(const char *path, int expected_big_endian)
{
	struct btf_summary summary;
	unsigned long long length;
	unsigned char *data = slurp(path, &length);
	enum btf_check_result result = btf_check_blob(data, length, &summary);

	if (result != BTF_CHECK_OK) {
		fprintf(stderr, "FAIL C BTF parser: %s rejected as %s\n", path, btf_error_name(result));
		free(data);
		return 1;
	}
	if ((int)summary.big_endian != expected_big_endian || summary.bytes != length ||
	    summary.type1_kind < 1 || summary.type1_kind > BTF_KIND_LIMIT ||
	    !summary.counts[summary.type1_kind] || !summary.type1_name) {
		fprintf(stderr, "FAIL C BTF parser: unexpected summary for %s\n", path);
		free(data);
		return 1;
	}
	printf("PASS C BTF parser: accepted %s bytes=%llu types=%u endianness=%s INT=%u STRUCT=%u FUNC=%u\n",
	       path, summary.bytes, summary.types, summary.big_endian ? "big" : "little",
	       summary.counts[1], summary.counts[4], summary.counts[12]);
	free(data);
	return 0;
}

static int reject_fixture(const char *path, const char *expected)
{
	struct btf_summary summary = {0};
	unsigned long long length;
	unsigned char *data = slurp(path, &length);
	enum btf_check_result result = btf_check_blob(data, length, &summary);

	free(data);
	if (result == BTF_CHECK_OK) {
		fprintf(stderr, "FAIL C BTF parser: %s was accepted; expected rejection %s\n", path, expected);
		return 1;
	}
	if (strcmp(btf_error_name(result), expected)) {
		fprintf(stderr, "FAIL C BTF parser: %s rejected as %s; expected %s\n",
			path, btf_error_name(result), expected);
		return 1;
	}
	printf("PASS C BTF parser: rejected %s code=%s\n", path, expected);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--accept"))
		return accept_fixture(argv[2], 0);
	if (argc == 4 && !strcmp(argv[1], "--reject"))
		return reject_fixture(argv[2], argv[3]);
	if (argc == 3 && !strcmp(argv[1], "--accept-big-endian"))
		return accept_fixture(argv[2], 1);
	fprintf(stderr, "usage: %s --accept FILE | --accept-big-endian FILE | --reject FILE ERROR\n", argv[0]);
	return 2;
}
