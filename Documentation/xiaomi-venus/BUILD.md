# Build Guide — Xiaomi Mi 11 (`M2011K2G`, `venus`, `SM8350` / `lahaina`)

This document describes how to build the mainline Linux kernel, modules, minimal baseline device tree (`sm8350-xiaomi-venus.dtb`), initramfs, and Android boot images for the Xiaomi Mi 11 (`M2011K2G`, `venus`, `SM8350` / `lahaina`).

> [!NOTE]
> This guide covers host compilation and packaging only. Flashing and booting are out of scope for [#50](https://github.com/omnipha/linux-qualcomm-sm8350/issues/50), and all hardware rows in [`STATUS.md`](STATUS.md) remain `⚪ Not measured`.

## 1. Prerequisites

Host build tools (Ubuntu/Debian):

- `clang`, `lld`, `llvm` (`LLVM=1` cross-build for `ARCH=arm64`)
- `flex`, `bison`, `bc`, `libssl-dev`, `libelf-dev`, `pahole`, `python3`, `device-tree-compiler` (`dtc`)
- `mkbootimg`, `unpack_bootimg`, `android-sdk-platform-tools` (`adb`, `fastboot`)
- `binutils` (`ar`), `tar`, `gzip`, `lz4`, `cpio`, `file` (and `busybox-static:arm64` via `apt` multi-arch `arm64`, or `--busybox PATH`)

## 2. Build the Kernel, Modules, and Device Tree

```sh
make -j"$(nproc)" O=out ARCH=arm64 LLVM=1 omnipha_sm8350_defconfig
make O=out ARCH=arm64 LLVM=1 olddefconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=1 Image Image.gz modules qcom/sm8350-xiaomi-venus.dtb
```

Inspect the compiled DTB with `dtc`:

```sh
dtc -I dtb -O dts out/arch/arm64/boot/dts/qcom/sm8350-xiaomi-venus.dtb | head -n 60
```

## 3. Reproducible Packaging (`build-venus.sh`)

[`build-venus.sh`](../../build-venus.sh) reuses the shared SM8350 packaging helpers in [`tools/sm8350_build_common.sh`](../../tools/sm8350_build_common.sh) and outputs artifacts to `out/dist-venus/` (separate from `lemonadep`'s `out/dist/`).

### Host-Only Kernel, DTB, and Initramfs Build (`--initramfs-only`)

Before stock `venus` `boot_b.img` and `vendor_boot_b.img` header fields are verified, run `--initramfs-only` to build and verify `Image`, `Image.gz`, `sm8350-xiaomi-venus.dtb`, `initramfs.cpio.lz4`, `vendor_ramdisk.cpio.lz4`, and `SHA256SUMS` without assuming unverified boot image offsets:

```sh
./build-venus.sh --initramfs-only
```

### Header-Matched `boot.img` + `vendor_boot.img` Build

Once the verified stock `boot_b.img` and `vendor_boot_b.img` dumps are accessible on `VMWARE006`:

```sh
./build-venus.sh \
  --stock-boot /path/to/boot_b.img \
  --stock-vendor-boot /path/to/vendor_boot_b.img \
  --dropbear-dir /path/to/dropbear-overlay \
  --authorized-keys ~/.ssh/id_ed25519.pub
```

`build-venus.sh` refuses to emit `boot.img` / `vendor_boot.img` unless stock header layout fields (`pagesize`, `base`, `kernel_offset`, `ramdisk_offset`, `tags_offset`, `dtb_offset`) are supplied via `--stock-vendor-boot` or explicit offset flags. When `--stock-boot` / `--stock-vendor-boot` are supplied, it also asserts header field parity via `unpack_bootimg`.

### Host-Side Check Commands

```sh
# 1. Verify DTB compilation
make -j"$(nproc)" O=out ARCH=arm64 LLVM=1 qcom/sm8350-xiaomi-venus.dtb

# 2. Verify boot.img / vendor_boot.img headers against stock dumps
unpack_bootimg --boot_img /path/to/boot_b.img --out /tmp/stock-boot
unpack_bootimg --boot_img out/dist-venus/boot.img --out /tmp/gen-boot
unpack_bootimg --boot_img /path/to/vendor_boot_b.img --out /tmp/stock-vboot
unpack_bootimg --boot_img out/dist-venus/vendor_boot.img --out /tmp/gen-vboot

# 3. Verify initramfs contents
mkdir -p /tmp/venus-initramfs
(cd /tmp/venus-initramfs && lz4 -dc /path/to/out/dist-venus/initramfs.cpio.lz4 | cpio -idmu)

# 4. Verify reproducible manifest
(cd out/dist-venus && sha256sum -c SHA256SUMS)
```

## 4. Initramfs & Fastboot Return Path

- **USB gadget & console:** `/init` configures `/etc/default/gadget` (`GADGET_NAME=venus`, `GADGET_IP=172.16.42.1/24`, `GADGET_UDC=a600000.usb`) and runs `/sbin/gadget-setup.sh` (`acm.usb0/console=1` -> `/dev/ttyGS0` + RNDIS `usb0`), then starts an interactive shell on `/dev/ttyGS0`.
- **Key-only root SSH & `sudo`:** When `--dropbear-dir` and `--authorized-keys` are supplied, Dropbear starts with `-R -s -E -p 22` (password/blank-password login disabled; `-B` is never used). `/usr/bin/sudo` provides a minimal passwordless wrapper for `uid 0`.
- **Userspace watchdog (`600 s`):** `/init` arms a `600 s` timer (`venus_watchdog=600` or `fastboot_watchdog=600` on `/proc/cmdline`, disarmed by `touch /run/boot-ok` or `switch_root`). On expiry, it invokes `/sbin/venus-reboot-fastboot` -> `/sbin/reboot-bootloader` (`LINUX_REBOOT_CMD_RESTART2("bootloader")`, with `panic=2` + SysRq `c` fallback).
- **Panic return:** Default cmdline sets `panic=5 oops=panic qcom_scm.download_mode=0` (`CONFIG_NVMEM_REBOOT_MODE=y`, `CONFIG_PANIC_ON_OOPS=y`, `CONFIG_PANIC_TIMEOUT=5`).
- **Hardware key fallback:** Power off the phone, then hold **Volume Down + Power** to enter fastboot (`18d1:d00d`).

## 5. Pending Stock Verification (`#50`)

The following items remain blocked until the private stock inputs on `VMWARE006` (`live.dts`, `boot_b.img`, `vendor_boot_b.img`, `devices/mb015/`, `Xiaomi_Kernel_OpenSource`) are verified:

| Item | Blocked input | Required verification |
|---|---|---|
| `sm8350-xiaomi-venus.dts` board wiring | `live.dts`, `devices/mb015/` | `/memory`, `/reserved-memory`, `ramoops`, `&apps_rsc` regulators, `&ufs_mem_hc`/`&ufs_mem_phy`, `&usb_1`/`a600000.dwc3` PHYs, volume keys, `qcom,msm-id`/`qcom,board-id`, and `nvmem-reboot-mode` |
| `boot.img` / `vendor_boot.img` layout | `boot_b.img`, `vendor_boot_b.img` | `header_version`, `pagesize`, load offsets, `os_version`/`os_patch_level`, kernel compression, and single-DTB vs multi-DTB/AVB `vendor_boot` packing |
