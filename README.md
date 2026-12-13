# MOGEN-OS — custom Debian-root Linux for Pixel 6 Pro (Raven)

> Русская версия: [`README_RU.md`](README_RU.md).

> **Classification:** this document follows the industry-standard scheme for
> information-security reports (OWASP ASVS 4.0 as the baseline, and the CVSS
> 3.1 / DREAD risk metric; the methodology is described in Appendix B).
> None of the items is a CVE-like critical-severity vulnerability; priorities
> are ranked by impact on system integrity and user data.

**A Bagroviy project. Google Pixel 6 Pro (`raven` / Tensor GS101).**

> **Status: experimental.** The project is under active development; "it works
> on my device" does not mean "it is ready for others". Flashing is at your own
> risk; you may end up with a non-working phone and/or data loss.

MOGEN-OS is a full Linux distribution running on the phone without Android in
the boot chain. Its own `init` in C (`MOG-1`) is executed by the kernel as
**PID 1**, with the root being Debian 12 on `/dev/block/sda27`.

> Chronology: the goal has been reached (PID 1 = MOG-1, Debian 12 is the real
> root, SSH with root, a screen with clocks/terminal, Wi-Fi and USB networking,
> `apt`). Open directions: GPU (Mali G78), audio, modem, camera, touch UI.

---

## DISCLAIMER

- The software is provided **"as is", without warranty of any kind** (see
  GPL v3, sections 15–16). The authors are not liable for device damage, data
  loss, bricking, or any other harm.
- Flashing an unlocked bootloader and running a third-party `init` may void
  the warranty and violate Google's policies.
- The project **does not contain** stock Google images, vendor blobs, or
  Broadcom firmware — they live outside the repository and are licensed
  separately (see `build/fetch-blobs.md`).

---

## What this is

```
PBL → bootloader → AVB (orange) → GKI 6.1.134 kernel
                                     ↓
                          boot.img → MOG-1 (C init)   ← PID 1
                                     ↓
                          1. finit_module (204 modules, UFS patched)
                          2. wdt_disable.ko → SMC 0x82000504 → APC Watchdog masked
                          3. USB gadget → usb0 192.168.7.2/24
                          4. mknod /dev, mount proc/sys
                          5. mount sda3 (misc) → log channel
                          6. mount sda27 (Debian) → switch_root + chroot
                          7. post-chroot mounts (devtmpfs on /dev)
                          8. mogen-boot.sh → route, DNS, chronyd
                          9. mogen-display boot → clock or terminal
                         10. fork sshd -D -e
                         11. loop: feed the watchdog, wait
                                     ↓
                          Debian 12 (PID 1 = MOG-1)
```

Details: `MOGEN-TRUE/EN/01-MANIFEST.md` and `MOGEN-TRUE/EN/07-BREAKTHROUGH.md`.

## Directory structure

| Directory | Contents |
|---|---|
| `init/` | MOG-1 source (`mog1.c` = v42), version archive in `legacy/` |
| `kernel-mods/` | `wdt_disable` (SMC watchdog masking), `patches/` (FMP `cbnz→NOP`) |
| `build/` | image build, flash verification, rollback, blob fetching |
| `display/` | terminal (PTY + ANSI), mode switcher, Phosh stack |
| `rootfs-overlay/` | what is put onto `sda27` (`/usr/local/bin`, `/etc/mogen`) |
| `host-tools/` | laptop-side utilities (`raven-*`, `mogen-status.sh`) |
| `research/gpu/` | Mali-G78 exploration, read-only `stage0/` snapshots |
| `MOGEN-TRUE/` | canonical docs (RU + EN); **`13-DEVICES.md` — device inventory** |
| `artifacts/` | *local binaries directory without source — **outside git*** |

## Build

```bash
make init        # MOG-1 (static aarch64, reference 663712 bytes)
make wdt         # wdt_disable.ko
make term        # screen terminal (source: rootfs-overlay/usr/local/bin/term_v8_recovered.c)
make phosh-tools # Phosh stack (grim → DRM)
make boot-img    # ramdisk → mkbootimg (header v4) → AVB signature 64 MB
make clean
```

External dependencies for individual build targets:

| Target | Dependencies |
|---|---|
| `make term` | **aarch64** `libdrm-dev` (`xf86drm.h`, `xf86drmMode.h`, `libdrm.so`) and kernel-uapi `drm/drm.h`. Install as `libdrm-dev:arm64` (multiarch); the target fails with a clear error otherwise. |
| `make phosh-tools` | **aarch64** `libpng-dev` (`png.h`, `-lpng`) and `libwayland-dev` (`wayland-client.h`); plus wlr-protocol headers generated with `wayland-scanner` from wlroots (`wlr-virtual-pointer-unstable-v1`, `zwp-virtual-keyboard-unstable-v1`). |
| `make wdt` | `KDIR` — path to the built GKI kernel tree (commit `3c6d0251e1fb`, `SUBLEVEL=134`) |
| `make boot-img` | `mkbootimg`, `avbtool`, `cpio`, `lz4`; optional `KERNEL=`/`MODULES=` forwarded to `build/build-boot.sh` (`--os-version` defaults to `16.0.0`). |

One-command install of all apt dependencies (Debian,

 including aarch64 multiarch):

```bash
apt-get install -y gcc-aarch64-linux-gnu cpio lz4 fastboot wayland-scanner
dpkg --add-architecture arm64 && apt-get update
apt-get install -y libdrm-dev:arm64 libpng-dev:arm64 libwayland-dev:arm64
```

