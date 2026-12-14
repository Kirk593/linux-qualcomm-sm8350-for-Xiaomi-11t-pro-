#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Reproducible kernel, DTB, and Android Boot Image packaging script for the
# OnePlus 9 Pro 5G (LE2123, lemonadep, SM8350 / lahaina).
#
# Produces in OUT_DIR (default: ./out) and packages into DIST_DIR (default: ./out/dist):
#   - Image                          (uncompressed arm64 Linux kernel packed into boot.img)
#   - Image.gz                       (gzip-compressed arm64 kernel)
#   - sm8350-oneplus-lemonadep.dtb   (device tree blob packed into vendor_boot.img)
#   - initramfs.cpio.lz4             (generic ramdisk packed into boot.img)
#   - vendor_ramdisk.cpio.lz4        (vendor ramdisk packed into vendor_boot.img)
#   - boot.img                       (Android Boot Image, header v3 by default matching stock, or v4/v2)
#   - vendor_boot.img                (Android Vendor Boot Image, header v3 by default, or v4)
#   - SHA256SUMS                     (reproducible SHA-256 manifest)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="${SCRIPT_DIR}"

DEVICE_NAME="lemonadep"
GADGET_PRODUCT="OnePlus 9 Pro (SM8350)"
WATCHDOG_PARAM="lemonadep_watchdog"
REQUIRE_EFFECTIVE_ROOT=1
SSH_KEY_ONLY=0
INSTALL_SUDO_SHIM=0
INCLUDE_LEMONADEP_HELPERS=1
REBOOT_FASTBOOT_SRC="${REPO_ROOT}/Documentation/oneplus-lemonadep/lemonadep-reboot-fastboot"
REBOOT_FASTBOOT_DST_NAME="lemonadep-reboot-fastboot"

DEFCONFIG="omnipha_sm8350_defconfig"
DTB_REL="qcom/sm8350-oneplus-lemonadep.dtb"
DTB_BASENAME="sm8350-oneplus-lemonadep.dtb"

OUT_DIR="${OUT_DIR:-${REPO_ROOT}/out}"
DIST_DIR="${DIST_DIR:-}"
JOBS="${JOBS:-$(nproc)}"
INITRAMFS="${INITRAMFS:-}"
VENDOR_RAMDISK="${VENDOR_RAMDISK:-}"
STOCK_VENDOR_BOOT="${STOCK_VENDOR_BOOT:-}"
INPLACE_STOCK_VBOOT=1
CUSTOM_DTB="${CUSTOM_DTB:-}"
KERNEL_IMAGE="${KERNEL_IMAGE:-Image}"
BUSYBOX="${BUSYBOX:-}"
DROPBEAR_DIR="${DROPBEAR_DIR:-}"
SSH_AUTHORIZED_KEYS="${SSH_AUTHORIZED_KEYS:-}"
DEFAULT_CMDLINE="earlycon=tty0,115200n8 console=ttyMSM0,115200n8 console=tty0 loglevel=7 printk.time=1 clk_ignore_unused pd_ignore_unused nokaslr qcom_scm.download_mode=0 ramoops.ecc=16 panic_on_no_udc=1 panic=5 oops=panic lemonadep_watchdog=600 root=PARTLABEL=linux rootfstype=ext4 rw rootwait"
CMDLINE="${CMDLINE:-${DEFAULT_CMDLINE}}"
VENDOR_CMDLINE="${VENDOR_CMDLINE:-${DEFAULT_CMDLINE}}"

CLEAN_BUILD=0
SKIP_KERNEL=0
WITH_MODULES=1
SYNC_DEFCONFIG=0
DTC_SYMBOLS=0

# Measured on stock OxygenOS 14 boot_b.img / vendor_boot_b.img (LE2123_14.0.0.1902):
# header_version=3 (override with --header-version 2|3|4), pagesize=4096,
# base=0x0, kernel_offset=0x8000, ramdisk_offset=0x1000000, tags_offset=0x100, dtb_offset=0x1f00000.
BOOT_HEADER_VERSION="${BOOT_HEADER_VERSION:-3}"
BOOT_PAGE_SIZE=4096
BOOT_BASE="0x00000000"
BOOT_KERNEL_OFFSET="0x00008000"
BOOT_RAMDISK_OFFSET="0x01000000"
BOOT_TAGS_OFFSET="0x00000100"
BOOT_DTB_OFFSET="0x01f00000"

