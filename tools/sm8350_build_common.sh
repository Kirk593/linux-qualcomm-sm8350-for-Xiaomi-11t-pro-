# SPDX-License-Identifier: BSD-3-Clause
# Shared SM8350 kernel, DTB, initramfs, and Android boot image packaging helpers.

sm8350_require_tools() {
	if ! command -v clang >/dev/null 2>&1 && [ -x /usr/lib/llvm-17/bin/clang ]; then
		PATH="/usr/lib/llvm-17/bin:${PATH}"
		export PATH
	fi
	local missing=0
	for tool in make clang ld.lld llvm-objcopy mkbootimg unpack_bootimg dtc python3 cpio gzip lz4 sha256sum find sort; do
		if ! command -v "${tool}" >/dev/null 2>&1; then
			echo "ERROR: required tool not found in PATH: ${tool}" >&2
			missing=1
		fi
	done
	if [ "${missing}" -ne 0 ]; then
		exit 1
	fi
}

sm8350_setup_reproducibility_env() {
	export LC_ALL=C
	export TZ=UTC0

	if [ -z "${SOURCE_DATE_EPOCH:-}" ]; then
		SOURCE_DATE_EPOCH=1797000000
	fi
	export SOURCE_DATE_EPOCH

	if [ -z "${KBUILD_BUILD_TIMESTAMP:-}" ]; then
		KBUILD_BUILD_TIMESTAMP="$(date -u -d "@${SOURCE_DATE_EPOCH}" '+%a %b %d %H:%M:%S UTC %Y')"
	fi
	export KBUILD_BUILD_TIMESTAMP
	export KBUILD_BUILD_VERSION="${KBUILD_BUILD_VERSION:-1}"
	export KBUILD_BUILD_USER="${KBUILD_BUILD_USER:-omnipha}"
	export KBUILD_BUILD_HOST="${KBUILD_BUILD_HOST:-sm8350}"
}

sm8350_build_deterministic_cpio() {
	local src_dir="$1"
	local out_file="$2"
	local include_root="$3"
	local comp="${4:-lz4}"
	local create_devs="${5:-0}"

	local runner=(sh -s)
	if command -v fakeroot >/dev/null 2>&1; then
		runner=(fakeroot -- sh -s)
	elif [ "${create_devs}" = "1" ]; then
		create_devs="0"
	fi

	"${runner[@]}" "${src_dir}" "${out_file}" "${include_root}" "${comp}" "${create_devs}" "${SOURCE_DATE_EPOCH}" <<'CPIO_SH'
set -eu
src_dir="$1"
out_file="$2"
include_root="$3"
comp="$4"
create_devs="$5"
epoch="$6"

if [ "${create_devs}" = "1" ]; then
	mknod -m 0622 "${src_dir}/dev/console" c 5 1
	mknod -m 0644 "${src_dir}/dev/kmsg" c 1 11
	mknod -m 0666 "${src_dir}/dev/null" c 1 3
	mknod -m 0666 "${src_dir}/dev/zero" c 1 5
	mknod -m 0666 "${src_dir}/dev/ptmx" c 5 2
	mknod -m 0666 "${src_dir}/dev/tty" c 5 0
	mknod -m 0620 "${src_dir}/dev/tty0" c 4 0
	mknod -m 0620 "${src_dir}/dev/tty1" c 4 1
fi

find "${src_dir}" -exec touch -h -d "@${epoch}" {} +
if [ "${include_root}" = "1" ]; then
	(
		cd "${src_dir}"
		find . -print0 | LC_ALL=C sort -z | \
			cpio --null --reproducible -o -H newc --owner=0:0 --quiet
	)
else
	(
		cd "${src_dir}"
		find . -mindepth 1 -print0 | LC_ALL=C sort -z | \
			cpio --null --reproducible -o -H newc --owner=0:0 --quiet
	)
fi | case "${comp}" in
	lz4) lz4 -l -9 -c > "${out_file}" ;;
	gzip) gzip -n -9 > "${out_file}" ;;
	*) echo "ERROR: unsupported cpio compressor: ${comp}" >&2; exit 1 ;;
esac
CPIO_SH
}

sm8350_verify_busybox_aarch64() {
	local bb_path="$1"
	local label="${2:-BUSYBOX}"
	[ -f "${bb_path}" ] || { echo "ERROR: ${label} not found: ${bb_path}" >&2; exit 1; }
	if command -v file >/dev/null 2>&1; then
		local bb_desc
		bb_desc="$(file -b "${bb_path}")"
		case "${bb_desc}" in
			*aarch64*|*ARM\ aarch64*) ;;
			*)
				echo "ERROR: ${label} does not appear to be an aarch64 binary: ${bb_desc}" >&2
				exit 1
				;;
		esac
		case "${bb_desc}" in
			*statically\ linked*|*static-pie\ linked*) ;;
			*)
				echo "ERROR: ${label} must be statically linked for initramfs: ${bb_desc}" >&2
				exit 1
				;;
		esac
	fi
}

