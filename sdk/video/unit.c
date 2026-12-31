/* SPDX-License-Identifier: MIT */
/* What an access unit is, from the headers of its parts.
 *
 * A part (a NAL unit) starts behind 00 00 01. Its first byte says its kind:
 * in H.264 the low five bits (ITU-T H.264, 7.3.1 and table 7-1), in HEVC six
 * bits from the second one on (ITU-T H.265, 7.3.1.2 and table 7-1). The
 * bytes are somebody else's: nothing past `bytes` is read. */
#include "internal.h"

enum {
	H264_SLICE = 1, H264_SLICE_IDR = 5, H264_SEI = 6,
	HEVC_LAST_SLICE = 31, HEVC_KEY_FIRST = 16, HEVC_KEY_LAST = 23,
	SEI_RECOVERY = 6
};

/* Whether an H.264 part of side information has the recovery point: a
 * stream may start again there with no IDR picture (x264's open groups).
 * `at` is behind the part's first byte. */
static bool recovers(const uint8_t *at, const uint8_t *end)
{
	while (end - at >= 2 && *at != 0x80) {
		unsigned kind = 0, size = 0;

		while (at < end && *at == 0xff) { kind += 255; at++; }
		if (at >= end) return false;
		kind += *at++;
		while (at < end && *at == 0xff) { size += 255; at++; }
		if (at >= end) return false;
		size += *at++;
		if (kind == SEI_RECOVERY) return true;
		if (size >= (size_t)(end - at)) return false;
		at += size;
	}
	return false;
}

const uint8_t *zyv__part(const uint8_t *at, const uint8_t *end)
{
	for (; end - at >= 3; at++)
		if (at[0] == 0 && at[1] == 0 && at[2] == 1) return at;
	return end;
}

unsigned zyv__unit(zy_codec codec, const uint8_t *unit, size_t bytes)
{
	const uint8_t *const end = unit + bytes;
	const uint8_t *at = zyv__part(unit, end);
	unsigned what = 0;
	bool recovery = false;

	while (end - at > 3) {
		const uint8_t head = at[3];

		what |= ZYV_PARTS;
		at += 4;
		if (codec == ZY_CODEC_H264) {
			const int kind = head & 0x1f;

			if (kind >= H264_SLICE && kind <= H264_SLICE_IDR)
				return what | ZYV_PICTURE | (kind == H264_SLICE_IDR || recovery ? ZYV_KEY : 0);
			if (kind == H264_SEI && recovers(at, zyv__part(at, end))) recovery = true;
		} else {
			const int kind = (head >> 1) & 0x3f;

			if (kind <= HEVC_LAST_SLICE)
				return what | ZYV_PICTURE | (kind >= HEVC_KEY_FIRST && kind <= HEVC_KEY_LAST ? ZYV_KEY : 0);
		}
		at = zyv__part(at, end);
	}
	return what;
}