usage() {
	cat <<EOF
Usage: $(basename "$0") [OPTIONS]

Builds Image, Image.gz, modules, ${DTB_BASENAME}, boot.img, and vendor_boot.img
for the OnePlus 9 Pro 5G (LE2123, lemonadep, SM8350 / lahaina) into DIST_DIR.

Options:
  --clean                    Remove OUT_DIR and DIST_DIR before building
  --skip-kernel              Skip kernel/DTB make step (repackage existing OUT_DIR outputs)
  --sync-defconfig           Force re-applying DEFCONFIG before building kernel
  --no-modules               Skip building kernel modules
  --dtc-symbols              Pass DTC_FLAGS=-@ when compiling DTBs
  --header-version 2|3|4     Android boot/vendor_boot header version (default: ${BOOT_HEADER_VERSION})
  --dtb PATH                 Override DTB packed into vendor_boot.img (or v2 boot.img)
  --stock-vendor-boot PATH   Replace DTB #0 in-place inside stock v3 vendor_boot.img
  --initramfs PATH           Use custom LZ4 cpio initramfs for boot.img
  --vendor-ramdisk PATH      Use custom LZ4 cpio vendor ramdisk for vendor_boot.img
  --kernel NAME              Kernel image to pack into boot.img: Image (default) or Image.gz
  --busybox PATH             Use an explicit aarch64 static busybox binary
  --dropbear-dir PATH        Copy an arm64 dropbear root overlay dir into initramfs for SSH
  --authorized-keys PATH     Install SSH authorized_keys into initramfs /root/.ssh/authorized_keys
  --cmdline STR              Override kernel/vendor_boot command line
  --out-dir PATH             Kbuild O= directory (default: ${REPO_ROOT}/out)
  --dist-dir PATH            Artifact output directory (default: <out-dir>/dist)
  -j, --jobs N               Parallel make jobs (default: nproc=${JOBS})
  -h, --help                 Show this help and exit
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--clean)
			CLEAN_BUILD=1
			shift
			;;
		--skip-kernel)
			SKIP_KERNEL=1
			shift
			;;
		--sync-defconfig)
			SYNC_DEFCONFIG=1
			shift
			;;
		--no-modules)
			WITH_MODULES=0
			shift
			;;
		--dtc-symbols)
			DTC_SYMBOLS=1
			shift
			;;
		--header-version)
			BOOT_HEADER_VERSION="$2"
			shift 2
			;;
		--dtb)
			CUSTOM_DTB="$2"
			shift 2
			;;
		--stock-vendor-boot)
			STOCK_VENDOR_BOOT="$2"
			shift 2
			;;
		--initramfs)
			INITRAMFS="$2"
			shift 2
			;;
		--vendor-ramdisk)
			VENDOR_RAMDISK="$2"
			shift 2
			;;
		--kernel)
			KERNEL_IMAGE="$2"
			shift 2
			;;
		--busybox)
			BUSYBOX="$2"
			shift 2
			;;
		--dropbear-dir)
			DROPBEAR_DIR="$2"
			shift 2
			;;
		--authorized-keys)
			SSH_AUTHORIZED_KEYS="$2"
			shift 2
			;;
		--cmdline)
			CMDLINE="$2"
			VENDOR_CMDLINE="$2"
			shift 2
			;;
		--out-dir)
			OUT_DIR="$2"
			shift 2
			;;
		--dist-dir)
			DIST_DIR="$2"
			shift 2
			;;
		-j|--jobs)
			JOBS="$2"
			shift 2
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			echo "ERROR: unknown option: $1" >&2
			usage >&2
			exit 1
			;;
	esac
done

case "${BOOT_HEADER_VERSION}" in
	2|3|4) ;;
	*)
		echo "ERROR: --header-version must be 2, 3, or 4 (got '${BOOT_HEADER_VERSION}')" >&2
		exit 1
		;;
esac

if [ -z "${DIST_DIR}" ]; then
	DIST_DIR="${OUT_DIR}/dist"
fi

# shellcheck source=tools/sm8350_build_common.sh
. "${REPO_ROOT}/tools/sm8350_build_common.sh"

sm8350_require_tools
sm8350_setup_reproducibility_env

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/build-lemonadep.XXXXXX")"
trap 'rm -rf "${TMP_DIR}"' EXIT

if [ "${CLEAN_BUILD}" -eq 1 ]; then
	rm -rf "${OUT_DIR}" "${DIST_DIR}"
fi

if [ "${SKIP_KERNEL}" -eq 0 ]; then
	sm8350_build_kernel_and_dtbs
fi

IMAGE_RAW="${OUT_DIR}/arch/arm64/boot/Image"
IMAGE_GZ="${OUT_DIR}/arch/arm64/boot/Image.gz"
DTB_IMG="${CUSTOM_DTB:-${OUT_DIR}/arch/arm64/boot/dts/${DTB_REL}}"

for f in "${IMAGE_RAW}" "${IMAGE_GZ}" "${DTB_IMG}"; do
	[ -f "${f}" ] || { echo "ERROR: expected build output missing: ${f}" >&2; exit 1; }
done

mkdir -p "${DIST_DIR}"
cp "${IMAGE_RAW}" "${DIST_DIR}/Image"
cp "${IMAGE_GZ}" "${DIST_DIR}/Image.gz"
cp "${DTB_IMG}" "${DIST_DIR}/${DTB_BASENAME}"

sm8350_prepare_initramfs "${DIST_DIR}/initramfs.cpio.lz4"
sm8350_prepare_vendor_ramdisk "${DIST_DIR}/vendor_ramdisk.cpio.lz4"

case "${KERNEL_IMAGE}" in
	Image|Image.gz) ;;
	*)
		echo "ERROR: --kernel must be 'Image' or 'Image.gz' (got '${KERNEL_IMAGE}')" >&2
		exit 1
		;;
esac

sm8350_pack_android_images

MANIFEST_FILES=(
	Image
	Image.gz
	"${DTB_BASENAME}"
	initramfs.cpio.lz4
	boot.img
)
if [ "${BOOT_HEADER_VERSION}" -ge 3 ]; then
	MANIFEST_FILES+=(vendor_ramdisk.cpio.lz4 vendor_boot.img)
fi

sm8350_write_manifest "${MANIFEST_FILES[@]}"

echo "Build and Boot Image v${BOOT_HEADER_VERSION} verification succeeded."
echo "Artifacts in: ${DIST_DIR}"
cat "${DIST_DIR}/SHA256SUMS"
