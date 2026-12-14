#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Effective cmdline gate for OnePlus 9 Pro 5G (lemonadep) boot images.

Validates that the effective kernel command line produced by Oplus SM8350 ABL
(vendor_boot/boot DTB dtb#0 /chosen/bootargs plus boot.img header cmdline)
carries root=PARTLABEL=linux, rootfstype=ext4, and rootwait without later
overrides.
"""

import argparse
import os
import struct
import sys

BOOT_MAGIC = b"ANDROID!"
VENDOR_BOOT_MAGIC = b"VNDRBOOT"
FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE = 1
FDT_END_NODE = 2
FDT_PROP = 3
FDT_NOP = 4
FDT_END = 9

BOOT_HDR_FIXED = struct.Struct("<8s9I")
BOOT_V0_V2_REST = struct.Struct("<I16s512s32s1024s")
BOOT_V2_TAIL = struct.Struct("<IQIIQ")
VENDOR_BOOT_V3_HDR = struct.Struct("<8s5I2048sI16sIIQ")

REQUIRED_ROOT = "root=PARTLABEL=linux"
REQUIRED_FSTYPE = "rootfstype=ext4"
REQUIRED_WAIT = "rootwait"


def _align_up(size: int, page_size: int) -> int:
    return ((size + page_size - 1) // page_size) * page_size


def _cstr(raw: bytes) -> str:
    return raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")


def read_fdt_chosen_bootargs(blob: bytes) -> str:
    """Return /chosen/bootargs from the first FDT in blob (or '' if absent)."""
    if len(blob) < 40:
        raise ValueError(f"DTB blob too small ({len(blob)} B)")
    magic, totalsize, off_dt_struct, off_dt_strings = struct.unpack_from(">4I", blob, 0)
    if magic != FDT_MAGIC:
        raise ValueError(f"Invalid FDT magic {magic:#010x}")
    if totalsize < 40 or totalsize > len(blob):
        raise ValueError(f"Invalid FDT totalsize {totalsize} (blob {len(blob)} B)")
    if off_dt_struct >= totalsize or off_dt_strings >= totalsize:
        raise ValueError("FDT structure/strings offset outside totalsize")

    pos = off_dt_struct
    depth = 0
    in_chosen = False
    while pos + 4 <= totalsize:
        (token,) = struct.unpack_from(">I", blob, pos)
        pos += 4
        if token == FDT_BEGIN_NODE:
            try:
                end = blob.index(b"\x00", pos, totalsize)
            except ValueError as exc:
                raise ValueError("Unterminated FDT node name") from exc
            name = blob[pos:end].decode("utf-8", errors="replace")
            pos = _align_up(end + 1, 4)
            if depth == 1 and name == "chosen":
                in_chosen = True
            depth += 1
        elif token == FDT_END_NODE:
            if depth <= 0:
                raise ValueError("Unbalanced FDT_END_NODE")
            depth -= 1
            if depth == 1 and in_chosen:
                in_chosen = False
        elif token == FDT_PROP:
            if pos + 8 > totalsize:
                raise ValueError("Truncated FDT_PROP header")
            prop_len, nameoff = struct.unpack_from(">2I", blob, pos)
            pos += 8
            if pos + prop_len > totalsize:
                raise ValueError("Truncated FDT_PROP value")
            val = blob[pos:pos + prop_len]
            pos = _align_up(pos + prop_len, 4)
            if in_chosen and depth == 2:
                str_off = off_dt_strings + nameoff
                try:
                    nend = blob.index(b"\x00", str_off, totalsize)
                except ValueError as exc:
                    raise ValueError("Unterminated FDT property name") from exc
                pname = blob[str_off:nend].decode("utf-8", errors="replace")
                if pname == "bootargs":
                    return val.rstrip(b"\x00").decode("utf-8", errors="replace")
        elif token == FDT_NOP:
            continue
        elif token == FDT_END:
            break
        else:
            raise ValueError(f"Unknown FDT token {token:#x} at offset {pos - 4}")
    return ""


def parse_boot_img(path: str) -> dict:
    """Parse Android boot.img (header v0-v4) cmdline and optional embedded v2 DTB."""
    with open(path, "rb") as f:
        hdr = f.read(4096)
        if len(hdr) < BOOT_HDR_FIXED.size:
            raise ValueError(f"{path}: boot image too small")
        magic, *words = BOOT_HDR_FIXED.unpack_from(hdr, 0)
        if magic != BOOT_MAGIC:
            raise ValueError(f"{path}: bad boot magic {magic!r}")
        header_version = words[8]

        if header_version < 3:
            kernel_size, _, ramdisk_size, _, second_size, _, _, page_size, _ = words
            if page_size == 0:
                raise ValueError(f"{path}: invalid page_size 0")
            off = BOOT_HDR_FIXED.size
            _, _, cmdline_raw, _, extra_raw = BOOT_V0_V2_REST.unpack_from(hdr, off)
            cmdline = (_cstr(cmdline_raw) + " " + _cstr(extra_raw)).strip()
            dtb_bytes = b""
            if header_version == 2:
                tail_off = off + BOOT_V0_V2_REST.size
                rec_dtbo_size, _, _, dtb_size, _ = BOOT_V2_TAIL.unpack_from(hdr, tail_off)
                if dtb_size > 0:
                    dtb_pages = (
                        1
                        + (kernel_size + page_size - 1) // page_size
                        + (ramdisk_size + page_size - 1) // page_size
                        + (second_size + page_size - 1) // page_size
                        + (rec_dtbo_size + page_size - 1) // page_size
                    )
                    f.seek(dtb_pages * page_size)
                    dtb_bytes = f.read(dtb_size)
                    if len(dtb_bytes) != dtb_size:
                        raise ValueError(f"{path}: truncated v2 DTB")
            return {
                "header_version": header_version,
                "cmdline": cmdline,
                "dtb_bytes": dtb_bytes,
            }

        cmdline = _cstr(hdr[BOOT_HDR_FIXED.size : BOOT_HDR_FIXED.size + 1536])
        return {
            "header_version": header_version,
            "cmdline": cmdline,
            "dtb_bytes": b"",
        }


def parse_vendor_boot_img(path: str) -> dict:
    """Parse Android vendor_boot.img (header v3/v4) vendor_cmdline and DTB region."""
    with open(path, "rb") as f:
        hdr = f.read(VENDOR_BOOT_V3_HDR.size)
        if len(hdr) < VENDOR_BOOT_V3_HDR.size:
            raise ValueError(f"{path}: vendor_boot image too small")
        (
            magic,
            header_version,
            page_size,
            _kernel_addr,
            _ramdisk_addr,
            vramdisk_size,
            cmdline_raw,
            _tags_addr,
            _name_raw,
            header_size,
            dtb_size,
            _dtb_addr,
        ) = VENDOR_BOOT_V3_HDR.unpack_from(hdr, 0)
        if magic != VENDOR_BOOT_MAGIC:
            raise ValueError(f"{path}: bad vendor_boot magic {magic!r}")
        if header_version < 3 or page_size == 0:
            raise ValueError(
                f"{path}: invalid vendor_boot header_version={header_version} page_size={page_size}"
            )
        dtb_off = _align_up(header_size, page_size) + _align_up(vramdisk_size, page_size)
        f.seek(dtb_off)
        dtb_bytes = f.read(dtb_size)
        if len(dtb_bytes) != dtb_size:
            raise ValueError(f"{path}: truncated vendor_boot DTB region")
        return {
            "header_version": header_version,
            "vendor_cmdline": _cstr(cmdline_raw),
            "dtb_bytes": dtb_bytes,
        }


def check_effective_cmdline(boot_cmdline: str, dtb_bootargs: str) -> list[str]:
    """Validate effective cmdline (DTB chosen/bootargs followed by boot header cmdline)."""
    tokens = dtb_bootargs.split() + boot_cmdline.split()
    errors: list[str] = []

    root_tokens = [t for t in tokens if t.startswith("root=")]
    if not root_tokens:
        errors.append(f"missing {REQUIRED_ROOT}")
    elif root_tokens[-1] != REQUIRED_ROOT:
        errors.append(f"effective root= is {root_tokens[-1]!r}, expected {REQUIRED_ROOT!r}")

    fstype_tokens = [t for t in tokens if t.startswith("rootfstype=")]
    if not fstype_tokens:
        errors.append(f"missing {REQUIRED_FSTYPE}")
    elif fstype_tokens[-1] != REQUIRED_FSTYPE:
        errors.append(
            f"effective rootfstype= is {fstype_tokens[-1]!r}, expected {REQUIRED_FSTYPE!r}"
        )

    if REQUIRED_WAIT not in tokens:
        errors.append(f"missing {REQUIRED_WAIT}")

    return errors


def verify_images(boot_path: str, vendor_boot_path: str | None = None) -> tuple[bool, dict]:
    """Inspect boot.img (+ vendor_boot.img for v3+) and validate effective cmdline."""
    boot_info = parse_boot_img(boot_path)
    hdr_ver = boot_info["header_version"]
    dtb_bytes = boot_info["dtb_bytes"]
    vendor_cmdline = ""

    if hdr_ver >= 3:
        if not vendor_boot_path:
            raise ValueError(
                f"{boot_path}: header_version={hdr_ver} requires --vendor-boot"
            )
        vboot_info = parse_vendor_boot_img(vendor_boot_path)
        vendor_cmdline = vboot_info["vendor_cmdline"]
        dtb_bytes = vboot_info["dtb_bytes"]
    elif vendor_boot_path:
        vboot_info = parse_vendor_boot_img(vendor_boot_path)
        vendor_cmdline = vboot_info["vendor_cmdline"]
        if vboot_info["dtb_bytes"]:
            dtb_bytes = vboot_info["dtb_bytes"]

    if not dtb_bytes:
        raise ValueError("No DTB found in boot/vendor_boot images")

    dtb_bootargs = read_fdt_chosen_bootargs(dtb_bytes)
    errors = check_effective_cmdline(boot_info["cmdline"], dtb_bootargs)
    details = {
        "header_version": hdr_ver,
        "boot_cmdline": boot_info["cmdline"],
        "dtb_bootargs": dtb_bootargs,
        "vendor_cmdline": vendor_cmdline,
        "errors": errors,
    }
    return (len(errors) == 0, details)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--boot", required=True, help="Path to Android boot.img")
    ap.add_argument(
        "--vendor-boot",
        help="Path to Android vendor_boot.img (required for header_version >= 3)",
    )
    args = ap.parse_args(argv)

    try:
        ok, details = verify_images(args.boot, args.vendor_boot)
    except (OSError, ValueError) as exc:
        print(f"ERROR: effective-cmdline gate failed: {exc}", file=sys.stderr)
        return 1

    if not ok:
        print(
            "ERROR: effective-cmdline gate failed: "
            + "; ".join(details["errors"]),
            file=sys.stderr,
        )
        print(
            f"  boot.img header cmdline: {details['boot_cmdline']!r}",
            file=sys.stderr,
        )
        print(
            f"  DTB chosen/bootargs:     {details['dtb_bootargs']!r}",
            file=sys.stderr,
        )
        return 1

    print(
        f"Effective cmdline gate OK (v{details['header_version']}): "
        f"{REQUIRED_ROOT} {REQUIRED_FSTYPE} {REQUIRED_WAIT} verified in "
        f"{os.path.basename(args.boot)}"
        + (f" + {os.path.basename(args.vendor_boot)}" if args.vendor_boot else "")
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