sm8350_resolve_busybox_aarch64() {
	if [ -n "${BUSYBOX}" ]; then
		sm8350_verify_busybox_aarch64 "${BUSYBOX}"
		printf '%s\n' "${BUSYBOX}"
		return 0
	fi

	local cached_bb="${OUT_DIR}/tools/busybox-aarch64"
	if [ -x "${cached_bb}" ]; then
		sm8350_verify_busybox_aarch64 "${cached_bb}"
		printf '%s\n' "${cached_bb}"
		return 0
	fi

	mkdir -p "${OUT_DIR}/tools"
	local deb_path="${BUSYBOX_DEB:-${HOME}/sm7635-build/busybox-static_1.37.0-7ubuntu1_arm64.deb}"
	if [ -f "${deb_path}" ] && command -v dpkg-deb >/dev/null 2>&1; then
		local extract_dir="${TMP_DIR}/busybox-deb"
		mkdir -p "${extract_dir}"
		dpkg-deb -x "${deb_path}" "${extract_dir}"
		sm8350_verify_busybox_aarch64 "${extract_dir}/usr/bin/busybox" "busybox from ${deb_path}"
		install -m 0755 "${extract_dir}/usr/bin/busybox" "${cached_bb}"
		printf '%s\n' "${cached_bb}"
		return 0
	fi

	if command -v apt-get >/dev/null 2>&1 && apt-cache show busybox-static:arm64 >/dev/null 2>&1; then
		for tool in ar tar; do
			command -v "${tool}" >/dev/null 2>&1 || {
				echo "ERROR: ${tool} is required to extract busybox-static:arm64" >&2
				exit 1
			}
		done
		local fetch_dir="${TMP_DIR}/busybox-fetch"
		mkdir -p "${fetch_dir}"
		echo "Fetching busybox-static:arm64 via apt-get download..." >&2
		(
			cd "${fetch_dir}"
			apt-get download busybox-static:arm64 >/dev/null
			local deb_file
			deb_file="$(find . -maxdepth 1 -name 'busybox-static_*_arm64.deb' | head -n 1)"
			[ -n "${deb_file}" ] || { echo "ERROR: busybox-static arm64 .deb not downloaded" >&2; exit 1; }
			ar x "${deb_file}"
			local data_tar
			data_tar="$(find . -maxdepth 1 -name 'data.tar.*' | head -n 1)"
			[ -n "${data_tar}" ] || { echo "ERROR: data.tar.* missing from ${deb_file}" >&2; exit 1; }
			tar -xf "${data_tar}" ./usr/bin/busybox
		)
		sm8350_verify_busybox_aarch64 "${fetch_dir}/usr/bin/busybox"
		install -m 0755 "${fetch_dir}/usr/bin/busybox" "${cached_bb}"
		printf '%s\n' "${cached_bb}"
		return 0
	fi

	if command -v curl >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1; then
		local dl_dir="${TMP_DIR}/busybox-dl"
		local bb_url="https://ports.ubuntu.com/ubuntu-ports/pool/main/b/busybox/busybox-static_1.37.0-7ubuntu1_arm64.deb"
		local bb_sha="fcf50794faf920455895d7ef103d1c54b9ebf7f18d2e52982dbf3903b7769592"
		mkdir -p "${dl_dir}"
		echo "Downloading busybox-static arm64..." >&2
		curl -fL --retry 3 --retry-delay 2 -o "${dl_dir}/busybox.deb" "${bb_url}"
		printf '%s  %s\n' "${bb_sha}" "${dl_dir}/busybox.deb" | sha256sum -c - >/dev/null
		dpkg-deb -x "${dl_dir}/busybox.deb" "${dl_dir}/root"
		sm8350_verify_busybox_aarch64 "${dl_dir}/root/usr/bin/busybox"
		install -m 0755 "${dl_dir}/root/usr/bin/busybox" "${cached_bb}"
		printf '%s\n' "${cached_bb}"
		return 0
	fi

	echo "ERROR: could not fetch or locate static aarch64 busybox (pass --busybox PATH)" >&2
	exit 1
}

