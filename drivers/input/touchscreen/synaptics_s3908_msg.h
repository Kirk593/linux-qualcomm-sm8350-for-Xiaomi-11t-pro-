/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Message header and payload bounds helpers for Synaptics TCM S3908.
 */

#ifndef _SYNAPTICS_S3908_MSG_H
#define _SYNAPTICS_S3908_MSG_H

#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/unaligned.h>
#else
#include <endian.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint16_t __le16;

#ifndef __packed
#define __packed __attribute__((__packed__))
#endif

static inline u16 tcm_le16_to_cpu(__le16 v)
{
	return le16toh(v);
}
#define le16_to_cpu(x) tcm_le16_to_cpu(x)
#endif

struct tcm_message_header {
	u8 marker;
	u8 code;
	__le16 length;
} __packed;

enum tcm_response_mode {
	TCM_RESP_FIXED = 0,
	TCM_RESP_VARIABLE,
};

struct tcm_msg_copy_result {
	size_t msg_len;
	size_t copied_len;
	bool short_fixed;
	bool truncated;
};

static inline int tcm_validate_message(const void *rx_buf, size_t rx_cap,
				       size_t rx_size, size_t *msg_len_out)
{
	const struct tcm_message_header *hdr;
	size_t payload_len;

	if (!rx_buf || rx_cap < sizeof(*hdr))
		return -EINVAL;

	if (rx_size > rx_cap)
		return -EMSGSIZE;

	if (rx_size < sizeof(*hdr))
		return -EPROTO;

	hdr = (const struct tcm_message_header *)rx_buf;
	payload_len = le16_to_cpu(hdr->length);
	if (payload_len > rx_size - sizeof(*hdr))
		return -EPROTO;

	if (msg_len_out)
		*msg_len_out = sizeof(*hdr) + payload_len;

	return 0;
}

static inline int tcm_extract_response(const void *rx_buf, size_t rx_cap,
				       size_t rx_size, void *dst,
				       size_t expected_len,
				       enum tcm_response_mode mode,
				       struct tcm_msg_copy_result *res)
{
	struct tcm_msg_copy_result local = {};
	size_t msg_len = 0;
	int ret;

	ret = tcm_validate_message(rx_buf, rx_cap, rx_size, &msg_len);
	if (ret) {
		if (res)
			*res = local;
		return ret;
	}

	local.msg_len = msg_len;

	if (!dst) {
		if (res)
			*res = local;
		return 0;
	}

	if (mode == TCM_RESP_FIXED) {
		if (msg_len < expected_len) {
			local.short_fixed = true;
			if (res)
				*res = local;
			return -EMSGSIZE;
		}
		local.copied_len = expected_len;
	} else {
		if (msg_len > expected_len) {
			local.truncated = true;
			if (res)
				*res = local;
			return -EMSGSIZE;
		}
		local.copied_len = msg_len;
	}

	if (local.copied_len)
		memcpy(dst, rx_buf, local.copied_len);

	if (res)
		*res = local;

	return 0;
}

#endif /* _SYNAPTICS_S3908_MSG_H */
