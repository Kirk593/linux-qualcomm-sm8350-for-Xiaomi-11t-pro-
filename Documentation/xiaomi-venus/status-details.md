# Detailed Hardware Measurements — Xiaomi Mi 11 (`M2011K2G`, `venus`)

Device under test: Xiaomi Mi 11 (`M2011K2G`, EEA/Global `venus_eea`), SoC `SM8350` (`lahaina`), unlocked bootloader (`verifiedbootstate=orange`), attached to `VMWARE006`. Stock firmware: MIUI 13 `V13.0.8.0.SKBEUXM` (`5.4.147-qgki`), A/B slots (`current-slot: b`, slot `_a` left untouched on stock).

## Recovery Baseline & Host Verification (`2026-12-13`, Issue `#51`)

Before any partition write on slot `_b`, host SHA-256 sums were verified on the TWRP read-only stock partition backups (`~/phone-second-life-data/mb015/backups/2026-12-13-twrp-readonly/parts/`) and TWRP RAM-boot image:

- `boot_b.img` (`201,326,592` B): `0cd323d2f59606f92667b5535b1cc624154413fe26074b0be1d596a06edba34f` (`OK`)
- `vendor_boot_b.img` (`100,663,296` B): `e37e4ebef1ab0ed6cf0c35e168bbdee1f2141a68403f0903ce7618c6f0de5a1b` (`OK`)
- `twrp-3.7.0_11-0-venus.img` (`201,326,592` B): `2d2d25a181b0902ede372c97656d0e84319e8103c502f7bd7537caa979cbafdb` (`OK`)
- Proven RAM-boot fallback: `fastboot boot twrp-3.7.0_11-0-venus.img` (recorded `2026-12-13`), plus hardware fastboot keys (device off, hold **Volume Down + Power** -> `18d1:d00d`).
- Untouched fallback slot: slot `_a` (`boot_a`, `vendor_boot_a`, `dtbo_a`) was never written.

## Mainline Boot Attempts (`7.3.8-gd53cfe8a396f`, `2026-12-13`)

Base kernel build from `d53cfe8a3` (`./build-venus.sh --no-modules`):
- `Image` (`7b7c9c28ca047a5a91e8118022febfc3b37cb593c08cba46112fa35dfada620a`)
- `initramfs.cpio.lz4` (`f82deaff63844cb42b47ec731dc5a2abffeda58e4b26eb1fb20a0307c35b9775`, root SSH authorized key + Dropbear + BusyBox + `sudo` + `600 s` `venus_watchdog`)

| Attempt | Method | `boot.img` SHA-256 | `vendor_boot.img` SHA-256 | Host USB & timing | Outcome |
|---|---|---|---|---|---|
| #1 | `fastboot boot` RAM-only (`header_version=2`) | `2489f8fa7b308ea310d555581f814b4637c4add5706308aba22fe424485daac0` (`22,544 KB`) | — | `Bus 003 Device 094: ID 18d1:d00d`; `Sending OKAY [0.776s]`, `Booting OKAY [0.251s]`; `devnum: 94` stayed `18d1:d00d` | Ignored/rejected by Xiaomi SM8350 v3 ABL |
| #2 | Flash standalone v3 `boot_b` + `vendor_boot_b` | `fc3e9242839c031775cf93c62b064772829e8dcce034c7a2457224469d705be1` (`22,456 KB`) | `2dab7f594dc57bebeccc37856791fff9bb3f66fe3b3a5ef9df034104910f5012` (`96 KB`) | `fastboot reboot`: USB disconnected `t=1..5 s`, re-enumerated `18d1:d00d` (`devnum: 95`) at `t=6 s` | Rejected by ABL (`vendor_boot_b` missing `AVB0`/`AVBf` and `dtbo_b[31]` targets) |
| #3 | Flash `boot_b` + in-place raw mainline `dtb#0` (`--inplace-vendor-boot`) | `fc3e9242839c031775cf93c62b064772829e8dcce034c7a2457224469d705be1` | `ee493772997bdda01b499a388ef573d597ab29ace306f4adb774758794761994` (`100,663,296` B) | `fastboot reboot`: USB disconnected `t=1..5 s`, re-enumerated `18d1:d00d` (`devnum: 96`) at `t=6 s` | Rejected by ABL (`dtbo_b[31]` phandle fixups require stock `dtb#0` `/__symbols__`) |
| #4 | Flash `boot_b` + hybrid `dtb#0` (`tools/venus_hybrid_dtb.py` / `--hybrid-dtb`, `455,092 -> 476,052` B inside stock `vendor_boot_b`) | `fc3e9242839c031775cf93c62b064772829e8dcce034c7a2457224469d705be1` | `9bbdbc6e374c2d9b6871b5b85bd5a0205bc8503f6d9d4f84c87b0d7a0b1d89a5` (`100,663,296` B) | `fastboot reboot`: `t=1..7 s` none -> `t=8 s` `Bus 003 Device 097: ID 1d6b:0104` (`/dev/ttyACM0` + `enx020000835002`) | **Booted mainline Linux `7.3.8-gd53cfe8a396f`**; SSH, `sudo`, `ttyGS0`, panel log, UFS, and `601.25 s` watchdog return verified |