sm8350_resolve_dropbear_aarch64() {
	if [ -n "${DROPBEAR_BIN:-}" ]; then
		sm8350_verify_busybox_aarch64 "${DROPBEAR_BIN}" "DROPBEAR_BIN"
		printf '%s\n' "${DROPBEAR_BIN}"
		return 0
	fi

	local cached_db="${OUT_DIR}/tools/dropbear-aarch64"
	if [ -x "${cached_db}" ]; then
		sm8350_verify_busybox_aarch64 "${cached_db}" "cached dropbear"
		printf '%s\n' "${cached_db}"
		return 0
	fi

	local host_cached="${HOME}/sm7635-build/dropbear-2026.94-aarch64-static"
	if [ -x "${host_cached}" ]; then
		sm8350_verify_busybox_aarch64 "${host_cached}" "host dropbear"
		mkdir -p "${OUT_DIR}/tools"
		install -m 0755 "${host_cached}" "${cached_db}"
		printf '%s\n' "${cached_db}"
		return 0
	fi

	if ! command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
		echo "ERROR: aarch64-linux-gnu-gcc is required to build static dropbear (or pass --dropbear-bin / --dropbear-dir)" >&2
		exit 1
	fi

	local tarball="${DROPBEAR_TARBALL:-${HOME}/sm7635-build/dropbear-2026.94.tar.bz2}"
	local db_url="https://matt.ucc.asn.au/dropbear/releases/dropbear-2026.94.tar.bz2"
	local db_sha="e098034a843699200c8c977a991fff73159735bf795d5f72ef672c41a6b1ae81"
	if [ ! -f "${tarball}" ]; then
		command -v curl >/dev/null 2>&1 || {
			echo "ERROR: missing dropbear tarball ${tarball} and curl unavailable" >&2
			exit 1
		}
		mkdir -p "${TMP_DIR}/db-dl"
		tarball="${TMP_DIR}/db-dl/dropbear-2026.94.tar.bz2"
		echo "Downloading dropbear 2026.94..." >&2
		curl -fL --retry 3 --retry-delay 2 -o "${tarball}" "${db_url}"
	fi
	printf '%s  %s\n' "${db_sha}" "${tarball}" | sha256sum -c - >/dev/null

	local db_src="${TMP_DIR}/db-build"
	mkdir -p "${db_src}" "${OUT_DIR}/tools"
	echo "Building key-only static arm64 Dropbear..." >&2
	(
		cd "${db_src}"
		tar -xjf "${tarball}" --strip-components=1
		cat > localoptions.h <<'OPTIONS'
#define DROPBEAR_SVR_PASSWORD_AUTH 0
#define DROPBEAR_SVR_PAM_AUTH 0
#define DROPBEAR_SVR_LOCALTCPFWD 0
#define DROPBEAR_SVR_REMOTETCPFWD 0
#define DROPBEAR_DSS 0
#define DO_MOTD 0
OPTIONS
		CC=aarch64-linux-gnu-gcc ./configure --host=aarch64-linux-gnu \
			--enable-static --disable-zlib --disable-syslog \
			--disable-lastlog --disable-wtmp --disable-utmp \
			--disable-pututline --disable-pututxline >/dev/null
		make -j"${JOBS}" PROGRAMS=dropbear >/dev/null
	)
	sm8350_verify_busybox_aarch64 "${db_src}/dropbear" "built dropbear"
	install -m 0755 "${db_src}/dropbear" "${cached_db}"
	printf '%s\n' "${cached_db}"
}

sm8350_build_reboot_bootloader_bin() {
	local out_bin="$1"
	local src="${REPO_ROOT}/tools/lemonadep_reboot_bootloader.c"
	[ -f "${src}" ] || { echo "ERROR: missing ${src}" >&2; exit 1; }
	clang --target=aarch64-linux-gnu -fuse-ld=lld -nostdlib -static -Os \
		-Wl,--build-id=none "${src}" -o "${out_bin}"
	chmod 0755 "${out_bin}"
}

sm8350_prepare_initramfs() {
	local out_cpio_lz4="$1"
	if [ -n "${INITRAMFS}" ]; then
		[ -f "${INITRAMFS}" ] || { echo "ERROR: INITRAMFS not found: ${INITRAMFS}" >&2; exit 1; }
		cp "${INITRAMFS}" "${out_cpio_lz4}"
		return 0
	fi

	local busybox_bin
	busybox_bin="$(sm8350_resolve_busybox_aarch64)"

	local stage="${TMP_DIR}/initramfs_root"
	mkdir -p "${stage}/bin" "${stage}/sbin" "${stage}/dev" "${stage}/dev/pts" \
		"${stage}/etc" "${stage}/proc" "${stage}/root" "${stage}/run" \
		"${stage}/sys" "${stage}/tmp"
	chmod 0755 "${stage}" "${stage}/bin" "${stage}/sbin" "${stage}/dev" \
		"${stage}/dev/pts" "${stage}/etc" "${stage}/proc" "${stage}/root" \
		"${stage}/run" "${stage}/sys"
	chmod 1777 "${stage}/tmp"

	local gadget_src="${REPO_ROOT}/Documentation/oneplus-lemonadep/gadget-setup.sh"
	[ -f "${gadget_src}" ] || { echo "ERROR: missing ${gadget_src}" >&2; exit 1; }
	install -m 0755 "${gadget_src}" "${stage}/sbin/gadget-setup.sh"

	local rbf_src="${REBOOT_FASTBOOT_SRC:-${REPO_ROOT}/tools/sm8350-reboot-fastboot}"
	local rbf_name="${REBOOT_FASTBOOT_DST_NAME:-${DEVICE_NAME}-reboot-fastboot}"
	[ -f "${rbf_src}" ] || { echo "ERROR: missing ${rbf_src}" >&2; exit 1; }
	install -m 0755 "${rbf_src}" "${stage}/sbin/${rbf_name}"

	if [ "${DEVICE_NAME}" != "lemonadep" ]; then
		mkdir -p "${stage}/etc/default"
		chmod 0755 "${stage}/etc/default"
		cat > "${stage}/etc/default/gadget" <<EOF
GADGET_NAME="${DEVICE_NAME}"
GADGET_SERIAL="${DEVICE_NAME}-0001"
GADGET_MANUFACTURER="Omnipha"
GADGET_PRODUCT="${GADGET_PRODUCT}"
GADGET_UDC="a600000.usb"
GADGET_IP="172.16.42.1/24"
EOF
		chmod 0644 "${stage}/etc/default/gadget"
		ln -s "${rbf_name}" "${stage}/sbin/reboot-fastboot"
	fi

	if [ "${INCLUDE_LEMONADEP_HELPERS:-0}" -eq 1 ]; then
		local adsp_usb_src="${REPO_ROOT}/Documentation/oneplus-lemonadep/lemonadep-adsp-usb-recover.sh"
		[ -f "${adsp_usb_src}" ] || { echo "ERROR: missing ${adsp_usb_src}" >&2; exit 1; }
		install -m 0755 "${adsp_usb_src}" "${stage}/sbin/lemonadep-adsp-usb-recover.sh"

		local udhcpc_hook_src="${REPO_ROOT}/Documentation/oneplus-lemonadep/lemonadep-udhcpc-hook"
		[ -f "${udhcpc_hook_src}" ] || { echo "ERROR: missing ${udhcpc_hook_src}" >&2; exit 1; }
		install -m 0755 "${udhcpc_hook_src}" "${stage}/sbin/lemonadep-udhcpc-hook"
	fi

	sm8350_build_reboot_bootloader_bin "${stage}/sbin/reboot-bootloader"

	if [ "${INSTALL_SUDO_SHIM:-0}" -eq 1 ]; then
		mkdir -p "${stage}/usr/bin" "${stage}/etc/sudoers.d"
		chmod 0755 "${stage}/usr" "${stage}/usr/bin" "${stage}/etc/sudoers.d"
		cat <<'EOF' > "${stage}/etc/sudoers"
root ALL=(ALL:ALL) NOPASSWD: ALL
#includedir /etc/sudoers.d
EOF
		chmod 0440 "${stage}/etc/sudoers"
		cat <<'EOF' > "${stage}/etc/sudoers.d/90-nopasswd"
root ALL=(ALL:ALL) NOPASSWD: ALL
EOF
		chmod 0440 "${stage}/etc/sudoers.d/90-nopasswd"
		cat <<'EOF' > "${stage}/usr/bin/sudo"
#!/bin/sh
set -eu
if [ "$(id -u)" -ne 0 ]; then
	echo "sudo: only root (uid 0) is supported in initramfs" >&2
	exit 1
fi
target_user=""
list_privs=0
while [ "$#" -gt 0 ]; do
	case "$1" in
		-n|-E|-H|-S|-k|-K|-v|-b) shift ;;
		-l) list_privs=1; shift ;;
		-u|-g|-p|-C)
			[ "$#" -ge 2 ] || { echo "sudo: option $1 requires an argument" >&2; exit 2; }
			[ "$1" = "-u" ] && target_user="$2"
			shift 2
			;;
		--) shift; break ;;
		-*) shift ;;
		*) break ;;
	esac
