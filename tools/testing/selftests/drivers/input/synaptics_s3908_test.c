// SPDX-License-Identifier: GPL-2.0-only
/*
 * Focused unit tests for Synaptics S3908 TCM message header and payload
 * bounds validation (fixed-size vs variable-length responses).
 */

#include <endian.h>
#include <stdint.h>
#include <string.h>

#include "../../kselftest.h"
#include "../../../../../drivers/input/touchscreen/synaptics_s3908_msg.h"

static void fill_msg(u8 *buf, size_t buf_size, u8 code, u16 payload_len, u8 seed)
{
	struct tcm_message_header *hdr = (struct tcm_message_header *)buf;
	size_t i;

	memset(buf, 0xaa, buf_size);
	hdr->marker = 0xa5;
	hdr->code = code;
	hdr->length = htole16(payload_len);

	for (i = 0; i < payload_len && sizeof(*hdr) + i < buf_size; i++)
		buf[sizeof(*hdr) + i] = (u8)(seed + i);
}

static void test_fixed_exact(void)
{
	u8 rx[256];
	u8 dst[28];
	struct tcm_msg_copy_result res = {};
	int ret;

	fill_msg(rx, sizeof(rx), 0x10, 24, 0x10);
	memset(dst, 0x55, sizeof(dst));

	ret = tcm_extract_response(rx, sizeof(rx), 28, dst, sizeof(dst),
				   TCM_RESP_FIXED, &res);

	ksft_test_result(ret == 0 && res.msg_len == 28 &&
			 res.copied_len == 28 && !res.short_fixed &&
			 !res.truncated && memcmp(dst, rx, 28) == 0,
			 "fixed exact response (28/28)\n");
}

static void test_fixed_longer_clamped_no_overrun(void)
{
	u8 rx[256];
	struct {
		u8 dst[28];
		u8 guard[8];
	} out;
	struct tcm_msg_copy_result res = {};
	static const u8 expected_guard[8] = {
		0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc
	};
	int ret;

	fill_msg(rx, sizeof(rx), 0x01, 44, 0x20);
	memset(&out, 0xcc, sizeof(out));

	ret = tcm_extract_response(rx, sizeof(rx), 48, out.dst, sizeof(out.dst),
				   TCM_RESP_FIXED, &res);

	ksft_test_result(ret == 0 && res.msg_len == 48 &&
			 res.copied_len == sizeof(out.dst) &&
			 !res.short_fixed && !res.truncated &&
			 memcmp(out.dst, rx, sizeof(out.dst)) == 0 &&
			 memcmp(out.guard, expected_guard, sizeof(expected_guard)) == 0,
			 "fixed longer response clamped without destination overrun\n");
}

static void test_fixed_short_detected(void)
{
	u8 rx[256];
	u8 dst[48];
	struct tcm_msg_copy_result res = {};
	int ret;

	fill_msg(rx, sizeof(rx), 0x01, 16, 0x30);
	memset(dst, 0x5a, sizeof(dst));

	ret = tcm_extract_response(rx, sizeof(rx), 20, dst, sizeof(dst),
				   TCM_RESP_FIXED, &res);

	ksft_test_result(ret == -EMSGSIZE && res.short_fixed &&
			 res.msg_len == 20 && res.copied_len == 0 &&
			 dst[0] == 0x5a,
			 "short fixed-size response detected (expected 48, got 20)\n");
}

static void test_variable_config_lemonadep(void)
{
	u8 rx[256];
	u8 cfg_buf[256];
	struct tcm_msg_copy_result res = {};
	int ret;

	/* LE2123 measured case: 4-byte header + 128-byte config = 132 bytes */
	fill_msg(rx, sizeof(rx), 0x01, 128, 0x40);
	memset(cfg_buf, 0x5a, sizeof(cfg_buf));

	ret = tcm_extract_response(rx, sizeof(rx), 132, cfg_buf, sizeof(cfg_buf),
				   TCM_RESP_VARIABLE, &res);

	ksft_test_result(ret == 0 && res.msg_len == 132 &&
			 res.copied_len == 132 && !res.short_fixed &&
			 !res.truncated && memcmp(cfg_buf, rx, 132) == 0 &&
			 cfg_buf[132] == 0x5a,
			 "variable config response (132 into 256) accepted without short warning\n");
}