`mkbootimg` and `avbtool` are AOSP tools (not in apt): build from
`system/tools/mkbootimg` and `external/avb` respectively, and add them to `PATH`.
See `BUILD-GUIDE.md` for the full table and wlr-protocol generation steps.

Full image build: `build/build-boot.sh`. Image requirements (otherwise the
bootloader rejects it within seconds):

| Requirement | Value |
|---|---|
| AVB footer | `avbtool add_hash_footer`, sha256 |
| Size | exactly 67108864 bytes (64 MB) |
| `header_version` | 4 |
| `misc` | cleared (`fastboot erase misc`) |

After every flash — **always** run `build/verify-flash.sh`:
`OKAY` from `fastboot flash` means "the command was accepted", not "the write
was verified".

## Reproducing / contributing

1. Obtain a Pixel 6 Pro (`raven`) device, unlock the bootloader.
2. Build `init/mog1` (`make init`) and `wdt_disable.ko` (requires the GKI kernel
   tree at commit `3c6d0251e1fb`, `SUBLEVEL=134` — see `kernel-mods/wdt_disable/README.md`).
3. Prepare a Debian-12 rootfs on `sda27`, apply `rootfs-overlay/`.
4. Build and sign `boot.img` (`make boot-img`), flash it, run
   `build/verify-flash.sh`.

Rules for agents and humans — the author's orders/charter are outside publication.

## Known limitations (audit trail — key corrections)

- **`boot_a` slot identity** — earlier documentation mislabeled `boot_a` as
  `/dev/sda21`; the actual active `boot_a` is `/dev/sda13` (MOG-1, md5 `8b8890d6…`),
  while `sda21` is the spare `boot_b` (stock Google + KernelSU). Now consistent
  across `BOOT-MAP.md`/`12-BACKUPS.md`/`06-PID1-PATH.md`/`BUILD-GUIDE.md`.
- **Build reproducibility** — `init/mog1.c` was once described as non-reproducible;
  it is bit-exact (`fa3a742f…`) on the pinned toolchain GCC 14.2.0-19.
- **`term_v8.c` loss** — the original terminal source was lost (`~80%` recovered as
  `term_v8_recovered.c`, now the sole canonical source).

## License

- **The code and documentation of this repository are GPL v3 (or later),
  `SPDX-License-Identifier: GPL-3.0-or-later`.** Full text — [`LICENSE`](LICENSE).
- Compiled binaries **are not included in the repository and are not published
  anywhere** (GPL v3 forbids distributing a binary without the corresponding
  source — by any means, including GitHub Releases). Only source code is
  published; everyone builds the binary themselves (`make`). See `artifacts/README.md`.
- Vendor blobs, Google/Broadcom firmware, and images — **outside the
  repository**, under their own licenses (see `build/fetch-blobs.md`).

## No warranty

The software is distributed WITHOUT ANY WARRANTY; see GPL v3, sections 15–16
for details.

## Appendix B: classification methodology

This document uses the following industry baselines for its classification
statement (see the top of this README):

- **OWASP ASVS 4.0** — used as the baseline for describing the security posture
  of the system and for mapping findings to security areas (boot/AVB, crypto
  self-checks, EL3/SMC, module signatures, SELinux/access control, networking).
- **CVSS 3.1** — used as the risk metric: findings are assessed on the standard
  exploitability/impact scales rather than by ad-hoc wording.
- **DREAD** — used as a secondary, developer-facing ranking to order priorities
  by damage potential, reproducibility, exploitability, affected users, and
  discoverability.

Priorities in this documentation are ranked by impact on **system integrity**
and **user data**. No item in this repository is claimed to be a CVE-like
critical-severity vulnerability; the classification marks the framing and
severity convention for the described technical work, not a registry of
security defects.

### B.1 — Findings scored (CVSS 3.1 / DREAD)

The actual findings identified during the project are scored below. All of them
are **non-security** in the traditional sense: they are development/operational
limitations, not remotely exploitable defects. The scores make that explicit.

| Finding | CVSS 3.1 | DREAD (D/R/E/A/D) | Rationale |
|---|---|---|---|
| **Loss of `term_v8.c` / `term_v2`** (source recovered as `term_v8_recovered.c`, ~80% canonical) | **0.0** (None) | Low — 1/1/1/1/1 | Source-availability issue, not an exploit. No remote attack surface; impact is on reproducibility/maintenance, not user data or system integrity. `AV:N` score is 0 because there is no vulnerability: nothing is exploitable. |
| **Locally-administered USB-MAC** (`a2:87:9b:…` in `p2[128]`, `mog1.c` v42) | **0.0** (None) | Low — 1/1/1/1/1 | A locally-administered (LAA) MAC is a standard practice for hostless USB gadget; it is **not** PII and carries no privacy exposure. No confidentiality/integrity/availability impact. |
| **`fetch-blobs` requires the device** (`build/fetch-blobs.md`: blobs from `super`/device) | **0.0** (None) | N/A — operational | Operational/reproducibility dependency, not a security issue: proprietary Google/Broadcom blobs are intentionally kept out of git and extracted from the device. |

**Reading the table:** a CVSS score of **0.0 (None)** is deliberate and correct —
these items fail no security property. DREAD components (Damage, Reproducibility,
Exploitability, Affected users, Discoverability) each on 1–10 scale; "Low 1/1/1/1/1"
means minimal on every axis. "N/A — operational" marks a concern outside the
security threat model entirely.