done
if [ -n "${target_user}" ] && [ "${target_user}" != "root" ] && [ "${target_user}" != "0" ]; then
	echo "sudo: unknown user '${target_user}'" >&2
	exit 1
fi
if [ "${list_privs}" -eq 1 ] && [ "$#" -eq 0 ]; then
	echo "User root may run the following commands:"
	echo "    (ALL : ALL) NOPASSWD: ALL"
	exit 0
fi
[ "$#" -gt 0 ] || exit 0
exec "$@"
EOF
		chmod 0755 "${stage}/usr/bin/sudo"
		ln -s /usr/bin/sudo "${stage}/bin/sudo"
	fi

	cat <<'EOF' > "${stage}/etc/passwd"
root::0:0:root:/root:/bin/sh
EOF
	cat <<'EOF' > "${stage}/etc/group"
root:x:0:
EOF
	cat <<'EOF' > "${stage}/etc/shells"
/bin/sh
/bin/ash
EOF

	if [ -n "${DROPBEAR_DIR}" ]; then
		[ -d "${DROPBEAR_DIR}" ] || { echo "ERROR: DROPBEAR_DIR not found: ${DROPBEAR_DIR}" >&2; exit 1; }
		cp -a "${DROPBEAR_DIR}/." "${stage}/"
	elif [ "${SSH_KEY_ONLY:-0}" -eq 1 ]; then
		local dropbear_bin
		dropbear_bin="$(sm8350_resolve_dropbear_aarch64)"
		mkdir -p "${stage}/usr/sbin"
		chmod 0755 "${stage}/usr" "${stage}/usr/sbin"
		install -m 0755 "${dropbear_bin}" "${stage}/usr/sbin/dropbear"
	fi

	if [ -z "${SSH_AUTHORIZED_KEYS}" ] && [ "${SSH_KEY_ONLY:-0}" -eq 1 ]; then
		for cand in \
			"${HOME}/.ssh/id_ed25519.pub" \
			"${HOME}/.ssh/id_rsa.pub" \
			"${HOME}/.ssh/authorized_keys"; do
			if [ -s "${cand}" ]; then
				SSH_AUTHORIZED_KEYS="${cand}"
				break
			fi
		done
	fi

	if [ -n "${SSH_AUTHORIZED_KEYS}" ]; then
		[ -s "${SSH_AUTHORIZED_KEYS}" ] || { echo "ERROR: SSH_AUTHORIZED_KEYS not found or empty: ${SSH_AUTHORIZED_KEYS}" >&2; exit 1; }
		mkdir -p "${stage}/root/.ssh"
		chmod 0700 "${stage}/root" "${stage}/root/.ssh"
		install -m 0600 "${SSH_AUTHORIZED_KEYS}" "${stage}/root/.ssh/authorized_keys"
	elif [ "${SSH_KEY_ONLY:-0}" -eq 1 ]; then
		echo "ERROR: key-only root SSH requires an SSH public key (pass --authorized-keys PATH)" >&2
		exit 1
	fi

	local wd_param="${WATCHDOG_PARAM:-${DEVICE_NAME}_watchdog}"
	local ssh_key_only="${SSH_KEY_ONLY:-0}"

	cat <<EOF > "${stage}/init"