static void test_variable_empty_payload(void)
{
	u8 rx[256];
	u8 cfg_buf[256];
	struct tcm_msg_copy_result res = {};
	int ret;

	fill_msg(rx, sizeof(rx), 0x01, 0, 0x00);
	memset(cfg_buf, 0x77, sizeof(cfg_buf));

	ret = tcm_extract_response(rx, sizeof(rx), 4, cfg_buf, sizeof(cfg_buf),
				   TCM_RESP_VARIABLE, &res);

	ksft_test_result(ret == 0 && res.msg_len == 4 &&
			 res.copied_len == 4 && !res.short_fixed &&
			 !res.truncated && memcmp(cfg_buf, rx, 4) == 0 &&
			 cfg_buf[4] == 0x77,
			 "variable zero-length payload response (4 bytes) accepted\n");
}

static void test_variable_overflow_rejected(void)
{
	u8 rx[256];
	struct {
		u8 cfg_buf[64];
		u8 guard[8];
	} out;
	struct tcm_msg_copy_result res = {};
	static const u8 expected_guard[8] = {
		0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee
	};
	int ret;

	fill_msg(rx, sizeof(rx), 0x01, 128, 0x50);
	memset(&out, 0xee, sizeof(out));

	ret = tcm_extract_response(rx, sizeof(rx), 132, out.cfg_buf,
				   sizeof(out.cfg_buf), TCM_RESP_VARIABLE, &res);

	ksft_test_result(ret == -EMSGSIZE && res.truncated &&
			 res.msg_len == 132 && res.copied_len == 0 &&
			 out.cfg_buf[0] == 0xee &&
			 memcmp(out.guard, expected_guard, sizeof(expected_guard)) == 0,
			 "variable response exceeding caller buffer rejected without overrun\n");
}

static void test_header_bounds_validation(void)
{
	u8 rx[256];
	u8 dst[256];
	struct tcm_msg_copy_result res = {};
	int ret1, ret2, ret3, ret4, ret5;

	/* 1. rx_size < header size */
	fill_msg(rx, sizeof(rx), 0x01, 0, 0);
	ret1 = tcm_extract_response(rx, sizeof(rx), 3, dst, sizeof(dst),
				    TCM_RESP_VARIABLE, &res);

	/* 2. rx_size > rx_cap */
	ret2 = tcm_extract_response(rx, sizeof(rx), 257, dst, sizeof(dst),
				    TCM_RESP_VARIABLE, &res);

	/* 3. header length exceeds rx_size */
	fill_msg(rx, sizeof(rx), 0x01, 128, 0x60);
	ret3 = tcm_extract_response(rx, sizeof(rx), 16, dst, sizeof(dst),
				    TCM_RESP_VARIABLE, &res);

	/* 4. header length u16 max overflows payload bounds */
	fill_msg(rx, sizeof(rx), 0x01, 0xffff, 0x70);
	ret4 = tcm_extract_response(rx, sizeof(rx), sizeof(rx), dst, sizeof(dst),
				    TCM_RESP_VARIABLE, &res);

	/* 5. trailing unreferenced bytes after header->length ignored */
	fill_msg(rx, sizeof(rx), 0x01, 8, 0x80);
	memset(dst, 0x33, sizeof(dst));
	ret5 = tcm_extract_response(rx, sizeof(rx), 32, dst, sizeof(dst),
				    TCM_RESP_VARIABLE, &res);

	ksft_test_result(ret1 == -EPROTO && ret2 == -EMSGSIZE &&
			 ret3 == -EPROTO && ret4 == -EPROTO &&
			 ret5 == 0 && res.msg_len == 12 &&
			 res.copied_len == 12 && dst[12] == 0x33,
			 "message header and actual payload bounds validation\n");
}

int main(void)
{
	ksft_print_header();
	ksft_set_plan(7);

	test_fixed_exact();
	test_fixed_longer_clamped_no_overrun();
	test_fixed_short_detected();
	test_variable_config_lemonadep();
	test_variable_empty_payload();
	test_variable_overflow_rejected();
	test_header_bounds_validation();

	ksft_finished();
}