## Attempt #4 Verified Evidence (`7.3.8-gd53cfe8a396f`, `2026-12-13`)

- **USB composite gadget enumeration:** Host enumerated `1d6b:0104 Linux Foundation Multifunction Composite Gadget` (`Product: Xiaomi Mi 11 (SM8350)`, `Manufacturer: Omnipha`, `SerialNumber: venus-0001`) at `t=8 s` (`[944054.962726]`):
  - `rndis_host` interface `enx020000835002` (`HOST MAC 02:00:00:83:50:02`, device `02:00:00:83:50:01`, `172.16.42.2/24 <-> 172.16.42.1/24`, `ping` RTT `0.695`–`1.10 ms`, `0%` packet loss).
  - `cdc_acm` serial port `/dev/ttyACM0` wired to gadget `/dev/ttyGS0`.
  - `configfs-gadget.venus gadget.0` bound at `0.957 s` (`state=configured`, `high-speed`); BusyBox shell on `/dev/ttyGS0` started at `0.994 s`.
- **Key-only root SSH & passwordless `sudo`:**
  - Password-only authentication (`PreferredAuthentications=password PubkeyAuthentication=no`) rejected with `Permission denied (publickey).` (`rc=255`).
  - Ed25519 key login `ssh -i ~/.ssh/id_ed25519 root@172.16.42.1` succeeded: `id` -> `uid=0(root) gid=0(root) groups=0(root)`, `sudo -n id` -> `uid=0(root) gid=0(root) groups=0(root)`.
- **`ttyGS0` interactive console:** Tested directly over `/dev/ttyACM0` (`uptime 28.45 s`), returning interactive BusyBox prompt `/ #`, `id` (`uid=0`), `sudo -n id` (`uid=0`), `uname -r` (`7.3.8-gd53cfe8a396f`), `/run/boot-ok` absent, and active `sleep 600` watchdog PID `139`.
- **Display & keys (`simpledrm`, PMIC/GPIO inputs):**
  - `simple-framebuffer e2a00000.framebuffer: [drm] fb0: simpledrmdrmfb` initialized at `0.415 s` (`1440x3200`). Owner-verified panel photo (`2026-12-13 20:22 CET`, [first-boot-display-2026-12-13.jpg](images/first-boot-display-2026-12-13.jpg)) confirmed 8 penguins, kernel log, and `/ #` prompt on screen (rotated framebuffer quirk).
  - Input devices registered: `input0` `pmic_pwrkey`, `input1` `pmic_resin`, `input2` `gpio-keys` (physical key press events untested).
- **UFS storage, `ramoops`, `nvmem-reboot-mode`, thermal:**
  - `ufshcd-qcom 1d84000.ufshc-ml` (`iommu group 1`) detected `SKhynix HN8T15BZGKX016` across 6 LUNs (`sda` `235 GiB` / `sda1..sda34`, `sdb`, `sdc`, `sdd`, `sde` `3 GiB`, `sdf`) + RPMB `0:0:0:49476`.
  - `pstore` registered `ramoops@e9700000` (`0x280000`, `ecc: 16`); `nvmem-reboot-mode` bound `soc:reboot_reason`.
  - `33` thermal zones registered; `thermal_zone7..14,30` reported `binding cdev cpufreq-cpu4/7 to trip 0 failed: -22`, stock `dtbo_b[31]` `0-05` `pmic-spmi` probed `-5`, and `0..3.gpio-regulator` remained deferred.
