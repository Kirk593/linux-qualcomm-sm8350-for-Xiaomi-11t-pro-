#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Read-only Qualcomm PMK8350 Gen3 PMIC PON log decoder (SM8350 / lemonadep).

PMK8350 (SPMI SID 0, ``0-00``) uses Qualcomm Gen3 PON, which does not provide
legacy Gen1/Gen2 ``PON_REASON1``/``POFF_REASON1``/``FAULT_REASON1`` registers.
Instead, PMK8350 PBS records a 29-entry (117-byte, 4 B/entry) circular PON/reset
event FIFO in SDAM5 (``sdam@7400``, offsets ``0x46`` push pointer and
``0x4b..0xbf`` FIFO, referenced by DT ``/soc/pmic-pon-log``).

Mainline ``drivers/nvmem/qcom-spmi-sdam.c`` sets ``nvmem->size = 128`` while
indexing registers at ``0x40..0xbf``, so sysfs ``nvmem`` clamps reads at
``0x7f``. This tool performs strictly a narrow 128-byte ``os.pread()`` of
``0x7440..0x74bf`` on ``/sys/kernel/debug/regmap/0-00/registers`` (verified as
``pmic-spmi`` ``0-ffff`` before reading), which reads only those 128 bytes via
the SPMI PMIC Arbiter v5 Observer channel without sweeping debugfs or writing
any hardware register.
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

REGMAP_DIR = Path("/sys/kernel/debug/regmap/0-00")
SDAM5_BASE = 0x7400
SDAM_MEM_START = 0x40
SDAM_MEM_SIZE = 128  # 0x40..0xbf
REGMAP_LINE_LEN = 9  # "XXXX: YY\n" for 16-bit reg, 8-bit val

REG_PUSH_PTR = 0x46
REG_FIFO_DATA_START = 0x4B
REG_FIFO_DATA_END = 0xBF
FIFO_SIZE = REG_FIFO_DATA_END - REG_FIFO_DATA_START + 1  # 117 bytes
FIFO_ENTRY_SIZE = 4
FIFO_MAX_ENTRY_COUNT = FIFO_SIZE // FIFO_ENTRY_SIZE  # 29 entries

STATE_LABELS: dict[int, str] = {
    0x0: "FAULT",
    0x1: "PON",
    0x2: "POFF",
    0x3: "ON",
    0x4: "RESET",
    0x5: "OFF",
    0x6: "FAULT",
    0x7: "WARM_RESET",
}

RESET_TYPE_LABELS: dict[int, str] = {
    0x1: "WARM_RESET",
    0x4: "SHUTDOWN",
    0x7: "HARD_RESET",
}

FAULT_REASON1_BITS = (
    "GP_FAULT0",
    "GP_FAULT1",
    "GP_FAULT2",
    "GP_FAULT3",
    "MBG_FAULT",
    "OVLO",
    "UVLO",
    "AVDD_RB",
)

FAULT_REASON2_BITS = (
    "UNKNOWN(0)",
    "UNKNOWN(1)",
    "UNKNOWN(2)",
    "FAULT_N",
    "FAULT_WATCHDOG",
    "PBS_NACK",
    "RESTART_PON",
    "OVERTEMP_STAGE3",
)

FAULT_REASON3_BITS = (
    "GP_FAULT4",
    "GP_FAULT5",
    "GP_FAULT6",
    "GP_FAULT7",
    "GP_FAULT8",
    "GP_FAULT9",
    "GP_FAULT10",
    "GP_FAULT11",
)

S3_RESET_REASON_BITS = (
    "UNKNOWN(0)",
    "UNKNOWN(1)",
    "UNKNOWN(2)",
    "UNKNOWN(3)",
    "FAULT_N",
    "FAULT_WATCHDOG",
    "PBS_NACK",
    "KPDPWR_AND/OR_RESIN",
)

PON_PBL_STATUS_BITS = (
    "UNKNOWN(0)",
    "UNKNOWN(1)",
    "UNKNOWN(2)",
    "UNKNOWN(3)",
    "UNKNOWN(4)",
    "UNKNOWN(5)",
    "XVDD",
    "DVDD",
)

PON_TRIGGER_MAP: dict[int, str] = {
    0x0084: "PS_HOLD",
    0x0085: "HARD_RESET",
    0x0086: "RESIN_N",
    0x0087: "KPDPWR_N",
    0x0621: "RTC_ALARM",
    0x0640: "SMPL",
    0x18C0: "PMIC_SID1_GPIO5",
    0x31C2: "USB_CHARGER",
}