#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
#
# BusyBox initramfs /init for ${DEVICE_NAME} (SM8350).
# Includes automatic fastboot return watchdog (default 600 s, disarmed by /run/boot-ok
# or ${wd_param}=0) and USB-C gadget console + networking + Dropbear SSH.

export PATH=/sbin:/bin:/usr/sbin:/usr/bin
export HOME=/root
export TERM=vt100

mkdir -p /proc /sys /dev /dev/pts /run /tmp /root
mount -t proc proc /proc 2>/dev/null || true
mount -t sysfs sysfs /sys 2>/dev/null || true
mount -t devtmpfs devtmpfs /dev 2>/dev/null || true
mkdir -p /dev/pts /sys/fs/pstore
mount -t devpts devpts /dev/pts 2>/dev/null || true
mount -t pstore pstore /sys/fs/pstore 2>/dev/null || true
mount -t tmpfs tmpfs /run 2>/dev/null || true

log_msg() {
	echo "\$*" > /dev/kmsg 2>/dev/null || true
	if [ -c /dev/tty0 ]; then
		echo "\$*" > /dev/tty0 2>/dev/null || true
	fi
}

log_msg "initramfs: mounted /proc /sys /dev /dev/pts"

# Parse return-path timers and hooks from /proc/cmdline.
# Default userspace watchdog is 600 s (10 minutes) unless overridden.
WD_TIMEOUT=600
UNCOND_REBOOT=0
PANIC_ON_NO_UDC=0
for arg in \$(cat /proc/cmdline 2>/dev/null || true); do
	case "\${arg}" in
		${wd_param}=*|fastboot_watchdog=*)
			val="\${arg#*=}"
			case "\${val}" in
				''|*[!0-9]*) ;;
				*) WD_TIMEOUT="\${val}" ;;
			esac
			;;
		reboot_bootloader_after=*)
			val="\${arg#reboot_bootloader_after=}"
			case "\${val}" in
				''|*[!0-9]*) ;;
				*) UNCOND_REBOOT="\${val}" ;;
			esac
			;;
		panic_on_no_udc=1)
			PANIC_ON_NO_UDC=1
			;;
	esac
done

# Arm userspace watchdog timer immediately so a stalled boot returns to fastboot.
WD_PID=""
if [ "\${WD_TIMEOUT}" -gt 0 ]; then
	log_msg "initramfs: arming userspace fastboot watchdog (\${WD_TIMEOUT}s; touch /run/boot-ok to disarm)"
	(
		sleep "\${WD_TIMEOUT}"
		if [ ! -e /run/boot-ok ]; then
			log_msg "initramfs: userspace watchdog (\${WD_TIMEOUT}s) expired without /run/boot-ok; returning to fastboot"
			exec /sbin/${rbf_name}
		fi
	) &
	WD_PID=\$!
fi

if [ "\${UNCOND_REBOOT}" -gt 0 ]; then
	log_msg "initramfs: scheduling unconditional fastboot return in \${UNCOND_REBOOT}s"
	(
		sleep "\${UNCOND_REBOOT}"
		log_msg "initramfs: reboot_bootloader_after=\${UNCOND_REBOOT}s expired; returning to fastboot"
		exec /sbin/${rbf_name}
	) &
fi

mkdir -p /run/pstore
pstore_count=0
for f in /sys/fs/pstore/*; do
	[ -e "\$f" ] || continue
	cp "\$f" /run/pstore/ 2>/dev/null || true
	sz=\$(wc -c < "\$f" 2>/dev/null || echo 0)
	log_msg "initramfs: pstore file \${f##*/} (\${sz} B)"
	pstore_count=\$((pstore_count + 1))
done
if [ "\${pstore_count}" -eq 0 ]; then
	log_msg "initramfs: /sys/fs/pstore empty"
fi

if /sbin/gadget-setup.sh; then
	log_msg "initramfs: usb gadget bound OK"
else
	log_msg "initramfs: gadget-setup failed (no UDC or configfs error)"
	if [ "\${PANIC_ON_NO_UDC}" -eq 1 ]; then
		log_msg "initramfs: panic_on_no_udc=1 set; triggering fastboot recovery"
		dmesg > /run/pstore/live-dmesg.txt 2>/dev/null || true
		sync
		sleep 2
		exec /sbin/${rbf_name}
	fi
fi

dmesg > /run/pstore/live-dmesg.txt 2>/dev/null || true

# Optional persistent rootfs boot: parse root=, rootfstype=, rootwait from /proc/cmdline.
ROOT_SPEC=""
ROOT_FSTYPE="ext4"
ROOT_WAIT=0
for arg in \$(cat /proc/cmdline 2>/dev/null || true); do
	case "\${arg}" in
		root=*) ROOT_SPEC="\${arg#root=}" ;;
		rootfstype=*) ROOT_FSTYPE="\${arg#rootfstype=}" ;;
		rootwait) ROOT_WAIT=1 ;;
	esac
