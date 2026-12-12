# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> **Disclaimer.** The documents were prepared with the help of agent AI systems
> (DeepSeek Harness; models `deepseek-v4-pro` and `deepseek-flash`). The AI
> performed log analysis, code generation, image builds, and flashing under the
> operator's supervision. Technical claims were verified on the live device and
> confirmed with command excerpts. This document is not an independently
> peer-reviewed publication; AI authorship affects the style and structure of
> the writing. Architectural and flashing decisions were made by the operator.

---

---

> ### CURRENT STATUS: GOAL REACHED (27 November 2026, 16:53)
>
> **MOG-1 = PID 1. No Android. Debian 12 is the root. SSH works.**
>
> | Achievement | Status |
> |---|---|
> | MOG-1 = PID 1 | works, no Android |
> | Debian 12 = root | `PID1=init`, ~305 processes, 109 GB |
> | SSH root | `ssh root@192.168.7.2` |
> | APC Watchdog | defeated: SMC `0x82000504` (EL3) |
> | FMP panic | defeated: 4 `cbnz→NOP` patches |
> | Screen | Phosh (headless phoc) + `mogen-blit`, 30–90 fps, scale 2 |
> | Network | Wi-Fi primary, USB-NAT fallback |
>
> Full breakdown: **`07-BREAKTHROUGH.md`**
> Screen and Phosh: **`08-CONSOLE.md`**

---

# Approaches: what works, what doesn't (27 November 2026)

Three ways to gain control of the device. Only **one** works, and it is exactly
the one currently in the system.

| Approach | Status | PID 1 | Android in the path |
|---|---|---|---|
| **A: MOG-1 in `boot.img`** | **works** | our `init` | no |
| B: recovery wrapper | fallback | Android init | yes |
| C: USB networking | part of A | — | — |

---

# Approach A: MOG-1 in boot.img — THIS WORKS

## The idea

The kernel runs `/init` from the `boot.img` ramdisk. That is PID 1. We replace
the file with our binary, rebuild the image with an AVB signature, and flash it
to `boot_a`.

```
Kernel → boot.img ramdisk → /init = MOG-1 → PID 1
                                           ↓
                         Debian sda27 → switch_root → sshd
```

## What is flashed

One `boot_a` partition, 64 MB:
```
kernel:  stock GKI 6.1.134 (unchanged)
ramdisk: our initramfs
  /init                 664 KB, static aarch64
  /wdt_disable.ko       11.4 KB, SMC watchdog masking
  /lib/modules/*.ko     204 stock modules
  UFS patched against FMP panic (4 NOP)
AVB footer: sha256, partition_size=67108864
```

