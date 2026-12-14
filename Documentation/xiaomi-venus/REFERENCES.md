# Prior art for venus and SM8350 — read before building something new

Checked 2026-12-14. There is no public mainline port and no upstream DTS for `venus` (Xiaomi Mi 11). `sm8350-xiaomi-venus.dts` in this tree is our own work. These are the closest external sources.

| Source | What it is | Use it for | Limits |
|---|---|---|---|
| [kirayamato2311-gif/mi11pro-native-linux](https://github.com/kirayamato2311-gif/mi11pro-native-linux) | Native UEFI/Linux port for Mi 11 Pro (`mars`, SM8350): Linux 6.7-rc3, Ubuntu 24.04, USB network gadget, 1440x3200 DSI/DSC console | Device trees in `kernel/devicetree/`, panel driver, USB role-switch workaround, charge-limit helpers | Research snapshot without installer. Written for `mars`, not `venus`: check every address against our stock evidence |
| Xilin Wu, "Add initial support for Xiaomi Mi 11 Ultra" (Aug 2023), [cover letter](https://lkml.rescloud.iu.edu/2308.0/06801.html) | Three patches: `sm8350-xiaomi-star.dts` (1251 lines), dt-binding, UCSI for SM8350 in `pmic_glink.c` | UFS, USB, regulator and button wiring of a Xiaomi SM8350 phone | Never merged upstream. `star` is the Mi 11 Ultra, not `venus` |
| [gitlab.com/sm8350-mainline/linux](https://gitlab.com/sm8350-mainline/linux) | The SM8350 fork postmarketOS used (archived there as unmaintained) | Cross-check SoC-level fixes against our `sm8350.dtsi` | Has lemonade, lemonadep and Sony boards, no Xiaomi |
| [Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) | UEFI ports for ARM64 phones, includes `Platforms/Xiaomi/venusPkg` | Only if a UEFI boot path is ever wanted | Different boot chain, no Linux kernel content |
| [LineageOS/android_kernel_xiaomi_sm8350](https://github.com/LineageOS/android_kernel_xiaomi_sm8350) | Downstream Android kernel for this platform | Driver behaviour reference only | Downstream APIs, not mainline |

Stock evidence stays private on the build host: live device tree and partition backups in `phone-second-life`, stock drivers in `Xiaomi_Kernel_OpenSource` branch `venus-r-oss` (no device tree inside). See `AGENTS.md`.