done

switch_to_mnt() {
	target_init=""
	if [ -x /mnt/sbin/init ]; then
		target_init="/sbin/init"
	elif [ -x /mnt/init ]; then
		target_init="/init"
	fi
	if [ -z "\${target_init}" ]; then
		log_msg "initramfs: /mnt mounted but neither /mnt/sbin/init nor /mnt/init is executable"
		return 1
	fi
	if [ -n "\${WD_PID}" ]; then
		kill "\${WD_PID}" 2>/dev/null || true
	fi
	log_msg "initramfs: switching root to /mnt \${target_init}"
	dmesg > /run/pstore/live-dmesg.txt 2>/dev/null || true
	mkdir -p /mnt/proc /mnt/sys /mnt/dev /mnt/run
	mount --move /run /mnt/run 2>/dev/null || true
	mount --move /proc /mnt/proc 2>/dev/null || true
	mount --move /sys /mnt/sys 2>/dev/null || true
	mount --move /dev /mnt/dev 2>/dev/null || true
	exec switch_root /mnt "\${target_init}" || true
	mount --move /mnt/run /run 2>/dev/null || true
	mount --move /mnt/proc /proc 2>/dev/null || true
	mount --move /mnt/sys /sys 2>/dev/null || true
	mount --move /mnt/dev /dev 2>/dev/null || true
	return 1
}