- **Automatic `600 s` fastboot return:**
  - `/init` armed `venus_watchdog=600` (`0.834 s`, `/run/boot-ok` intentionally absent).
  - Host `dmesg` recorded gadget disconnect `[944656.213716]` (`19:28:13Z`, **`601.25 s`** after `[944054.962726]` gadget enumeration), followed `4.7 s` later by fastboot enumeration `[944660.947874]` (`19:28:19Z`, `Bus 003 Device 098: ID 18d1:d00d`, `fastboot devices`: `fastboot`).

## Post-Test Stock Restore Check (`2026-12-13`)

After the automatic fastboot return completed, stock `boot_b.img` (`0cd323d2...`) and `vendor_boot_b.img` (`e37e4ebe...`) were flashed back to slot `_b` (`OKAY` / `OKAY`), followed by `fastboot boot twrp-3.7.0_11-0-venus.img` (`Sending 'boot.img' OKAY [6.033s]`, `Booting OKAY [0.244s]`, host USB `3-2` disconnected cleanly). Unattended TWRP did not re-expose `adb` over USB without on-screen/cable interaction, so remote on-device SHA-256 readback of restored `_b` was not completed.

## UFS Storage, ICE Inline Crypto, QSEECOM & Kernel Crypto (`7.3.8-g5ce4b60a9b4e`, `2026-12-13`, Issue `#61`)

- **Build & images (`5ce4b60a9`, `./build-venus.sh --hybrid-dtb --no-modules`):**
  - `Image`: `372a2ae60a5c1a939284ca8add593fbda33aa5cff26baad6a7eb6506199fcfe6`
  - `boot.img`: `af320730bf1c4ec4854a42bc957bc808da8475984ae22d40abbdfa1d32c9c29b`
  - `vendor_boot.img`: `e192edd5385f414261f795d6b2878ed351c5c159a669d11a4499643c33c556ec` (`dtb#0` padded `455,165 -> 476,052` B)
  - `sm8350-xiaomi-venus.dtb` (standalone `W=1` check): `a27578c32fc4aa55ee78649cd780e2441a9966b7f4f3cf5b13f2548e1be3cbbc`
- **UFS 3.1 link scaling & health (`1d84000.ufshc-ml`, `SKhynix HN8T15BZGKX016`, rev `A043`, spec `0x0310`):**
  - Enumerated all 6 LUNs (`sda` `246,636,544` 1K-blocks, `sdb` `16,384`, `sdc` `16,384`, `sdd` `32,768`, `sde` `3,145,728`, `sdf` `32,768`) with `120` GPT partitions (`sda1..sda34`, `sdb1..2`, `sdc1..2`, `sdd1..5`, `sde1..71`, `sdf1..6`).
  - Enabled SM8350 interconnects (`config_noc`, `mc_virt`, `system_noc`, `aggre1_noc`, `aggre2_noc`, `gem_noc` via `bcm_voter` `<0x87>`) and UFS `ufs-ddr` / `cpu-ufs` paths in `tools/venus_hybrid_dtb.py`.
  - Dynamic devfreq scaling (`clkscale_enable=1`, `simple_ondemand`, `75,000,000` <-> `300,000,000` Hz) verified: idle `HS_GEAR1` (`75 MHz`) transitions cleanly to **`HS_GEAR4`**, **`2` lanes**, **`FAST_MODE`**, **`HS_RATE_B`** (`300 MHz`) under `O_DIRECT` load.
  - Post-benchmark `/sys/kernel/debug/ufshcd/1d84000.ufshc-ml/` reported `saved_err=0`, `saved_uic_err=0`, `0` PHY/DataLink/Network/Transport/DME/auto-hibern8/fatal errors, `0` host resets, `0` SCSI aborts, and **`0` `arm-smmu` faults** (`dmesg`).
- **Measured read-only UFS throughput (`/dev/sda`, `O_DIRECT`):**
  - `QD=1` sequential (`256 MiB`, `4 MiB` blocks): **`753.95 MiB/s`** (`0.340 s`; cold-start `464.33 MiB/s` pre-scale)
  - `QD=4` parallel sequential (`512 MiB`, `4 × 128 MiB`, `1 MiB` blocks): **`1,032.96 MiB/s`** (`0.496 s`)
  - `QD=1` random `4 KiB` (`4,000` ops): **`9,303 IOPS`** (`36.34 MiB/s`, `0.430 s`)
  - `QD=4` random `4 KiB` (`8,000` ops): **`38,358 IOPS`** (`149.84 MiB/s`, `0.209 s`)