> [FACT 2026-12-10, captured by the lead] The AVB analysis closes F-01 for our
> image (L1, read-only): `vbm_DEB.img` (65 536 B) — AVB 1.0, `algorithm = 0
> (NONE)`, `flags = 2` (the `VERIFICATION_DISABLED` bit set), `rollback_index = 0`,
> release_string `avbtool 1.4.0`; the descriptors contain 10 Hash (sha256) and
> Property blocks, and **there is not a single chain descriptor (tag = 4)** —
> there is no `boot` chain in our `vbmeta`. The stock
> `known-good/raven-working/vbmeta_a.img` is the same: `algorithm 0`, `flags 2`,
> 0 chain descriptors.
> So the claim in `03-BYPASS.md` that "the bootloader independently verifies the
> signature of the embedded `vbmeta` in `boot`" is **not confirmed**, and the
> configuration described here, with the project in `boot`, does not require a
> signature bypass. This is a fact about our image, not a complete theory of AVB.
> Details — `12-BACKUPS.md`, section "boot_a must NOT be changed". `getprop` is
> absent on the device (Debian, not Android) — checking Android properties is
> unavailable by design. Where exactly MOG-1 is placed is not established by
> these checks — the question is open (see `12-BACKUPS.md`, section "CHECK
> 2026-12-09 21:45").

## What was solved on this path

| # | Barrier | Solution |
|---|---|---|
| 1 | AVB rejects the image | `avbtool add_hash_footer` |
| 2 | `bootonce-bootloader` | `fastboot erase misc` |
| 3 | APC Watchdog resets | SMC `0x82000504` — reset masking |
| 4 | Modules don't load | CRC from `__versions` of stock `.ko` |
| 5 | FMP panic | 4 `cbnz→NOP` patches in `ufs-exynos-gs.ko` |
| 6 | UFS doesn't come up | patched module |
| 7 | `/sbin/init` not visible | the absolute symlink resolves into the initramfs root, not `/newroot` |
| 8 | sshd: 1 connection | remove the `-d` flag |
| 9 | `/proc` empty | mount after chroot |

Detailed breakdown: **`07-BREAKTHROUGH.md`**.

## Result

```
PID 1 = init (our code), no Android
Debian 12 (bookworm), 109 GB
SSH root@192.168.7.2
~305 processes · 8 CPU · 11.2 GB RAM
uptime 755+ seconds without resets
```

## What it costs

- One partition (`boot_a`), reversible with three commands
- Bootloader untouched
- Kernel untouched (stock GKI)
- dlkm modules stock (one patched)

---

# Approach B: recovery wrapper — fallback

## The idea

Android-init loads normally (this clears the watchdog), then our script in
`vendor_boot` does a `chroot` into Debian and starts `sshd`.

```
Android init → recovery → our script → chroot Debian → sshd
```

## When it is useful

- As a backup channel if `boot.img` is not flashed
- When `adb` access is needed
- For debugging (recovery gives `dmesg`, `adb shell`)

## Limitations

- PID 1 = Android init (not ours)
- Android loads fully
- No `misc` log until Android's UFS comes up

## Artifacts

```
kt1/out/vb_DEB.img   — vendor_boot with Debian autostart
kt1/out/vbm_DEB.img  — vbmeta
```

Paths are from the root of the original working tree. These images are not
stored in the current repository (`.gitignore`); they live in `MOGEN-OS/kt1/out/`
and are used as backup targets in `build/rollback.sh`.

---

# Approach C: USB networking — works, including internet

Not a separate approach, but part of A. MOG-1 creates the gadget via configfs:

```
idVendor=0x18d1  idProduct=0x4ee7
functions/ecm.usb0 → dev_addr <MAC>
usb0: 192.168.7.2/24
```

The host sees `MOG-1 Debian` / `MOGEN`, interface `enx...`, ping 0.4–1.9 ms.

## Internet via laptop NAT

On the host the connection is switched to `shared` mode:

```bash
nmcli connection modify mogged-usb ipv4.method shared ipv4.addresses 192.168.7.1/24
nmcli connection up mogged-usb
```

NetworkManager brings up `dnsmasq` and NAT (`nftables`). On the phone
`/usr/local/bin/mogen-boot.sh` sets the route, DNS, and syncs the clock
(`chronyd -q`, pure C) at every boot.

Verified after a clean boot:

```
ping 1.1.1.1         → 0% loss, 15–49 ms
curl deb.debian.org  → http=200 in 0.6 s
apt-get update       → Hit:1 ... bookworm InRelease
apt-get install      → works
```

The phone's own Wi-Fi also works: `bcmdhd4389.ko` and firmware are taken from
`vendor_dlkm`/`vendor` inside `super` (`sda26`) — see `08-CONSOLE.md` §7.4.
It is the primary route (metric 100), USB is the fallback (metric 600).

---

# What is currently in the system

```
boot_a       = mog1_v72.img  (MOG-1 + term_final + 204 modules + AVB)
vendor_boot  = vb_DEB.img    (Debian recovery — fallback)
vbmeta       = vbm_DEB.img
misc         = cleared (BCB)
Debian       = sda27, ext4, 109 GB
  /usr/local/bin/term_final      — terminal (term mode)
  /usr/local/bin/mogen-display   — phosh ↔ term
  /usr/local/bin/mogen-boot.sh   — network, DNS, brightness, clock
  /usr/local/bin/mogen-supervisor — self-healing
  /usr/local/bin/mogen-stats     — stats to disk
  /usr/local/bin/mogen-keys      — buttons
  /usr/local/bin/mogen-touch     — touch gestures
  /usr/local/bin/mogen-phosh     — Phosh frames → DRM
  /usr/local/bin/mogen-inject    — virtual input
  /usr/local/bin/rb2             — reboot into fastboot
  /root/.bashrc                  — colors, scp/ssh guard, aliases
```

The default mode is **Phosh** (`/etc/mogen/display` = `phosh`); the clock was
removed on 28 November, backup in `/root/mogen-clock-backup.tar.gz`.

Rollback:
```bash
fastboot flash boot_a raven/backup/boot_a.img
fastboot flash vendor_boot_a kt1/out/vb_DEB.img
fastboot flash vbmeta_a kt1/out/vbm_DEB.img
```

---

*Created 27 November 2026, verified against the device 7 December 2026, clarified
8 December 2026. [UPDATED 2026-12-10] Added: the AVB analysis (F-01 closed for our
image) and links to the T-03 state (`09-GPU.md` §8.6). Describes the working
state, not the history of attempts.*
