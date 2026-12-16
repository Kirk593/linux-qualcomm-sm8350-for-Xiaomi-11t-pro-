#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Host-side regression tests for dpu_crtc_debugfs_state_show() locking (#145)."""

import os
import re
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
DPU_CRTC_C = os.path.join(REPO_ROOT, "drivers", "gpu", "drm", "msm", "disp", "dpu1", "dpu_crtc.c")
DPU_CRTC_H = os.path.join(REPO_ROOT, "drivers", "gpu", "drm", "msm", "disp", "dpu1", "dpu_crtc.h")


def extract_c_function(source: str, signature_prefix: str) -> str:
    start = source.find(signature_prefix)
    if start == -1:
        raise AssertionError(f"Missing {signature_prefix!r} in source")
    brace_open = source.find("{", start)
    if brace_open == -1:
        raise AssertionError(f"Missing '{{' after {signature_prefix!r}")
    depth = 0
    in_string = False
    escape = False
    for idx in range(brace_open, len(source)):
        ch = source[idx]
        if in_string:
            if escape:
                escape = False
            elif ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start : idx + 1]
    raise AssertionError(f"Unbalanced braces for {signature_prefix!r}")


HARNESS_PREFIX = r"""
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;

#define ERESTARTSYS 512
#define DIV_ROUND_UP_ULL(ll, d) (((ll) + (d) - 1) / (d))

enum dpu_crtc_client_type {
	RT_CLIENT,
	NRT_CLIENT,
};

enum dpu_intf_mode {
	INTF_MODE_NONE = 0,
	INTF_MODE_CMD,
	INTF_MODE_VIDEO,
	INTF_MODE_WB_BLOCK,
	INTF_MODE_WB_LINE,
	INTF_MODE_MAX,
};

struct drm_modeset_lock {
	bool locked;
};

struct drm_device {
	struct drm_encoder *encoders[4];
	int num_encoders;
};

struct drm_crtc_state {
	u32 encoder_mask;
};

struct drm_crtc {
	struct drm_device *dev;
	struct drm_modeset_lock mutex;
	struct drm_crtc_state *state;
};

struct dpu_core_perf_params {
	u64 core_clk_rate;
	u64 bw_ctl;
	u32 max_per_pipe_ib;
};

struct dpu_crtc {
	struct drm_crtc base;
	struct dpu_core_perf_params cur_perf;
};

struct drm_encoder {
	int index;
	enum dpu_intf_mode intf_mode;
};

struct seq_file {
	void *private;
	char buf[512];
	size_t len;
};

static int g_warn_count;
static int g_lock_calls;
static int g_unlock_calls;
static int g_client_type_locked_calls;
static int g_client_type_unlocked_calls;
static int g_force_lock_err;

#define WARN_ON(cond) ({ \
	int __ret = !!(cond); \
	if (__ret) \
		g_warn_count++; \
	__ret; \
})

static inline struct dpu_crtc *to_dpu_crtc(struct drm_crtc *crtc)
{
	return (struct dpu_crtc *)crtc;
}

static inline bool drm_modeset_is_locked(struct drm_modeset_lock *lock)
{
	return lock->locked;
}

static int drm_modeset_lock_single_interruptible(struct drm_modeset_lock *lock)
{
	g_lock_calls++;
	if (g_force_lock_err)
		return g_force_lock_err;
	assert(!lock->locked);
	lock->locked = true;
	return 0;
}

static __attribute__((unused)) int drm_modeset_lock(struct drm_modeset_lock *lock, void *ctx)
{
	(void)ctx;
	return drm_modeset_lock_single_interruptible(lock);
}

static __attribute__((unused)) void drm_modeset_unlock(struct drm_modeset_lock *lock)
{
	g_unlock_calls++;
	assert(lock->locked);
	lock->locked = false;
}

static __attribute__((unused)) void drm_modeset_lock_all(struct drm_device *dev)
{
	(void)dev;
}

static __attribute__((unused)) void drm_modeset_unlock_all(struct drm_device *dev)
{
	(void)dev;
}

static enum dpu_intf_mode dpu_encoder_get_intf_mode(struct drm_encoder *encoder)
{
	return encoder ? encoder->intf_mode : INTF_MODE_NONE;
}

static int seq_printf(struct seq_file *s, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(s->buf + s->len, sizeof(s->buf) - s->len, fmt, ap);
	va_end(ap);
	if (n > 0)
		s->len += (size_t)n;
	return n;
}

#define drm_for_each_encoder_mask(encoder, dev, mask) \
	for (int __i = 0; __i < (dev)->num_encoders; __i++) \
		if (((mask) & (1u << (dev)->encoders[__i]->index)) && \
		    ((encoder) = (dev)->encoders[__i]))

static enum dpu_crtc_client_type raw_dpu_crtc_get_client_type(struct drm_crtc *crtc);

static inline enum dpu_crtc_client_type dpu_crtc_get_client_type_checked(struct drm_crtc *crtc)
{
	if (crtc && drm_modeset_is_locked(&crtc->mutex))
		g_client_type_locked_calls++;
	else
		g_client_type_unlocked_calls++;
	return raw_dpu_crtc_get_client_type(crtc);
}
"""

