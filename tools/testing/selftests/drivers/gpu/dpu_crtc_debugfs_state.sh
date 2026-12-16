#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Verifies reading DPU debugfs crtc-*/state triggers no WARN_ON or TAINT_WARN (#145).

if [ "$(id -u)" -ne 0 ]; then
	echo "drivers/gpu/dpu_crtc_debugfs_state: requires root [SKIP]"
	exit 77
fi

state_files=""
for f in /sys/kernel/debug/dri/*/crtc-*/state; do
	if [ -r "$f" ]; then
		state_files="$state_files $f"
	fi
done

if [ -z "$state_files" ]; then
	echo "drivers/gpu/dpu_crtc_debugfs_state: no readable crtc-*/state debugfs files [SKIP]"
	exit 77
fi

taint_before="$(cat /proc/sys/kernel/tainted)"
warn_before="$(dmesg | grep -cE 'dpu_crtc_debugfs_state_show|dpu_crtc\.c:662' || true)"

rc=0
for f in $state_files; do
	out="$(cat "$f")" || {
		echo "drivers/gpu/dpu_crtc_debugfs_state: failed to read $f [FAIL]"
		exit 1
	}
	for field in "client type:" "intf_mode:" "core_clk_rate:" "bw_ctl:" "max_per_pipe_ib:"; do
		if ! printf '%s\n' "$out" | grep -q "^${field}"; then
			echo "drivers/gpu/dpu_crtc_debugfs_state: missing '${field}' in $f [FAIL]"
			rc=1
		fi
	done
done

taint_after="$(cat /proc/sys/kernel/tainted)"
warn_after="$(dmesg | grep -cE 'dpu_crtc_debugfs_state_show|dpu_crtc\.c:662' || true)"

if [ "$warn_after" -gt "$warn_before" ]; then
	echo "drivers/gpu/dpu_crtc_debugfs_state: WARNING emitted during debugfs state read ($warn_before -> $warn_after) [FAIL]"
	exit 1
fi

if [ $((taint_before & 512)) -eq 0 ] && [ $((taint_after & 512)) -ne 0 ]; then
	echo "drivers/gpu/dpu_crtc_debugfs_state: TAINT_WARN set ($taint_before -> $taint_after) [FAIL]"
	exit 1
fi

if [ "$rc" -ne 0 ]; then
	exit 1
fi

echo "drivers/gpu/dpu_crtc_debugfs_state: ok"
