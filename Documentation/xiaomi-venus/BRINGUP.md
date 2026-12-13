# Hardware Bring-Up Plan — Xiaomi Mi 11 (`M2011K2G`, `venus`, `SM8350`)

Parent tracker: [#53](https://github.com/omnipha/linux-qualcomm-sm8350/issues/53) · Baseline: [#51](https://github.com/omnipha/linux-qualcomm-sm8350/issues/51) (`7.3.8-gd53cfe8a396f`, commit `d53cfe8a3`, merged at `d903ab19c`, `2026-12-13`) · Status table: [STATUS.md](STATUS.md)

Every hardware area below is tracked in its own `device:venus` follow-up issue in dependency order. Results land in [`STATUS.md`](STATUS.md) and [`status-details.md`](status-details.md) **only after measurement on `M2011K2G`** (kernel version, commit, date); OnePlus 9 Pro (`lemonadep`) measurements never transfer automatically.

## Dependency-Ordered Bring-Up Sequence

| Order | Issue | Area | Primary `venus` Hardware / Baseline Note | Depends On |
|---|---|---|---|---|
| 1/14 | [#61](https://github.com/omnipha/linux-qualcomm-sm8350/issues/61) | UFS storage and crypto | `ufshc@1d84000` (6 LUNs already enumerating), ICE (`0x1d88000`), `qcrypto@1de0000`, `QSEECOM` | `#51` (`d903ab19c`) |
| 2/14 | [#62](https://github.com/omnipha/linux-qualcomm-sm8350/issues/62) | Thermal and cpufreq | `tsens@c222000`/`c223000`, `qcom,cpufreq-hw`, fix `cpufreq-cpu4/7` trip bind `-22`, `0-05` SPMI `-5` & `gpio-regulator` defers | `#61` |
| 3/14 | [#63](https://github.com/omnipha/linux-qualcomm-sm8350/issues/63) | Battery and charger | `pmk8350_vadc`, `qcom,pmic-glink` (`charger_pd` / `BQ_FUEL_GAUGE` via ADSP, unlike `lemonadep` I2C `bq28z610`), `idt9412` wireless | `#62`, ADSP FW |
| 4/14 | [#64](https://github.com/omnipha/linux-qualcomm-sm8350/issues/64) | Display panel & backlight | Native `msm` DRM (`mdss@ae00000`, `dsi0@ae94000`) + `k2_38_08_0a` `1440×3200` 120 Hz DSC panel + inverted DBV backlight | `#63` |
| 5/14 | [#65](https://github.com/omnipha/linux-qualcomm-sm8350/issues/65) | Touch | STMicroelectronics FTS v5.21 over **SPI** (`spi@a8c000`, `fts@0`, IRQ GPIO 23, reset GPIO 22) | `#64` |
| 6/14 | [#66](https://github.com/omnipha/linux-qualcomm-sm8350/issues/66) | GPU (Adreno 660) | `kgsl-3d0@3d00000` / `msm` Adreno 660 + GMU (`3d69000`) + `pil_gpu_mem@8e71a000`, `freedreno` GLES/Vulkan | `#64` |
| 7/14 | [#67](https://github.com/omnipha/linux-qualcomm-sm8350/issues/67) | Full USB and Type-C | `ssphy@88e8000` (USB 3.x), DRD/host switch, `pmic_glink` UCSI/altmode, `fsa4480@42` (`i2c@a94000`); preserve gadget SSH | `#63` |
| 8/14 | [#68](https://github.com/omnipha/linux-qualcomm-sm8350/issues/68) | WLAN and Bluetooth | Qualcomm WCN6855 / QCA6490 on `pcie0@1c00000` (`ath11k_pci`) and UART (`btqca`) | `#67`, FW (`#52`) |
| 9/14 | [#69](https://github.com/omnipha/linux-qualcomm-sm8350/issues/69) | Audio | `adsp`, Bolero/SoundWire, `wcd938x`, **dual `cs35l41`** (`0x40`/`0x42` on `i2c@a80000`), `fsa4480` Type-C audio | `#63`, `#67` |
| 10/14 | [#70](https://github.com/omnipha/linux-qualcomm-sm8350/issues/70) | Sensors, FP, haptics, IR | SLPI (`ssc@5c00000`, ultrasonic prox), `aw8697@5A` (`i2c@998000`), `goodix_fp`, `ir-spi@0` (`spi@984000`) | `#69` |
| 11/14 | [#71](https://github.com/omnipha/linux-qualcomm-sm8350/issues/71) | Cameras | `camcc@ad00000`, `cci0`/`cci1`, `csiphy0..5`, `pm8008i`/`pm8008j` (`i2c@a94000`), 4 sensors, VCM/OIS, `pm8350c` flash | `#66`, `#70` |
| 12/14 | [#72](https://github.com/omnipha/linux-qualcomm-sm8350/issues/72) | Modem / WWAN | `mpss` (`pil_modem_mem@8f000000`), `qcom,ipa@1e00000`, `rmnet_ipa0`, QRTR/QMI DMS/NAS | `#70`, FW (`#52`) |
| 13/14 | [#73](https://github.com/omnipha/linux-qualcomm-sm8350/issues/73) | GPS / GNSS | QMI LOC / QRTR GNSS session over MPSS | `#72` |
| 14/14 | [#74](https://github.com/omnipha/linux-qualcomm-sm8350/issues/74) | NFC | NXP SN100-class `sn-nci@28` on `i2c@884000` (`IRQ` 87, `VEN` 62, `FWDL` 86, `CLK_REQ` 63) | `#72`, `#73` |

Parallel rootfs milestone: [#52](https://github.com/omnipha/linux-qualcomm-sm8350/issues/52) (persistent Debian rootfs on `userdata` with `deck`, `keel`, `rudder`, and device firmware staging for ADSP/SLPI/MPSS/GPU/WLAN).

## Key `venus` Differences vs `lemonadep`

- **Display panel:** `venus` uses a `1440×3200` 120 Hz DSC command-mode AMOLED (`38_08_0a`, inverted DBV brightness) without a Pixelworks Iris co-processor.
- **Touchscreen:** `venus` uses an **SPI** STMicroelectronics FTS v5.21 controller (`spi@a8c000`), not I2C Synaptics `s3908`.
- **Speakers:** `venus` uses **dual Cirrus Logic `cs35l41`** smart amps (`0x40`/`0x42` on `i2c@a80000`), not `tfa9874`.
- **Battery / fuel gauge:** `venus` stock routes `BQ_FUEL_GAUGE` through ADSP `charger_pd` (`qcom,pmic-glink`) and supports wireless charging (`idt9412`); verify `qcom_battmgr` behavior on `venus` instead of assuming the `lemonadep` `411b3e933` quirk applies.
- **IR blaster:** `venus` has `ir-spi@0` on `spi@984000`; `hall_key` is disabled in stock DT.

## Binding Rules Per Follow-Up Issue

1. Work **one issue at a time**, keeping the `600 s` watchdog / `nvmem-reboot-mode` fastboot return path verified before every flash.
2. Never relock the bootloader, write slot `_a`, or write calibration/firmware partitions (`persist`, `persistbak`, `modemst1/2`, `fsg`, `fsc`, `devinfo`, `xbl*`, `abl*`, `tz*`, `hyp*`, `aop*`, `dsp*`, `modem*`, `bluetooth*`). Only flash `boot_b`, `vendor_boot_b`, `dtbo_b`, `vbmeta_b`, or `userdata`.
3. Keep all board wiring in [`arch/arm64/boot/dts/qcom/sm8350-xiaomi-venus.dts`](../../arch/arm64/boot/dts/qcom/sm8350-xiaomi-venus.dts) (and [`tools/venus_hybrid_dtb.py`](../../tools/venus_hybrid_dtb.py) while hybrid DTB handoff is required), never in `sm8350.dtsi`.
4. Never commit stock blobs, partition dumps, private `live.dts` excerpts, serials, IMEIs, MACs, IPs, or Wi-Fi credentials.