if [ -n "\${ROOT_SPEC}" ]; then
	log_msg "initramfs: mounting persistent root \${ROOT_SPEC} (\${ROOT_FSTYPE})"
	mkdir -p /mnt
	root_tries=10
	[ "\${ROOT_WAIT}" -eq 1 ] && root_tries=30
	r_i=0
	root_dev=""
	while [ "\${r_i}" -lt "\${root_tries}" ]; do
		case "\${ROOT_SPEC}" in
			PARTLABEL=*)
				lbl="\${ROOT_SPEC#PARTLABEL=}"
				for uev in /sys/class/block/*/uevent; do
					[ -r "\${uev}" ] || continue
					if grep -qx "PARTNAME=\${lbl}" "\${uev}" 2>/dev/null; then
						cand="/dev/\${uev#/sys/class/block/}"
						cand="\${cand%/uevent}"
						if [ -b "\${cand}" ]; then
							root_dev="\${cand}"
							break
						fi
					fi
				done
				;;
			/dev/*)
				[ -b "\${ROOT_SPEC}" ] && root_dev="\${ROOT_SPEC}"
				;;
		esac
		[ -n "\${root_dev}" ] && break
		usleep 500000 2>/dev/null || sleep 1
		r_i=\$((r_i + 1))
	done
	if [ -n "\${root_dev}" ]; then
		if mount -t "\${ROOT_FSTYPE}" -o rw "\${root_dev}" /mnt 2>/run/pstore/root-mount.log; then
			log_msg "initramfs: mounted \${root_dev} rw"
			switch_to_mnt || log_msg "initramfs: switch_to_mnt failed on \${root_dev}"
			umount /mnt 2>/dev/null || true
		else
			log_msg "initramfs: failed mounting \${root_dev}: \$(cat /run/pstore/root-mount.log 2>/dev/null || true)"
		fi
	else
		log_msg "initramfs: root \${ROOT_SPEC} not found, falling back to initramfs shell"
	fi
fi

if command -v httpd >/dev/null 2>&1; then
	( cd /run/pstore && exec httpd -p 172.16.42.1:8080 -h . ) 2>/dev/null || true
fi

if [ -x /usr/sbin/dropbear ] || [ -x /sbin/dropbear ]; then
	DB_BIN="/sbin/dropbear"
	[ -x /usr/sbin/dropbear ] && DB_BIN="/usr/sbin/dropbear"
	mkdir -p /etc/dropbear
	if [ -s /root/.ssh/authorized_keys ]; then
		DB_OPTS="-R -p 22"
		if "\${DB_BIN}" -h 2>&1 | grep -q -- '^-s[[:space:]]'; then
			DB_OPTS="\${DB_OPTS} -s"
		fi
		if "\${DB_BIN}" -h 2>&1 | grep -q -- '^-E[[:space:]]'; then
			DB_OPTS="\${DB_OPTS} -E"
		fi
		"\${DB_BIN}" \${DB_OPTS} >/run/dropbear.log 2>&1 || true
		log_msg "initramfs: dropbear started on 0.0.0.0:22 (key-only)"
	elif [ "${ssh_key_only}" -eq 0 ]; then
		DB_OPTS="-R -B -p 172.16.42.1:22"
		if "\${DB_BIN}" -h 2>&1 | grep -q -- '^-E[[:space:]]'; then
			DB_OPTS="\${DB_OPTS} -E"
		fi
		"\${DB_BIN}" \${DB_OPTS} >/run/dropbear.log 2>&1 || true
		log_msg "initramfs: dropbear started on 172.16.42.1:22"
	else
		log_msg "initramfs: dropbear skipped (key-only SSH requires /root/.ssh/authorized_keys)"
	fi
fi

waited=0
while [ ! -c /dev/ttyGS0 ] && [ "\${waited}" -lt 5 ]; do
	sleep 1
	waited=\$((waited + 1))
done

if [ -c /dev/ttyGS0 ]; then
	log_msg "initramfs: starting shell on /dev/ttyGS0"
	while :; do
		setsid /bin/sh -c 'exec /bin/sh </dev/ttyGS0 >/dev/ttyGS0 2>&1' || sleep 1
	done
fi

log_msg "initramfs: /dev/ttyGS0 unavailable; falling back to /dev/tty0 shell"
if [ -c /dev/tty0 ]; then
	while :; do
		setsid /bin/sh -c 'exec /bin/sh </dev/tty0 >/dev/tty0 2>&1' || sleep 5
	done
fi

while :; do
	sleep 60
done
EOF
	chmod 0755 "${stage}/init"

	install -m 0755 "${busybox_bin}" "${stage}/bin/busybox"
	for applet in \
		sh ash \
		mount umount mountpoint mkdir rmdir mdev switch_root chroot losetup \
		setsid cttyhack stty tty \
		cat ls cp mv rm ln chmod chown touch stat readlink realpath \
		grep sed awk cut tr sort uniq head tail tee wc find xargs \
		echo printf true false test '[' \
		sleep usleep date uname id env pwd basename dirname seq \
		dmesg ps top kill df du free sync hexdump strings vi less more \
		ip ifconfig ping route netstat httpd wget nc dd sha256sum \
		tar gzip gunzip zcat reboot poweroff halt
	do
		ln -s busybox "${stage}/bin/${applet}"
	done

	sm8350_build_deterministic_cpio "${stage}" "${out_cpio_lz4}" 1 lz4 1
}

sm8350_prepare_vendor_ramdisk() {
	local out_cpio_lz4="$1"
	if [ -n "${VENDOR_RAMDISK}" ]; then
		[ -f "${VENDOR_RAMDISK}" ] || { echo "ERROR: VENDOR_RAMDISK not found: ${VENDOR_RAMDISK}" >&2; exit 1; }
		cp "${VENDOR_RAMDISK}" "${out_cpio_lz4}"
		return 0
	fi

	local stage="${TMP_DIR}/vendor_ramdisk_root"
	mkdir -p "${stage}"
	sm8350_build_deterministic_cpio "${stage}" "${out_cpio_lz4}" 0 lz4
}

sm8350_build_kernel_and_dtbs() {
	local defconfig_path="${REPO_ROOT}/arch/arm64/configs/${DEFCONFIG}"
	local defconfig_sha
	defconfig_sha="$(sha256sum "${defconfig_path}" | awk '{print $1}')"
	local stamp_file="${OUT_DIR}/.${DEFCONFIG}.sha256"

	if [ "${SYNC_DEFCONFIG}" -eq 1 ] || [ ! -f "${OUT_DIR}/.config" ] || [ ! -f "${stamp_file}" ] || [ "$(cat "${stamp_file}")" != "${defconfig_sha}" ]; then
		make -j"${JOBS}" -C "${REPO_ROOT}" O="${OUT_DIR}" ARCH=arm64 LLVM=1 "${DEFCONFIG}"
		make -C "${REPO_ROOT}" O="${OUT_DIR}" ARCH=arm64 LLVM=1 olddefconfig
		printf '%s\n' "${defconfig_sha}" > "${stamp_file}"
	fi

	local targets=(Image Image.gz dtbs)
	if [ "${WITH_MODULES}" -eq 1 ]; then
		targets+=(modules)
	fi
	local make_extra=()
	if [ "${DTC_SYMBOLS}" -eq 1 ]; then
		make_extra+=(DTC_FLAGS=-@)
	fi
	make -j"${JOBS}" -C "${REPO_ROOT}" O="${OUT_DIR}" ARCH=arm64 LLVM=1 "${make_extra[@]}" "${targets[@]}"
}

sm8350_verify_images() {
	local boot_img="$1"
	local vendor_boot_img="$2"
	local expected_kernel="$3"
	local expected_dtb="$4"
	local inplace_vboot="${5:-0}"

	local v_boot="${TMP_DIR}/verify_boot"
	local v_vboot="${TMP_DIR}/verify_vendor_boot"
	mkdir -p "${v_boot}" "${v_vboot}"

	unpack_bootimg --boot_img "${boot_img}" --out "${v_boot}" > "${v_boot}/info.txt"
	grep -qx "boot magic: ANDROID!" "${v_boot}/info.txt" || {
		echo "ERROR: boot.img missing ANDROID! magic" >&2; exit 1;
	}
	grep -qx "boot image header version: ${BOOT_HEADER_VERSION}" "${v_boot}/info.txt" || {
		echo "ERROR: boot.img header version is not ${BOOT_HEADER_VERSION}" >&2; exit 1;
	}
	cmp -s "${expected_kernel}" "${v_boot}/kernel" || {
		echo "ERROR: unpacked boot.img kernel does not match ${expected_kernel}" >&2; exit 1;
	}

	if [ "${BOOT_HEADER_VERSION}" -ge 3 ]; then
		unpack_bootimg --boot_img "${vendor_boot_img}" --out "${v_vboot}" > "${v_vboot}/info.txt"
		grep -qx "boot magic: VNDRBOOT" "${v_vboot}/info.txt" || {
			echo "ERROR: vendor_boot.img missing VNDRBOOT magic" >&2; exit 1;
		}
		grep -qx "vendor boot image header version: ${BOOT_HEADER_VERSION}" "${v_vboot}/info.txt" || {
			echo "ERROR: vendor_boot.img header version is not ${BOOT_HEADER_VERSION}" >&2; exit 1;
		}
		if [ "${inplace_vboot}" -eq 0 ]; then
			cmp -s "${expected_dtb}" "${v_vboot}/dtb" || {
				echo "ERROR: unpacked vendor_boot.img dtb does not match ${expected_dtb}" >&2; exit 1;
			}
		fi
	fi

	if [ "${REQUIRE_EFFECTIVE_ROOT:-0}" -eq 1 ]; then
		local gate_args=(--boot "${boot_img}")
		if [ "${BOOT_HEADER_VERSION}" -ge 3 ]; then
			gate_args+=(--vendor-boot "${vendor_boot_img}")
		fi
		python3 "${REPO_ROOT}/tools/lemonadep_cmdline_gate.py" "${gate_args[@]}" || {
			echo "ERROR: effective cmdline gate failed for packaged images" >&2
			exit 1
		}
	fi
}

sm8350_pack_android_images() {
	local inplace_vboot=0
	if [ "${BOOT_HEADER_VERSION}" -eq 2 ]; then
		mkbootimg \
			--header_version 2 \
			--pagesize "${BOOT_PAGE_SIZE}" \
			--base "${BOOT_BASE}" \
			--kernel_offset "${BOOT_KERNEL_OFFSET}" \
			--ramdisk_offset "${BOOT_RAMDISK_OFFSET}" \
			--tags_offset "${BOOT_TAGS_OFFSET}" \
			--dtb_offset "${BOOT_DTB_OFFSET}" \
			--kernel "${DIST_DIR}/${KERNEL_IMAGE}" \
			--ramdisk "${DIST_DIR}/initramfs.cpio.lz4" \
			--dtb "${DIST_DIR}/${DTB_BASENAME}" \
			--cmdline "${CMDLINE}" \
			--output "${DIST_DIR}/boot.img"
	else
		local boot_extra=()
		if [ -n "${BOOT_OS_VERSION:-}" ]; then
			boot_extra+=(--os_version "${BOOT_OS_VERSION}")
		fi
		if [ -n "${BOOT_OS_PATCH_LEVEL:-}" ]; then
			boot_extra+=(--os_patch_level "${BOOT_OS_PATCH_LEVEL}")
		fi
		mkbootimg \
			--header_version "${BOOT_HEADER_VERSION}" \
			"${boot_extra[@]}" \
			--kernel "${DIST_DIR}/${KERNEL_IMAGE}" \
			--ramdisk "${DIST_DIR}/initramfs.cpio.lz4" \
			--cmdline "${CMDLINE}" \
			--output "${DIST_DIR}/boot.img"

		if [ -n "${STOCK_VENDOR_BOOT}" ] && [ "${INPLACE_STOCK_VBOOT:-0}" -eq 1 ] && [ "${BOOT_HEADER_VERSION}" -eq 3 ]; then
			python3 "${REPO_ROOT}/tools/mkvendorboot_dtb_inplace.py" \
				--stock "${STOCK_VENDOR_BOOT}" \
				--dtb "${DIST_DIR}/${DTB_BASENAME}" \
				--out "${DIST_DIR}/vendor_boot.img" \
				--report "${DIST_DIR}/vendor_boot.abgleich.txt"
			inplace_vboot=1
		else
			local vboot_extra=()
			if [ -n "${BOOT_BOARD:-}" ]; then
				vboot_extra+=(--board "${BOOT_BOARD}")
			fi
			mkbootimg \
				--header_version "${BOOT_HEADER_VERSION}" \
				--pagesize "${BOOT_PAGE_SIZE}" \
				--base "${BOOT_BASE}" \
				--kernel_offset "${BOOT_KERNEL_OFFSET}" \
				--ramdisk_offset "${BOOT_RAMDISK_OFFSET}" \
				--tags_offset "${BOOT_TAGS_OFFSET}" \
				--dtb_offset "${BOOT_DTB_OFFSET}" \
				"${vboot_extra[@]}" \
				--dtb "${DIST_DIR}/${DTB_BASENAME}" \
				--vendor_cmdline "${VENDOR_CMDLINE}" \
				--vendor_ramdisk "${DIST_DIR}/vendor_ramdisk.cpio.lz4" \
				--vendor_boot "${DIST_DIR}/vendor_boot.img"
		fi
	fi

	sm8350_verify_images "${DIST_DIR}/boot.img" "${DIST_DIR}/vendor_boot.img" \
		"${DIST_DIR}/${KERNEL_IMAGE}" "${DIST_DIR}/${DTB_BASENAME}" "${inplace_vboot}"
}

sm8350_write_manifest() {
	(
		cd "${DIST_DIR}"
		sha256sum "$@" > SHA256SUMS
		sha256sum -c SHA256SUMS >/dev/null
	)
}
