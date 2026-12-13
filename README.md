<div align="center">

# 🐧 Linux for Snapdragon 888 (SM8350)

**Mainline Linux on Qualcomm SM8350. Developed on the phone, for the phone.**

![Kernel](https://img.shields.io/badge/Linux-7.3.8-FCC624?logo=linux&logoColor=black)
![SoC](https://img.shields.io/badge/SoC-Snapdragon%20888-3253DC?logo=qualcomm&logoColor=white)
![Arch](https://img.shields.io/badge/arch-arm64-0091BD?logo=arm&logoColor=white)
![Status](https://img.shields.io/badge/status-experimental-orange)
![Dev](https://img.shields.io/badge/developed%20on-the%20phone-brightgreen)

[📱 Devices](#-devices) · [🧭 What this is](#-what-this-is) · [🤖 On the phone](#-developed-on-the-phone) · [🚀 Try it](#-try-it) · [🤝 Join in](#-join-in)

</div>

---

## 🧭 What this is

A kernel tree that boots real Linux on Snapdragon 888 phones: **Linux 7.3.8 with SM8350 device support**, one device tree per phone. Upstream Linux already carries the SM8350 platform and a few boards (HDK, MTP, Sony Xperia 1 III and 5 III, Surface Duo 2). The OnePlus 9 Pro is not upstream; this tree adds it and the drivers it needs.

The kernel does not lock you into an operating system. **We run Debian on the phones**, with our own interface: [deck](https://github.com/omnipha/deck) (shell), [keel](https://github.com/omnipha/keel) (Wayland compositor) and [rudder](https://github.com/omnipha/rudder) (on-screen keyboard). That is our choice, not a requirement. Boot whatever you like on top of this kernel.

- 🧬 **One kernel per SoC.** SM8350 code lives once in the shared tree. Each phone adds its own device tree and wiring, so most work carries over.
- 🔬 **Honest status.** Every result names the phone, the kernel build and the evidence. Nothing is claimed that was not measured.
- 📦 **Source, not an installer.** You get a buildable kernel and the notes to run it. There is no one-click image yet.

The base is vanilla Linux `v7.3.8` from kernel.org, imported without upstream history and developed forward from here.

## 📱 Devices

| | Device | Model | SoC | Codename | Status |
|---|---|---|---|---|---|
| 🟢 | **OnePlus 9 Pro 5G** | LE2123 | Snapdragon 888 | `lemonadep` | [OnePlus 9 Pro status](Documentation/oneplus-lemonadep/STATUS.md) |
| 🟡 | Sony Xperia 1 III | XQ-BC52 / XQ-BC62 | Snapdragon 888 | `sagami-pdx214` | Upstream device tree; not measured by Omnipha |
| 🟡 | Sony Xperia 5 III | XQ-BQ52 / XQ-BQ62 | Snapdragon 888 | `sagami-pdx215` | Upstream device tree; not measured by Omnipha |
| 🟡 | Xiaomi Mi 11 | M2011K2G | Snapdragon 888 | `venus` | [Mi 11 status](Documentation/xiaomi-venus/STATUS.md) |
| ⚪ | OnePlus 9 | LE2113 / LE2115 | Snapdragon 888 | `lemonade` | Planned |

Another phone on the same SoC mostly needs a device tree, not a new kernel. Own an SM8350 phone? [Open an issue](https://github.com/omnipha/linux-qualcomm-sm8350/issues) and help us test.

## 🤖 Developed on the phone

This tree is **developed directly on the phones**. Coding agents run on the OnePlus 9 Pro with Debian on its UFS, build the kernel there and boot it. The phone is dev machine, test bench and target at once. Humans and agents work on it together.

- 🔁 Edit, build, flash, measure, all against the real device
- 🛟 A broken boot returns to fastboot on its own: kernel panic, watchdog expiry or a hung init
- 📝 Findings go into issues and the status page as they happen
- ♻️ The phone updates its own kernel with an on-device OTA helper

## 🚀 Try it

```sh
git clone https://github.com/omnipha/linux-qualcomm-sm8350.git
cd linux-qualcomm-sm8350
./build-lemonadep.sh
```

The script builds the kernel, modules and device tree from `omnipha_sm8350_defconfig` and packs Android `boot.img` and `vendor_boot.img` plus checksums. Details and flags: [Build guide](Documentation/oneplus-lemonadep/BUILD.md). Debian root filesystem on UFS and the deck, keel and rudder session: [Rootfs guide](Documentation/oneplus-lemonadep/ROOTFS.md).

> ⚠️ **Not an installer.** Flashing boot partitions can brick the phone or erase data. Unlock the bootloader only if you accept that, back up calibration and modem partitions first, and keep a way back to fastboot and stock.

## 🤝 Join in

The fastest way to help is to use the thing. Install this kernel on your phone, install a coding agent on the phone and clone this repo onto it. When something is missing, fix it right there on the device and send it back. The next person gets it for free.

- 🐛 [Open issues](https://github.com/omnipha/linux-qualcomm-sm8350/issues)
- 📋 Report results with exact model, kernel build, config and logs. Strip serials, IMEIs, MACs, IPs and credentials.
- 🔀 Contributions welcome: [organization contribution guide](https://github.com/omnipha/.github/blob/main/CONTRIBUTING.md).

## 📚 Docs

- [OnePlus 9 Pro status](Documentation/oneplus-lemonadep/STATUS.md) and [full measurements](Documentation/oneplus-lemonadep/status-details.md)
- [Build guide](Documentation/oneplus-lemonadep/BUILD.md)
- [Debian rootfs and OTA updates](Documentation/oneplus-lemonadep/ROOTFS.md)
- [General Linux kernel README](README)

## 🙏 Credits and license

Built on Linux from [kernel.org](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git) and the SM8350 platform work in upstream Linux. Sister trees: [linux-qualcomm-sm8450](https://github.com/omnipha/linux-qualcomm-sm8450) and [linux-qualcomm-sm8250](https://github.com/omnipha/linux-qualcomm-sm8250). Authorship, SPDX identifiers and license terms are retained.

Kernel licensing: [COPYING](COPYING).