RESET_TRIGGER_MAP: dict[int, str] = {
    0x0080: "KPDPWR_N_S2",
    0x0081: "RESIN_N_S2",
    0x0082: "KPDPWR_N_AND_RESIN_N_S2",
    0x0083: "PMIC_WATCHDOG_S2",
    0x0084: "PS_HOLD",
    0x0085: "SW_RESET",
    0x0086: "RESIN_N_DEBOUNCE",
    0x0087: "KPDPWR_N_DEBOUNCE",
    0x21E3: "PMIC_SID2_BCL_ALARM",
    0x31F5: "PMIC_SID3_BCL_ALARM",
    0x11D0: "PMIC_SID1_OCP",
    0x21D0: "PMIC_SID2_OCP",
    0x41D0: "PMIC_SID4_OCP",
    0x51D0: "PMIC_SID5_OCP",
}

FAULT_EVENTS = frozenset({0x09, 0x0A, 0x0B, 0x0C, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15})


def _fmt_bits(val: int, names: tuple[str, ...]) -> str:
    if val == 0:
        return "None"
    return ", ".join(names[i] for i in range(8) if val & (1 << i))


def _fmt_trigger(data1: int, data0: int, table: dict[int, str]) -> str:
    code = (data1 << 8) | data0
    label = table.get(code)
    if label:
        return f"{label} (0x{code:04x})"
    return (
        f"SID=0x{data1 >> 4:x}, PID=0x{(code >> 4) & 0xff:02x}, "
        f"IRQ=0x{data0 & 0x7:x} (0x{code:04x})"
    )


def decode_entry(state: int, event: int, data1: int, data0: int) -> tuple[str, str, bool]:
    """Return (state_label, description, is_fault)."""
    data = (data1 << 8) | data0
    st = STATE_LABELS.get(state, f"UNKNOWN(0x{state:02x})")
    is_fault = False

    if event == 0x01:
        desc = f"PON Trigger: {_fmt_trigger(data1, data0, PON_TRIGGER_MAP)}"
    elif event == 0x02:
        desc = f"OTP Copy Complete: last_addr=0x{data:04x}"
    elif event == 0x03:
        desc = f"Trim Complete: {data} bytes"
    elif event == 0x04:
        desc = "XVLO Check Complete"
    elif event == 0x05:
        desc = f"PMICs Detected: SID Mask=0x{data:04x}"
    elif event == 0x06:
        desc = f"Reset Trigger: {_fmt_trigger(data1, data0, RESET_TRIGGER_MAP)}"
    elif event == 0x07:
        desc = f"Reset Type: {RESET_TYPE_LABELS.get(data0, f'UNKNOWN({data0})')}"
    elif event == 0x08:
        desc = f"Warm Reset Count: {data}"
    elif event == 0x09:
        is_fault = bool(data0 or data1)
        desc = (
            f"FAULT_REASON1={_fmt_bits(data0, FAULT_REASON1_BITS)}; "
            f"FAULT_REASON2={_fmt_bits(data1, FAULT_REASON2_BITS)}"
        )
    elif event == 0x0A:
        is_fault = bool(data0)
        desc = f"FAULT_REASON3={_fmt_bits(data0, FAULT_REASON3_BITS)}"
    elif event == 0x0B:
        is_fault = True
        desc = f"PBS PC at Fault: 0x{data:04x}"
    elif event == 0x0C:
        is_fault = bool(data0 or data1)
        desc = (
            f"Fundamental Reset: PON_PBL_STATUS={_fmt_bits(data1, PON_PBL_STATUS_BITS)}; "
            f"S3_RESET_REASON={_fmt_bits(data0, S3_RESET_REASON_BITS)}"
        )
    elif event == 0x0D:
        desc = "Begin PON Sequence"
    elif event == 0x0E:
        desc = "PON Successful"
    elif event == 0x0F:
        desc = f"Waiting on PS_HOLD (0x{data:04x})"
    elif 0x10 <= event <= 0x14:
        sid = event - 0x10 + 1
        is_fault = bool(data0 or data1)
        desc = (
            f"PMIC SID{sid} FAULT_REASON1={_fmt_bits(data0, FAULT_REASON1_BITS)}; "
            f"FAULT_REASON2={_fmt_bits(data1, FAULT_REASON2_BITS)}"
        )
    elif event == 0x15:
        is_fault = bool(data)
        desc = f"VREG Check: {'VREG_FAULT detected' if data else 'No VREG_FAULT detected'} (0x{data:04x})"
    else:
        desc = f"Unknown Event (0x{event:02x}): data=0x{data:04x}"

    return st, desc, is_fault