- **UFS Inline Crypto Engine (`1d88000.ice-ml`):**
  - `qcom-ice` detected **ICE `v3.2.0`** and **HWKM `v1`** (`raw_keys: supported`, `64` keyslots, `64`-bit DUN, `AES-256-XTS: 0x1fe00` in `/sys/block/sda/queue/crypto/`).
  - `dm-inlinecrypt` read-only test (`DM_READONLY_FLAG`, `aes-xts-plain64`, `sector_size:4096`, `iv_large_sectors`, mapped onto `/dev/sda34` with `CONFIG_BLK_INLINE_ENCRYPTION_FALLBACK` disabled) read `64 MiB` (`1 MiB` `O_DIRECT`) at **`1,056.35 MiB/s`** (`0.061 s`, **PASS**), exercising hardware ICE keyslot programming and inline decryption with zero errors or SMMU faults.
- **`QSEECOM` & kernel crypto (`qce` / ARM64 CE):**
  - `qcom_scm` detected **`qseecom` version `0x1402000`**; `qcom_qseecom` bound `qcom.tz.uefisecapp` (`xiaomi,venus` / `qcom,lahaina` allowlist entries), and `/dev/tee0` returned `TEE_IOC_VERSION` `impl_id=5` (`TEE_IMPL_ID_QSEECOM`, `impl_caps=0x0`, `gen_caps=0x0`).
  - **Mainline `qcrypto` (`qcom,sm8350-qce` at `0x1dfa000`) gap:** Upstream `drivers/crypto/Kconfig` marks `CONFIG_CRYPTO_DEV_QCE` `depends on (BROKEN && ARCH_QCOM) || COMPILE_TEST` because HLOS lacks exclusive CE access (races with TrustZone; stock `live.dts` also sets `qcom,ce-hw-shared` and `qcom,use-sw-*-algo`) and is slower than ARM64 Crypto Extensions.
  - All `/proc/crypto` selftests `passed`; userspace `AF_ALG` verification on `ARM64 CE` passed `sha256("abc")` (`826.24 MiB/s` over `64 MiB`), `xts(aes)` 4 KiB roundtrip (`xts-aes-ce`), and `cbc(aes)` 4 KiB roundtrip (`cbc-aes-ce`).
- **Fastboot return:** Returned cleanly from mainline `7.3.8-g5ce4b60a9b4e` to fastboot (`18d1:d00d`, `706b8f49`) via `/sbin/venus-reboot-fastboot`.

## Persistent Debian Rootfs on `userdata` (`7.3.8-g0f18caa5537d`, `2026-12-13`, Issue `#52`)

- **Build & image SHA-256 sums (`0f18caa55`, `./build-venus.sh --hybrid-dtb --cmdline "... root=PARTLABEL=userdata rootfstype=ext4 rw rootwait"` + `Documentation/xiaomi-venus/build-venus-rootfs.sh`):**
  - `Image` (`21,254,152` B): `dc0b9b7e57296c52b50a910f94808c1a10975a0308575c9bc1584135861d0f99`
  - `initramfs.cpio.lz4` (`1,937,303` B): `f82deaff63844cb42b47ec731dc5a2abffeda58e4b26eb1fb20a0307c35b9775`
  - `sm8350-xiaomi-venus.dtb` (hybrid, `455,205` B): `bf1324cc4d0c1e0c8444682fe4c851faf8b900566351b21eb6a82162f31d279b`
  - `boot.img` (`23,199,744` B): `73f4410eff7f03db48ae6db5b69e1c26e8ede941c4866fe0aa2774351fdb853a`
  - `vendor_boot.img` (`100,663,296` B, `dtb#0` padded `455,205 -> 476,052` B): `ce064fe7555d5f5719ad030701f243a99c99af7b7f45dbe192825c05b00b5317`
  - `venus-rootfs.ext4` (`4,294,967,296` B): `d3c48dd3ce157bf29248f2cb73d7e1a76380c0a70df3c2921b1cbc0961a54e10`
  - `venus-rootfs.simg` (Android sparse image flashed to `userdata` in 2 chunks `756,761 KB` + `719,392 KB`, `44.947 s`): `052b6abf32b8f728998e4d133b9f935ccbf61dd19bee00eb1cd4265515084a60`
  - `venus-debian-trixie-arm64.packages.txt`: `4f65e084ec1392c31cfaf16dbee478651315457835389cf35ea47c2a674fc2e3`