HARNESS_TESTS = r"""
static void reset_counters(void)
{
	g_warn_count = 0;
	g_lock_calls = 0;
	g_unlock_calls = 0;
	g_client_type_locked_calls = 0;
	g_client_type_unlocked_calls = 0;
	g_force_lock_err = 0;
}

int main(void)
{
	struct drm_encoder enc = { .index = 0, .intf_mode = INTF_MODE_CMD };
	struct drm_device dev = { .encoders = { &enc }, .num_encoders = 1 };
	struct drm_crtc_state cstate = { .encoder_mask = 1u };
	struct dpu_crtc dpu_crtc = {
		.base = { .dev = &dev, .mutex = { .locked = false }, .state = &cstate },
		.cur_perf = { .core_clk_rate = 320000000ULL, .bw_ctl = 123000ULL, .max_per_pipe_ib = 456u },
	};
	struct seq_file s;
	int ret;

	/* 1. dpms=On equivalent: active encoder mask under lock, zero WARN_ON */
	reset_counters();
	memset(&s, 0, sizeof(s));
	s.private = &dpu_crtc.base;
	ret = dpu_crtc_debugfs_state_show(&s, NULL);
	assert(ret == 0);
	assert(g_warn_count == 0);
	assert(g_lock_calls == 1);
	assert(g_unlock_calls == 1);
	assert(!dpu_crtc.base.mutex.locked);
	assert(g_client_type_locked_calls == 1);
	assert(g_client_type_unlocked_calls == 0);
	assert(strstr(s.buf, "client type: 0\n") != NULL);
	assert(strstr(s.buf, "intf_mode: 1\n") != NULL);
	assert(strstr(s.buf, "core_clk_rate: 320000000\n") != NULL);
	assert(strstr(s.buf, "bw_ctl: 123k\n") != NULL);
	assert(strstr(s.buf, "max_per_pipe_ib: 456\n") != NULL);

	/* 2. dpms=Off equivalent: encoder_mask=0 under lock, zero WARN_ON */
	reset_counters();
	memset(&s, 0, sizeof(s));
	s.private = &dpu_crtc.base;
	cstate.encoder_mask = 0u;
	ret = dpu_crtc_debugfs_state_show(&s, NULL);
	assert(ret == 0);
	assert(g_warn_count == 0);
	assert(g_lock_calls == 1);
	assert(g_unlock_calls == 1);
	assert(!dpu_crtc.base.mutex.locked);
	assert(strstr(s.buf, "client type: 0\n") != NULL);
	assert(strstr(s.buf, "intf_mode: 0\n") != NULL);

	/* 3. NULL crtc->state guarded safely */
	reset_counters();
	memset(&s, 0, sizeof(s));
	s.private = &dpu_crtc.base;
	dpu_crtc.base.state = NULL;
	ret = dpu_crtc_debugfs_state_show(&s, NULL);
	assert(ret == 0);
	assert(g_warn_count == 0);
	assert(g_lock_calls == 1);
	assert(g_unlock_calls == 1);
	assert(!dpu_crtc.base.mutex.locked);
	assert(strstr(s.buf, "client type: 1\n") != NULL);
	assert(strstr(s.buf, "intf_mode: 0\n") != NULL);

	/* 4. Interrupted lock acquisition fails cleanly without unbalanced unlock */
	reset_counters();
	memset(&s, 0, sizeof(s));
	s.private = &dpu_crtc.base;
	dpu_crtc.base.state = &cstate;
	g_force_lock_err = -ERESTARTSYS;
	ret = dpu_crtc_debugfs_state_show(&s, NULL);
	assert(ret == -ERESTARTSYS);
	assert(g_warn_count == 0);
	assert(g_lock_calls == 1);
	assert(g_unlock_calls == 0);
	assert(!dpu_crtc.base.mutex.locked);

	/* 5. Unlocked direct call to dpu_crtc_get_intf_mode() still triggers WARN_ON */
	reset_counters();
	assert(dpu_crtc_get_intf_mode(&dpu_crtc.base) == INTF_MODE_NONE);
	assert(g_warn_count == 1);

	puts("ALL_TESTS_PASSED");
	return 0;
}
"""


