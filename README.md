<div align="center">

# 🐧 Linux for Xiaomi 11T Pro (`vili`)

**Mainline Linux 7.3.8 on Qualcomm SM8350 (Snapdragon 888). Forked from [omnipha/linux-qualcomm-sm8350](https://github.com/omnipha/linux-qualcomm-sm8350).**

![Kernel](https://img.shields.io/badge/Linux-7.3.8-FCC624?logo=linux&logoColor=black)
![SoC](https://img.shields.io/badge/SoC-Snapdragon%20888-3253DC?logo=qualcomm&logoColor=white)
![Device](https://img.shields.io/badge/device-Xiaomi%2011T%20Pro%20(vili)-FF6900?logo=xiaomi&logoColor=white)
![Arch](https://img.shields.io/badge/arch-arm64-0091BD?logo=arm&logoColor=white)
![Status](https://img.shields.io/badge/status-WIP%20%2F%20experimental-orange)

[📱 Device](#-device) · [🧭 What this is](#-what-this-is) · [🚀 Build](#-build) · [📚 Docs](#-docs) · [🙏 Credits](#-credits-and-license)

</div>

---

## 🧭 What this is

This is a **fork of [omnipha/linux-qualcomm-sm8350](https://github.com/omnipha/linux-qualcomm-sm8350)** dedicated to porting mainline **Linux 7.3.8** to the **Xiaomi 11T Pro (`vili`)**.

It builds on Omnipha's SM8350 kernel tree to add the **`vili` device tree**, panel/input/power wiring, and device-specific drivers.

- 🔬 **Honest status.** Every working or broken feature is documented as it is measured on real hardware.
- 📦 **Source, not an installer.** You get a buildable kernel and notes to run it—there is no one-click image yet.

The base is vanilla Linux `v7.3.8` from kernel.org via Omnipha's SM8350 tree.

## 📱 Device

| | Device | Model | SoC | Codename | Status |
|---|---|---|---|---|---|
| 🟡 | **Xiaomi 11T Pro** | 2107113SG / 2107113SI / 2107113SR | Snapdragon 888 (SM8350) | `vili` | [Status](Documentation/xiaomi-vili/STATUS.md) |

## 🚀 Build

```sh
git clone [https://github.com/YOUR_USERNAME/YOUR_REPO.git](https://github.com/YOUR_USERNAME/YOUR_REPO.git)
cd YOUR_REPO
./build-vili.sh
```

The script builds the kernel, modules, and `vili` device tree and packs Android `boot.img` / `vendor_boot.img` (update the script name/flags to match your setup).

> ⚠️ **Not an installer.** Flashing boot partitions can brick the phone or erase data. Unlock the bootloader only if you accept that, back up calibration and modem partitions (`persist`, `modem`, `efs`, etc.) first, and keep a way back to fastboot and stock MIUI/HyperOS.

## 📚 Docs

- [Xiaomi 11T Pro (`vili`) status](Documentation/xiaomi-vili/STATUS.md)
- [Build guide (upstream reference)](Documentation/oneplus-lemonadep/BUILD.md)
- [Rootfs guide (upstream reference)](Documentation/oneplus-lemonadep/ROOTFS.md)
- [General Linux kernel README](README)

## 🙏 Credits and license

- **Upstream fork:** Built on **[omnipha/linux-qualcomm-sm8350](https://github.com/omnipha/linux-qualcomm-sm8350)** by **[Omnipha](https://github.com/omnipha)** and contributors—huge thanks for the Linux 7.3.8 SM8350 kernel base, build scripts, and documentation.
- **Omnipha ecosystem:** [deck](https://github.com/omnipha/deck) (shell), [keel](https://github.com/omnipha/keel) (Wayland compositor), and [rudder](https://github.com/omnipha/rudder) (on-screen keyboard).
- **Sister trees:** [linux-qualcomm-sm8450](https://github.com/omnipha/linux-qualcomm-sm8450) and [linux-qualcomm-sm8250](https://github.com/omnipha/linux-qualcomm-sm8250).
- **Linux kernel:** Built on Linux from [kernel.org](https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git) and the SM8350 platform work in upstream Linux.

All original authorship, SPDX identifiers, and license terms are retained.  
Kernel licensing: [COPYING](COPYING).
