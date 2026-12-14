#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Unit tests for tools/lemonadep_cmdline_gate.py and root= packaging defaults (#103)."""

import importlib.machinery
import importlib.util
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

TOOLS_DIR = os.path.dirname(os.path.realpath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import lemonadep_cmdline_gate as gate  # noqa: E402
import lemonadep_hybrid_dtb as hybrid  # noqa: E402

NO_ROOT_CMDLINE = (
    "earlycon=tty0,115200n8 console=ttyMSM0,115200n8 console=tty0 "
    "loglevel=7 printk.time=1 clk_ignore_unused pd_ignore_unused nokaslr "
    "qcom_scm.download_mode=0 ramoops.ecc=16 panic_on_no_udc=1 "
    "panic=5 oops=panic lemonadep_watchdog=600"
)
GOOD_CMDLINE = f"{NO_ROOT_CMDLINE} root=PARTLABEL=linux rootfstype=ext4 rw rootwait"


def _build_minimal_dtb(tmpdir: str, name: str, bootargs: str | None) -> bytes:
    dts_path = os.path.join(tmpdir, f"{name}.dts")
    dtb_path = os.path.join(tmpdir, f"{name}.dtb")
    prop = f'\t\tbootargs = "{bootargs}";\n' if bootargs is not None else ""
    with open(dts_path, "w", encoding="utf-8") as f:
        f.write(f"/dts-v1/;\n\n/ {{\n\tchosen {{\n{prop}\t}};\n}};\n")
    subprocess.check_call(["dtc", "-q", "-I", "dts", "-O", "dtb", "-o", dtb_path, dts_path])
    with open(dtb_path, "rb") as f:
        return f.read()


def _pad_page(data: bytes, page_size: int = 4096) -> bytes:
    rem = len(data) % page_size
    return data if rem == 0 else data + b"\x00" * (page_size - rem)


def _write_boot_v3(path: str, cmdline: str) -> None:
    hdr = struct.pack(
        "<8s9I1536s",
        b"ANDROID!",
        4096,  # kernel_size
        4096,  # ramdisk_size
        0,     # os_version
        1580,  # header_size
        0, 0, 0, 0,
        3,     # header_version
        cmdline.encode("utf-8"),
    )
    payload = _pad_page(hdr) + b"\x00" * 4096 + b"\x00" * 4096
    with open(path, "wb") as f:
        f.write(payload)


def _write_vendor_boot_v3(path: str, dtb_region: bytes, vendor_cmdline: str = "") -> None:
    hdr = struct.pack(
        "<8s5I2048sI16sIIQ",
        b"VNDRBOOT",
        3,              # header_version
        4096,           # page_size
        0x00008000,     # kernel_addr
        0x01000000,     # ramdisk_addr
        0,              # vendor_ramdisk_size
        vendor_cmdline.encode("utf-8"),
        0x00000100,     # tags_addr
        b"",            # name
        2112,           # header_size
        len(dtb_region),
        0x01F00000,     # dtb_addr
    )
    payload = _pad_page(hdr) + _pad_page(dtb_region)
    with open(path, "wb") as f:
        f.write(payload)


def _write_boot_v2(path: str, cmdline: str, dtb_bytes: bytes) -> None:
    page_size = 4096
    kernel = b"\x00" * page_size
    ramdisk = b"\x00" * page_size
    hdr = struct.pack(
        "<8s9II16s512s32s1024sIQIIQ",
        b"ANDROID!",
        len(kernel),
        0x00008000,
        len(ramdisk),
        0x01000000,
        0,
        0,
        0x00000100,
        page_size,
        2,              # header_version
        0,              # os_version
        b"",            # name
        cmdline[:511].encode("utf-8"),
        b"",            # id
        b"",            # extra_cmdline
        0, 0, 1660,     # recovery_dtbo_size, offset, header_size
        len(dtb_bytes),
        0x01F00000,
    )
    payload = _pad_page(hdr, page_size) + kernel + ramdisk + _pad_page(dtb_bytes, page_size)
    with open(path, "wb") as f:
        f.write(payload)


class EffectiveCmdlineUnitTest(unittest.TestCase):
    def test_default_hybrid_bootargs_has_root(self) -> None:
        self.assertEqual(gate.check_effective_cmdline("", hybrid.DEFAULT_BOOTARGS), [])

    def test_check_effective_cmdline_variants(self) -> None:
        self.assertEqual(gate.check_effective_cmdline(GOOD_CMDLINE, GOOD_CMDLINE), [])
        self.assertEqual(gate.check_effective_cmdline(GOOD_CMDLINE, NO_ROOT_CMDLINE), [])
        self.assertEqual(gate.check_effective_cmdline(NO_ROOT_CMDLINE, GOOD_CMDLINE), [])

        errs_missing = gate.check_effective_cmdline(NO_ROOT_CMDLINE, NO_ROOT_CMDLINE)
        self.assertIn("missing root=PARTLABEL=linux", errs_missing)
        self.assertIn("missing rootfstype=ext4", errs_missing)
        self.assertIn("missing rootwait", errs_missing)

        errs_wrong_root = gate.check_effective_cmdline(
            f"{NO_ROOT_CMDLINE} root=PARTLABEL=linux2 rootfstype=ext4 rootwait",
            "",
        )
        self.assertTrue(any("effective root=" in e for e in errs_wrong_root))

        errs_override = gate.check_effective_cmdline(
            f"{NO_ROOT_CMDLINE} root=/dev/ram0",
            GOOD_CMDLINE,
        )
        self.assertTrue(any("effective root=" in e for e in errs_override))

        errs_no_wait = gate.check_effective_cmdline(
            f"{NO_ROOT_CMDLINE} root=PARTLABEL=linux rootfstype=ext4",
            "",
        )
        self.assertEqual(errs_no_wait, ["missing rootwait"])


@unittest.skipUnless(shutil.which("dtc"), "dtc required")
class EffectiveCmdlineImageTest(unittest.TestCase):
    def test_v3_images_gate_pass_and_fail(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            dtb_good = _build_minimal_dtb(td, "good", GOOD_CMDLINE)
            dtb_bad = _build_minimal_dtb(td, "bad", NO_ROOT_CMDLINE)
            dtb_other = _build_minimal_dtb(td, "other", "console=tty0")

            # Simulate multi-FDT stock vendor_boot region (padded dtb#0 + dtb#1).
            padded0_good = bytearray(dtb_good)
            padded_size = len(dtb_good) + 64
            struct.pack_into(">I", padded0_good, 4, padded_size)
            padded0_good.extend(b"\x00" * 64)
            region_good = bytes(padded0_good) + dtb_other

            boot_good = os.path.join(td, "boot_good.img")
            boot_bad = os.path.join(td, "boot_bad.img")
            vboot_good = os.path.join(td, "vboot_good.img")
            vboot_bad = os.path.join(td, "vboot_bad.img")

            _write_boot_v3(boot_good, GOOD_CMDLINE)
            _write_boot_v3(boot_bad, NO_ROOT_CMDLINE)
            _write_vendor_boot_v3(vboot_good, region_good, vendor_cmdline="androidboot.hardware=qcom")
            _write_vendor_boot_v3(vboot_bad, dtb_bad, vendor_cmdline="androidboot.hardware=qcom")

            # Pass when both carry root=, or either carries root=.
            self.assertEqual(gate.main(["--boot", boot_good, "--vendor-boot", vboot_good]), 0)
            self.assertEqual(gate.main(["--boot", boot_good, "--vendor-boot", vboot_bad]), 0)
            self.assertEqual(gate.main(["--boot", boot_bad, "--vendor-boot", vboot_good]), 0)

            # Fail when effective cmdline lacks root= (#77 failure mode).
            self.assertEqual(gate.main(["--boot", boot_bad, "--vendor-boot", vboot_bad]), 1)

    def test_v2_boot_image_gate_pass_and_fail(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            dtb_good = _build_minimal_dtb(td, "v2_good", GOOD_CMDLINE)
            dtb_bad = _build_minimal_dtb(td, "v2_bad", NO_ROOT_CMDLINE)
            boot_v2_good = os.path.join(td, "boot_v2_good.img")
            boot_v2_bad = os.path.join(td, "boot_v2_bad.img")

            _write_boot_v2(boot_v2_good, GOOD_CMDLINE, dtb_good)
            _write_boot_v2(boot_v2_bad, NO_ROOT_CMDLINE, dtb_bad)

            self.assertEqual(gate.main(["--boot", boot_v2_good]), 0)
            self.assertEqual(gate.main(["--boot", boot_v2_bad]), 1)

    def test_kernel_updater_effective_root_check(self) -> None:
        updater_path = os.path.join(TOOLS_DIR, "lemonadep-kernel-update")
        loader = importlib.machinery.SourceFileLoader("lemonadep_kernel_update", updater_path)
        spec = importlib.util.spec_from_loader(loader.name, loader)
        assert spec is not None
        mod = importlib.util.module_from_spec(spec)
        loader.exec_module(mod)

        with tempfile.TemporaryDirectory() as td:
            dtb_good = _build_minimal_dtb(td, "upd_good", GOOD_CMDLINE)
            dtb_bad = _build_minimal_dtb(td, "upd_bad", NO_ROOT_CMDLINE)
            boot_good = os.path.join(td, "boot_good.img")
            boot_bad = os.path.join(td, "boot_bad.img")
            vboot_good = os.path.join(td, "vboot_good.img")
            vboot_bad = os.path.join(td, "vboot_bad.img")

            _write_boot_v3(boot_good, GOOD_CMDLINE)
            _write_boot_v3(boot_bad, NO_ROOT_CMDLINE)
            _write_vendor_boot_v3(vboot_good, dtb_good)
            _write_vendor_boot_v3(vboot_bad, dtb_bad)

            mod.validate_effective_root(
                mod.validate_boot_v3(boot_good, True),
                mod.validate_vendor_boot_v3(vboot_good),
            )
            with self.assertRaises(ValueError):
                mod.validate_effective_root(
                    mod.validate_boot_v3(boot_bad, True),
                    mod.validate_vendor_boot_v3(vboot_bad),
                )


if __name__ == "__main__":
    unittest.main()
