# Collaboration note — Xiaomi 11T Pro (vili) mainline Linux

Hi! 👋

I am working toward **Omamobile Linux** (native Omarchy / mainline Linux, no Android) on the
**Xiaomi 11T Pro (vili, 2107113SG)** and would like to collaborate with you rather than duplicate
your work. Your repo already covers most of the board — I would rather contribute to it than start
a parallel port.

## Device: same phone

It is the **same phone** — same model (vili / 2107113SG), same SoC (SM8350 / lahaina), same RAM,
same display size and panel family (K3S 42 02, 1080x2400, DSC v1.2). The only hardware difference
on my unit is the **panel variant**:

- Mine reports **`mdss_dsi_k3s_42_02_0a_dsc_cmd`** (**0A**)
- Your `panel-xiaomi-vili-42-02-0b.c` targets the **0B** variant (`xiaomi,vili-42-02-0b`,
  init from `vili-42-02-0b-60hz.bin`)

So everything you have already done for the board applies directly to my device — no second port
is needed. The Omamobile community is tracking this device at
[omamobile/omamobile#1561](https://github.com/omamobile/omamobile/issues/1561).

## What I can contribute

1. **The 0A panel init sequence.** You noted the 0A panel needs a different init sequence. I have
   the **full 0A on-command / off-command** from a live device capture (1080x2400, 30bpp,
   DSC v1.2, slice 1080x12, 60 Hz / 120 Hz) and can prepare a 0A driver / patch or a firmware blob
   so both variants work.

2. **Hardware testing.** I have a real vili device and can run first-light / regression tests
   (fastboot boot, USB NCM -> ssh, dmesg / iomem captures) and report results — including on the
   memory-map and reserved-memory questions you flagged as unresolved.

3. **Build / rootfs help** if useful (kernel config, hybrid DTB, initramfs, Omamobile rootfs).

## How to coordinate

Happy to follow your lead so we do not overlap — send me a PR with the 0A panel support, or open a
discussion first. No pressure either way; if you prefer to keep this a solo project, I will
respect that and just reference your work.

Thanks!