- **Host USB gadget observations (`VMWARE006`):**
  - Initial boot into Debian PID 1 (`systemd 257.13-1~deb13u1`): host `dmesg` enumerated `usb 3-2` (`Bus 003 Device 108: ID 1d6b:0104`, `Product: Xiaomi Mi 11 (SM8350)`, `Manufacturer: Omnipha`, `SerialNumber: venus-0001`), `cdc_acm` `/dev/ttyACM0`, and `rndis_host` `enx020000835002` (`172.16.42.2/24 <-> 172.16.42.1/24`).
  - Clean `systemctl reboot` without reflashing: host `dmesg` logged `usb 3-2` disconnect on `Device 108` (`22:13:13`) followed `6–7 s` later (`22:13:19–22:13:20`) by `Bus 003 Device 109: ID 1d6b:0104` (`/dev/ttyACM0` + `enx020000835002`).
- **Rootfs carrier, systemd & persistence across reboot:**
  - `/dev/sda34` (`PARTLABEL=userdata`, `ext4 rw,noatime`) expanded automatically via `resize2fs` on first boot to **`221G`** (`1.5G` used, `211G` avail), with `/boot/boot.img` and `/boot/vendor_boot.img` matching `/boot/SHA256SUMS` (`OK`), `755 root:root` on `/usr/lib` and `/usr/lib/modules`, and `0` failed systemd units (`systemctl --failed`).
  - `boot_id` changed cleanly across `systemctl reboot` while persistent `systemd-journald` recorded both boots (`journalctl --list-boots`):
    - Boot `-1`: `7b4f6db3-18a8-4eaf-b8bd-276b51b1ae34`
    - Boot `0`: `15652a00-d224-45c9-ab2e-9af1edb9deaa`
  - Userland changes written over SSH in boot `-1` (`/etc/venus-issue52-persist.txt`, `/home/user/issue52-persist.txt`, `/etc/ssh/sshd_config.d/98-venus-persist-check.conf`) survived into boot `0` without reflashing.
  - `/run/boot-ok` created by `venus-boot-ok.service` after verifying `usb0` (`172.16.42.1`) + `ssh.service`, disarming `venus-watchdog.service` (`600 s`).
  - `/usr/local/sbin/venus-kernel-update --boot /boot/boot.img --vendor-boot /boot/vendor_boot.img --sha256sums /boot/SHA256SUMS --dry-run` verified (`DRY-RUN OK: would write /dev/sde38 and /dev/sde50`).
- **SSH, `sudo`, lock screen & Omnipha UI stack (`deck` / `keel` / `rudder`):**
  - Password-only SSH rejected (`Permission denied (publickey).`, `rc=255`); Ed25519 key SSH works for both `user@172.16.42.1` (`uid=1000`) and `root@172.16.42.1` (`uid=0`), with passwordless `sudo -n id` -> `uid=0(root)`.
  - Installed Omnipha packages: `deck` `0.59.0-1omnipha5` (`deck-common`, `deck-mobile-tweaks`, `deck-plugins`), `keel` `0.59.0-1omnipha7`, `rudder` `0.59.0-1omnipha6` (`rudder-common`). Debian `phosh`, `phoc`, `squeekboard`, and `phosh-osk-stevia` are not installed.
  - Active session processes (`seat0`, `tty7`, `seatd` + `deck.service` + user `mobi.phosh.OSK.service`): `keel -v -S -C /etc/deck/keel.ini` (`WLR_RENDERER=pixman` on `simpledrm` `Unknown-1` `1440x3200 @ 60 Hz`, `scale = 3`), `/usr/libexec/deck --unlocked` (`Deck ready after 1.74s`), and `/usr/bin/rudder --allow-replacement`.
  - Lock screen disabled (`org.gnome.desktop.screensaver lock-enabled=false`, `org.gnome.desktop.lockdown disable-lock-screen=true`, `mobi.phosh.shell.lockscreen require-unlock=false`, `idle-delay=0`).
