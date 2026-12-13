<div align="center">

# 📱 Xiaomi Mi 11 · `venus`

![Model](https://img.shields.io/badge/model-M2011K2G-FF6900)
![SoC](https://img.shields.io/badge/SoC-Snapdragon%20888%20(SM8350)-325EA8)
![State](https://img.shields.io/badge/state-bootloader%20unlocked-yellow)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🔬 OnePlus 9 Pro status](../oneplus-lemonadep/STATUS.md)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

The unit is in hand and the bootloader is unlocked. No mainline Linux has been built or booted for this phone yet, so every row is ⚪. OnePlus 9 Pro results do not apply here.

## 🧱 Core

| | Area | State | Open |
|---|---|---|---|
| ⚪ | Boot, storage | Not measured | First boot |
| ⚪ | Thermal, cpufreq | Not measured | |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ⚪ | Display | Not measured | |
| ⚪ | Touch | Not measured | |
| ⚪ | GPU | Not measured | |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ⚪ | Wi-Fi, Bluetooth | Not measured | |
| ⚪ | USB | Not measured | |
| ⚪ | Modem, GPS, NFC | Not measured | |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| ⚪ | Audio | Not measured | |
| ⚪ | Cameras | Not measured | |
| ⚪ | Sensors, fingerprint | Not measured | |
| ⚪ | Battery, charger | Not measured | |

## 🔗 Evidence

[Open issues](https://github.com/omnipha/linux-qualcomm-sm8350/issues)

Stock facts, measured 2026-12-13 after the unlock: Android 12, MIUI 13 `V13.0.8.0.SKBEUXM`, kernel `5.4.147-qgki`, A/B slots, active slot `_b`, display 1440×3200, bootloader unlocked (`fastboot getvar unlocked` = `yes`). Stock live device tree and 57 verified partition dumps are archived privately on the build host. A minimal baseline `sm8350-xiaomi-venus.dts` and [`build-venus.sh`](../../build-venus.sh) exist in-tree, pending stock `live.dts` wiring and `boot_b`/`vendor_boot_b` header verification; no mainline image has been booted yet. Issues: [#50](https://github.com/omnipha/linux-qualcomm-sm8350/issues/50) build, [#51](https://github.com/omnipha/linux-qualcomm-sm8350/issues/51) first boot, [#52](https://github.com/omnipha/linux-qualcomm-sm8350/issues/52) rootfs, [#53](https://github.com/omnipha/linux-qualcomm-sm8350/issues/53) bring-up order.
