<div align="center">

# 📱 OnePlus 9 Pro 5G · `lemonadep`

![Model](https://img.shields.io/badge/model-LE2123-EB001B)
![SoC](https://img.shields.io/badge/SoC-Snapdragon%20888%20(SM8350)-325EA8)
![State](https://img.shields.io/badge/state-mostly%20working-brightgreen)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🔬 Full measurements](status-details.md) · [🛠️ Build](BUILD.md) · [💿 Debian rootfs](ROOTFS.md)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

Measured on one unit, kernel `7.3.8-g699c33af851f` and later. Results do not transfer to other units or models.

## 🧱 Core

| | Area | State | Open |
|---|---|---|---|
| ✅ | Boot, storage | Boots from flashed `boot` + `vendor_boot`, UFS with 6 LUNs | |
| ✅ | Fastboot return | Automatic: panic, watchdog, broken boot | Hardware watchdog not exposed |
| ✅ | Thermal, cpufreq | 29 thermal sensors, 3 cpufreq policies | Sustained load |
| 🟡 | Stability | One unplanned reset under investigation | Root cause |
| ✅ | Persistent rootfs | Debian ext4 on UFS, survives reboot | |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | 1080×2412 @ 120 Hz, native `msm` DRM, backlight | |
| ✅ | Touch | Synaptics TCM probe, touch bound in keel | Finger tap on device |
| ✅ | GPU | Adreno 660, freedreno GLES 3.2 | |
| ✅ | Haptics | Force-feedback rumble | |
| ✅ | Keys | Power, volume up/down registered | Physical press |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | WCN6855, dual-band scan, 5 GHz Wi-Fi 6, DHCP | |
| ✅ | Bluetooth | `hci0` up, discovery scan | Pairing, audio |
| ✅ | USB | DWC3, gadget and host, Type-C/UCSI PD 3.0 | 5 Gbps on USB 2 cable only |
| 🟡 | Modem | MPSS running, QMI DMS/NAS, `rmnet_ipa0` up | No SIM / data call |
| 🟡 | GPS | QMI LOC, 1 Hz NMEA indoors | Outdoor fix |
| ✅ | NFC | `nfc0` up, NCI commands answered | Physical tag test |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| ✅ | Audio | Speaker and headphone playback, dual-mic capture | Headset plug-in |
| ✅ | Cameras | All 5 cameras raw capture, 3 VCM actuators | OIS |
| ✅ | Sensors | Accel, gyro, ALS, proximity, magnetometer streaming | |
| ✅ | Fingerprint | Goodix G3S over QSEECOM TEE, capture command | Physical finger |
| 🟡 | Hall sensors | IST8801 readings and threshold IRQs | Physical slider |
| ✅ | Battery, charger | Fuel gauge, USB/wireless charger supplies | |

## 🔗 Evidence

[Full measurements](status-details.md) · [Build](BUILD.md) · [Debian rootfs](ROOTFS.md) · [Open issues](https://github.com/omnipha/linux-qualcomm-sm8350/issues)

Firmware comes from the device's own partitions and the Linux firmware archive. Not an installer: flashing can brick the phone or erase data.