class DpuCrtcDebugfsStateTest(unittest.TestCase):
    def test_real_kernel_functions_lock_and_guard(self) -> None:
        with open(DPU_CRTC_C, "r", encoding="utf-8") as f:
            crtc_c = f.read()
        with open(DPU_CRTC_H, "r", encoding="utf-8") as f:
            crtc_h = f.read()

        get_client_fn = extract_c_function(
            crtc_h, "static inline enum dpu_crtc_client_type dpu_crtc_get_client_type("
        )
        get_client_fn = get_client_fn.replace(
            "dpu_crtc_get_client_type(", "raw_dpu_crtc_get_client_type(", 1
        )
        get_intf_fn = extract_c_function(crtc_c, "enum dpu_intf_mode dpu_crtc_get_intf_mode(")
        debugfs_show_fn = extract_c_function(
            crtc_c, "static int dpu_crtc_debugfs_state_show("
        )
        debugfs_show_fn = debugfs_show_fn.replace(
            "dpu_crtc_get_client_type(", "dpu_crtc_get_client_type_checked("
        )

        # Ensure the real function acquires and releases a modeset lock.
        self.assertRegex(
            debugfs_show_fn,
            r"drm_modeset_lock(?:_single_interruptible)?\s*\(",
        )
        self.assertIn("drm_modeset_unlock", debugfs_show_fn)

        cc = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(cc, "clang or gcc is required to compile the C regression harness")

        c_src = "\n".join(
            [
                HARNESS_PREFIX,
                get_client_fn,
                get_intf_fn,
                debugfs_show_fn,
                HARNESS_TESTS,
            ]
        )

        with tempfile.TemporaryDirectory() as tmpdir:
            src_path = os.path.join(tmpdir, "harness.c")
            bin_path = os.path.join(tmpdir, "harness")
            with open(src_path, "w", encoding="utf-8") as f:
                f.write(c_src)

            res = subprocess.run(
                [cc, "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror", "-O2", src_path, "-o", bin_path],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(res.returncode, 0, msg=f"Compile failed:\n{res.stderr}")

            run = subprocess.run([bin_path], capture_output=True, text=True, check=False)
            self.assertEqual(run.returncode, 0, msg=f"Run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("ALL_TESTS_PASSED", run.stdout)


if __name__ == "__main__":
    unittest.main()