def read_sdam5_narrow(regmap_dir: Path = REGMAP_DIR) -> dict[int, int]:
    """Read strictly SDAM5 0x7440..0x74bf (128 bytes) via narrow regmap pread."""
    name = (regmap_dir / "name").read_text(encoding="ascii").strip()
    reg_range = (regmap_dir / "range").read_text(encoding="ascii").strip()
    if name != "pmic-spmi" or reg_range != "0-ffff":
        raise RuntimeError(
            f"Unexpected regmap metadata at {regmap_dir}: name={name!r}, range={reg_range!r}"
        )

    start_addr = SDAM5_BASE + SDAM_MEM_START
    end_addr = start_addr + SDAM_MEM_SIZE - 1
    fd = os.open(regmap_dir / "registers", os.O_RDONLY)
    try:
        raw = os.pread(
            fd,
            REGMAP_LINE_LEN * SDAM_MEM_SIZE,
            REGMAP_LINE_LEN * start_addr,
        ).decode("ascii")
    finally:
        os.close(fd)

    lines = raw.strip().splitlines()
    if len(lines) != SDAM_MEM_SIZE:
        raise RuntimeError(f"Expected {SDAM_MEM_SIZE} regmap lines, got {len(lines)}")

    mem: dict[int, int] = {}
    for idx, line in enumerate(lines):
        addr_s, val_s = line.split(": ")
        addr = int(addr_s, 16)
        expected = start_addr + idx
        if addr != expected:
            raise RuntimeError(f"Regmap address mismatch: expected 0x{expected:04x}, got 0x{addr:04x}")
        if "X" in val_s:
            raise RuntimeError(f"Unreadable SPMI register at 0x{addr:04x}: {val_s}")
        mem[addr - SDAM5_BASE] = int(val_s, 16)

    if (SDAM5_BASE + max(mem)) != end_addr:
        raise RuntimeError("Incomplete SDAM5 read")
    return mem


def extract_fifo(mem: dict[int, int]) -> tuple[int, list[tuple[int, tuple[int, int, int, int]]]]:
    """Return (push_ptr, chronological list of (offset, (state, event, data1, data0)))."""
    addr_end = mem[REG_PUSH_PTR]
    if not (REG_FIFO_DATA_START <= addr_end <= REG_FIFO_DATA_END):
        raise RuntimeError(f"Invalid SDAM5 REG_PUSH_PTR 0x{addr_end:02x}")

    addr_start = addr_end - FIFO_MAX_ENTRY_COUNT * FIFO_ENTRY_SIZE
    if addr_start < REG_FIFO_DATA_START:
        addr_start += FIFO_SIZE

    entries: list[tuple[int, tuple[int, int, int, int]]] = []
    for i in range(FIFO_MAX_ENTRY_COUNT):
        addr = addr_start + i * FIFO_ENTRY_SIZE
        if addr > REG_FIFO_DATA_END:
            addr -= FIFO_SIZE
        raw_entry: list[int] = []
        for k in range(FIFO_ENTRY_SIZE):
            a = addr + k
            if a > REG_FIFO_DATA_END:
                a -= FIFO_SIZE
            raw_entry.append(mem[a])
        t = (raw_entry[0], raw_entry[1], raw_entry[2], raw_entry[3])
        if t == (0, 0, 0, 0):
            continue
        entries.append((addr, t))
    return addr_end, entries


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Read and decode PMK8350 Gen3 PMIC PON log from SDAM5 (0x7440..0x74bf)."
    )
    parser.add_argument(
        "--regmap-dir",
        type=Path,
        default=REGMAP_DIR,
        help="Path to PMK8350 SPMI regmap debugfs dir (default: %(default)s)",
    )
    parser.add_argument(
        "--raw",
        action="store_true",
        help="Also print raw SDAM5 bytes 0x40..0xbf.",
    )
    args = parser.parse_args()

    mem = read_sdam5_narrow(args.regmap_dir)
    if args.raw:
        print("SDAM5 (0x7400) raw bytes 0x40..0xbf:")
        for base in range(SDAM_MEM_START, SDAM_MEM_START + SDAM_MEM_SIZE, 16):
            hex_row = " ".join(f"{mem[base + i]:02x}" for i in range(16))
            print(f"  0x{SDAM5_BASE + base:04x} (off 0x{base:02x}): {hex_row}")

    push_ptr, entries = extract_fifo(mem)
    print(
        f"PMK8350 SDAM5 (0x7400) PON log: id=0x{mem[0x40]:02x} ver=0x{mem[0x41]:02x} "
        f"size={mem[0x44] * 32}B push_ptr=0x{push_ptr:02x} entries={len(entries)}"
    )
    fault_count = 0
    for idx, (addr, (state, event, data1, data0)) in enumerate(entries):
        st, desc, is_fault = decode_entry(state, event, data1, data0)
        if is_fault:
            fault_count += 1
        marker = " [FAULT]" if is_fault else ""
        print(
            f"  [{idx:2d}] @0x{addr:02x}: {state:02x} {event:02x} {data1:02x} {data0:02x} "
            f"| State={st:10s} | {desc}{marker}"
        )
    print(f"Summary: {len(entries)} FIFO entries decoded, {fault_count} fault entries.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
