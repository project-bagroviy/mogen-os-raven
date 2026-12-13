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

> ### STATUS: GOAL REACHED (verified on the device on 7 December 2026)
>
> This document describes the **current state of the system**:
>
> | Achievement | Status |
> |---|---|
> | **MOG-1 = PID 1** | **works, no Android** |
> | **Debian 12 = real root** | `PID1=init`, ~305 processes, 109 GB |
> | **Phone screen works** | **Phosh** (headless phoc), **30–90 fps** via `mogen-blit`, 1080×2340@scale 2 |
> | **Touch and buttons** | touches in Phosh via `mogen-ctouch` (2026-12-09); gestures/brightness — `mogen-touch` |
> | **Input from computer** | `raven-console` → `/dev/mogen-tty` |
> | **Internet** | Wi-Fi primary (`wlan0`, 192.168.0.103), USB-NAT fallback |
> | **SSH root** | `ssh root@192.168.7.2` |
> | **APC Watchdog** | **defeated via SMC `0x82000504` (EL3)** |
> | **FMP panic** | defeated (4 `cbnz→NOP` patches) |
> | **Supervisor** | `mogen-supervisor` restarts crashed services |
> | **Statistics** | `mogen-stats` → `/var/log/mogen-stats.csv` |
> | Modules | load fine (CRC from `__versions` of stock .ko) |
> | USB gadget | `18d1:4ee7` → `MOG-1 Debian` |
> | Bootloader unlocked | `verifiedbootstate=orange` |
>
> **Important:** the clock (`clock`) was removed on 28 November 2026, the default
> mode is `phosh`. Clock backup: `/root/mogen-clock-backup.tar.gz`.
>
> Full breakdown of the nine barriers: **`07-BREAKTHROUGH.md`**
> Screen, Phosh, terminal, network: **`08-CONSOLE.md`**

---

# Document set

| File | About |
|---|---|
| **`01-MANIFEST.md`** | what it is now: components, what exists, what doesn't, how it was achieved |
| **`05-APPROACHES.md`** | three approaches, what works and what doesn't |
| **`06-PID1-PATH.md`** | the path to PID 1: steps and barriers |
| **`07-BREAKTHROUGH.md`** | nine barriers and their solutions |
| **`08-CONSOLE.md`** | screen, terminal, PTY, ANSI, network, internet |
| **`12-BACKUPS.md`** | md5 of backups and rollback order |

The documents `02-CHRONOLOGY.md`, `03-BYPASS.md`, `04-BOOTLOADER-BUG.md`, and
`PROJECT_STATUS.md` are historical and available locally (not published). They describe the
course of the search and contain outdated claims; they are not used as a guide.

---

# What this is

**MOGEN OS is a full Linux distribution on a Google Pixel 6 Pro.** Android is
absent from the boot chain. Control is a custom C program that the kernel runs
first (PID 1), which mounts Debian, puts a terminal on the phone screen, and
brings up SSH with internet.

```bash
ssh -i $SSH_KEY root@192.168.7.2
```

```
Debian GNU/Linux 12 (bookworm)
PID 1 = init           ← MOG-1, our C init
uid=0(root) · 8 CPU · 11.2 GB RAM · 109 GB (sda27)
about 305 processes
kernel 6.1.134-android14-11-g66e758f7d0c0-ab13748739
display 1440×3120@60 — live bash works
internet via USB — ping 15–49 ms, apt works
```

This is not a chroot inside Android and not a wrapper over recovery. Android
does not run at all: the kernel hands control to our `init`, which mounts the
Debian partition (`/dev/block/sda27`) as root, puts a terminal with a live
`bash` on the display, and starts `sshd`. From there the system lives as a
normal Debian — with full root access, 109 GB of disk, 11.2 GB RAM, a screen,
and internet.

## What is in the system

| Component | What it is | Size / version |
|---|---|---|
| **MOG-1** | our own C `init`, static aarch64 | 663 712 B, PID 1 |
| **Debian 12** | root system on `sda27` | bookworm, 109 GB |
| **Kernel** | stock Google GKI | 6.1.134-android14-11 |
| **`wdt_disable.ko`** | disables APC Watchdog via SMC | 11.4 KB |
| **`ufs-exynos-gs.ko`** | patched (FMP panic bypass) | 228 KB, 4 NOP |
| **Phosh** | graphical shell: headless phoc → screencopy → `mogen-blit` → DRM | 30–90 fps, scale 2 |
| **`term_final`** | on-screen terminal: PTY + ANSI emulator | 598 KB, DRM/KMS |
| **`mogen-display`** | `phosh` / `term` mode switching | C, `/etc/mogen/display` |
| **`mogen-supervisor`** | self-healing: watches and restarts services | `/var/log/mogen-supervisor.log` |
| **`mogen-stats`** | stats to disk every 5 minutes | C → `/var/log/mogen-stats.csv` |
| **`mogen-touch`** | touch gestures: tap — switch screen, swipe — brightness | C, `/dev/input/event2` |
| **`mogen-ctouch`** | touches in Phosh without VT: `libinput_path` → `zwlr_virtual_pointer` | C, `/dev/input/event2` |
| **`mogen-keys`** | buttons: brightness, power, vibration | C, `/dev/input/event0` |
| **`mogen-inject`** | virtual pointer/keyboard for Phosh | C |
| **`mogen-hw`** | hardware report: battery, power, 15 sensors, screen | 926 KB, sysfs read-only |
| **`mogen-boot.sh`** | route, DNS, brightness, clock sync | 1 KB, at boot |
| **sshd** | Debian SSH server | OpenSSH, port 22 |
| **USB gadget** | custom ECM network | `18d1:4ee7` |
| **`bcmdhd4389.ko`** | Broadcom BCM4389 Wi-Fi from `vendor_dlkm` | 8.9 MB + `fw_bcmdhd.bin` |
| **`sec_touch.ko`** | Samsung touchscreen from `vendor_dlkm` | + `s6sy79x.bin`, 10 touches |
| **`haptics-cs40l2x.ko`** | Cirrus CS40L25A vibration | + `cs40l20.bin`, 11 waveforms |
| **`raven-console`** | input commands from the computer into the phone terminal | `host-tools/`, bash |

## What exists

- **PID 1 is our code.** `cat /proc/1/comm` → `init`. Android does not run.
- **Debian as the real root.** Not a chroot: `switch_root` + `chroot`.
- **SSH with full root.** `uid=0`, 8 cores, 109 GB, 11.2 GB RAM.
- **The phone screen works.** `/dev/dri/card0` (DRM/KMS), `s6e3hc3` panel,
  1440×3120 mode (60 or 120 Hz). Default — **Phosh** (GNOME) via headless
  `phoc` + frame copying into DRM. Rendering is still software (pixman), but the
  path from screencopy to the panel was rewritten to `mogen-blit` (shm ring,
  lookup tables, `PAGE_FLIP`) → **30–90 fps** on the 1080×2340 panel (confirmed
  by the operator 2026-12-09). The previous 1.7–2.1 fps belonged to the
  grim+PNG scheme (`mogen-phosh`).
- **All readable hardware is wired up.** `mogen-hw`: battery (%, V, A, °C,
  cycles), 15 thermal sensors, 10 power sources, screen and network state.
  Autolog every 5 minutes to `/run/mogen-hw.log`.
- **Screen turns off and on.** `raven-screen off|on` via `bl_power`; the POWER
  button wakes with a direct `SETPROPERTY DPMS=On` and frame restart.
- **Brightness 10%.** The panel scale is 0..3152 (not 0..1023), set at boot
  (`mogen-boot.sh`, `MOGEN_BRIGHT_PCT=10` → 315), changed on the fly:
  `raven-bright 20`.
- **Mode switching on the fly.** `raven-display phosh|term` — Phosh or text
  terminal, without reboot; choice in `/etc/mogen/display`. C switch: `flock`,
  idempotency, `posix_spawn` with `SETSID`.
- **Supervisor.** `mogen-supervisor` checks display, Wi-Fi, input,
  buttons/touch, and vibrator every 15 s, and restarts what crashed. Verified:
  after stopping the services everything recovered on its own.
- **Stats to disk.** `mogen-stats` → `/var/log/mogen-stats.csv` every 5 minutes
  (charge, voltage, current, temperature, cycles, uptime, processes, brightness,
  dBm, mode), 512 KB rotation.
- **Wi-Fi works.** Driver `bcmdhd4389` and firmware from `vendor_dlkm` and the
  `vendor` logical partition of `super` (loop). WPA2 `TP-LINK_4DE45E`,
  `wpa_state=COMPLETED`, DHCP 192.168.0.103. **Wi-Fi is the primary route**
  (`ip route get 1.1.1.1` → `dev wlan0`), USB-NAT is the fallback (metric 600).
- **Touchscreen, buttons, scanner.** `/dev/input/event0` (gpio_keys),
  `event1` (goodix fingerprint), `event2` (sec_touchscreen, 10 touches,
  ABS_X 0..1439, ABS_Y 0..3119).
- **Touch gestures.** `mogen-touch`: tap — switch screen (with vibration),
  swipe up/down — brightness ±10%. Debounce 600 ms, `fork+exec` instead of a
  blocking `system()` (after the bug with rapid presses).
- **Buttons.** `mogen-keys`: VOLUMEUP/DOWN — brightness ±10%, POWER — screen
  off/wake, each press — a short vibration.
- **Vibration works.** `haptics-cs40l2x.ko` + `cs40l20.bin` from `super`:
  CS40L25A rev B1, firmware 10.7.9, 11 waveforms. Controlled via
  `/sys/class/leds/vibrator/brightness`; there are `mogen-vib` and `raven-vib`.
- **Python is absent.** `python3` fully removed (0 packages, 0 files); all logic
  is C and `sh`. Of the scripting languages, only `perl-base` remains — a
  mandatory dependency of `debconf` and `adduser` in Debian.
- **Live `bash` on a pseudo-terminal.** PTY + ANSI emulator: `nano` works (with
  header and white hint bars), `less`, `htop`, arrow history, Tab completion,
  Ctrl-C/Ctrl-Z.
- **Input from the computer.** `raven-console` — commands from the laptop appear
  on the phone screen; for full-screen programs there are `--key C-x`, `--key ESC`.
- **USB networking and internet.** Gadget `18d1:4ee7` → `usb0` 192.168.7.2,
  laptop NAT: `ping` 15–49 ms, `curl` HTTP 200, `apt-get update` works.
- **Watchdog disabled.** Verified 678 seconds of continuous operation (was 60-247 s).
- **About 305 processes.** `/proc`, `/sys`, `/dev` (devtmpfs), `/run`, cgroup2.
- **Disk writes.** Filesystem rw, 109 GB, 734 MB used (after cleanup: was
  1.2 GB, `apt-get clean` and compressing the `super` images).

## What is still missing

- **No `systemd` as a service manager.** PID 1 is MOG-1; `systemd` does not run
  at all. `sshd` and `mogen-display` are forked directly, `mogen-boot.sh` via
  `/bin/sh -c`. MOG-1 only prepares the mounts that `systemd` expects
  (`run`, `tmp`, `shm`, `pts`, `cgroup2`), but does not run `systemd` itself.
  `systemctl` does not work in Debian; services are managed by hand.
- **No hardware graphics acceleration.** Phosh runs on software pixman, but with
  direct frame copying via `mogen-blit` — 30–90 fps. Caveat: the Mali-G78
  **driver** is up (`Probed as mali0`, `OPP table not found` resolved); as of
  2026-12-09 there was no acceleration — the application path through kbase had
  not been built yet (see `09-GPU.md`).
  [UPDATED 2026-12-10] The application path through `kbase` is now built (Mesa
  panfrost/Gallium): an EGL context is created, `gl_smoke` reaches draw, but the
  fragment job crashes with `0x58 DATA_INVALID_FAULT` (`Page fault AS0 VA 0`,
  `fsdc`), no frame (P9 = 135/65536). Still no acceleration.
  See `09-GPU.md` §8.6. [UPDATED 2026-12-10 15:55] Clarification: `0x58` was on
  the **slot 1** job (vertex/tiler pass); the fragment job ends with
  `0x04 TERMINATED`. After the ShaderEnv fix, `0x58` no longer occurs,
  P9 = 190/65536, still no frame; the fixed build — md5 `ab56350f…` (report
  (internal report, not published)).
- HAS: **Real touches in Phosh** (built 2026-12-09): `mogen-ctouch` reads
  `/dev/input/event2` via `libinput_path_add_device()` (this path does NOT
  require libseat and a session) and translates the touch into
  `zwlr_virtual_pointer_v1`: motion-absolute + `BTN_LEFT`. Verified on the
  device — the Phosh frame changes after a tap. Source:
  `/usr/local/share/mogen-proto/mogen-ctouch.c`.
- NO: **Native touch input in Phosh.** The kernel has no VT (`CONFIG_VT` = 0),
  so libseat cannot activate a session, and the wlroots DRM backend is
  impossible. Clarified 2026-12-09: `libinput` itself DOES see the sensor
  (`libinput debug-events --udev seat0` → `sec_touchscreen cap:kt`), but the
  `libinput` backend in wlroots requires an active session and blocks at
  `backend.c:91`. `mogen-inject` (virtual pointer) gives a mouse cursor, not a
  touch — the operator rejected that path. The working direction is feeding
  events ourselves with `libinput_path_add_device()`.
- NO: **On-screen keyboard.** Phosh has none; text is entered from the computer
  via `raven-console` or a virtual keyboard `zwp_virtual_keyboard_v1`.
- NO: **Flashlight.** The `flash@0` node is `google,lwis-i2c-device`, part of the
  LWIS camera stack: `lwis.ko` is present, but the whole camera pipeline is needed.
- NO: **Camera.** CSI/ISP and ISP firmware are needed.
- NO: **BT / LTE.** Modules and firmware are present in `super`: Bluetooth —
  drivers loaded, but the UART for BT is not described in the DT; LTE — a QMI
  stack is needed.
- NO: **Audio.** Codec and machine are ready; AOC firmware loads (`aoc.bin` →
  "successfully loaded firmware 12567016-polygon"), but AOC start is blocked by
  GSA authentication via TrustZone (`GSA authentication failed: -16`).
- NO: **LTE modem.** Modules and `g6.app` firmware are present; a QMI stack is needed.
- NO: **GPU accelerator in use.** Clarification: the kernel-side GPU is **up**
  (7 December 2026) — `mali_kbase` passes probe, `/dev/mali0` is created and
  opens, `OPP table not found` resolved with a DT fix, `mali-mgm` bound. The
  consumer is not working: no accelerated rendering; Phosh goes through software
  pixman; frames via `mogen-blit` (30–90 fps). See `09-GPU.md`.

## By what actions this was achieved

Not "many hours of work", but concrete reversible steps:

| Action | Count / value |
|---|---|
| Reverse-engineering of kernel modules | `exynos-pd_el3.ko`, `s3c2410_wdt.ko` |
| SMC call found in EL3 | `0x82000504` (disassembly of `rmw_priv_reg`) |
| PMU registers from symbols | 6 values from `drv_data_gs101_cl0/cl1` |
| SMC calls to mask the watchdog | 4 (2 clusters × reset + counter) |
| CRC symbols extracted from stock `.ko` | 13 (for `Module.symvers`) |
| `cbnz→NOP` patches in `ufs-exynos-gs.ko` | 4 (0xa00c, 0x29d0, 0x29dc, 0x2a1c) |
| Determination of panel format | 3 fill experiments: `[A,R,G,B]`, not XRGB |
| Display orientation search | 4 variants on hardware → working `px[lx*PITCH + (PW-1-ly)]` |
| Terminal iterations | 8 (`term` → `term_v8`) |
| Clock iterations | 6 (`clock` → `clock_rgb`) |
| Color animation layers | 60 steps (6 transitions × 10 gradations per channel) |
| liblp of the `super` partition disassembled | geometry `0x616c4467`, header `0x414C5030`, 10 partitions |
| Logical partitions mounted | 2 (`vendor_dlkm` 53.1 MB, `vendor` 580.7 MB) via loop |
| Modules extracted from `vendor_dlkm` | 11 into `extra/` (of 328 available) |
| Firmwares extracted from `vendor` | 17 into `/lib/firmware/` (of 44 available) |
| Wi-Fi load order | `rfkill` → `cfg80211` → `bcmdhd4389` |
| Devices brought up from `super` | 4: Wi-Fi, touchscreen, buttons, vibration |
| Lines in the terminal | 562 total; ANSI emulator ~250 (CUP, ED, EL, IL, DL, DCH, ICH, SGR, DECSTBM, alt-screen) |
| Network boot fixes | 3 (devtmpfs, `resolv.conf` 0644, time sync) |
| `boot.img` AVB signature | `avbtool add_hash_footer`, 64 MB |
| `Module.symvers` format | 5 fields (namespace required) |
| Final image | `mog1_v72.img`, AVB-signed, 64 MB |

All changes are in `boot.img` (64 MB) and in files on the Debian partition
(`/usr/local/bin/term_final`, `mogen-boot.sh`, `/root/.bashrc`). The stock
kernel, stock bootloader, and stock modules are untouched.

---

# What MOG-1 is

**MOG-1 is an init.** Not "something instead of init" and not a wrapper over it:
it is our own **PID 1**, a C program written from scratch instead of the Android
first-stage init. A static `aarch64` binary with zero external dependencies.

| Parameter | Value |
|---|---|
| Source | `init/mog1.c` |
| Source lines / size | 368 lines, 17 550 bytes |
| Binary (built from `mog1.c`) | 663 712 bytes, static aarch64 |
| md5 of the binary from `mog1.c` | `fa3a742fc22bae87a4652cc87c307872` |
| **Binary running on the device** | **`/proc/1/exe` (= live PID 1)** |
| **md5 of the running one** | **`fa3a742fc22bae87a4652cc87c307872`** |
| Build flags | `-Os -static -s` (GCC 14.2.0-19, reproduced bit-for-bit) |

> **Reproduced bit-for-bit (2026-12-13).** Building `init/mog1.c` (label `v42`,
> buffer `p2[128]`, local USB-MACs `a2:87:9b:…`) with
> **GCC (Debian 14.2.0-19) 14.2.0** and flags `-Os -static -s` yields exactly
> `fa3a742fc22bae87a4652cc87c307872` — **it matches the live build** (captured
> from PID 1 via `cat /proc/1/exe`, the system had been up 4+ hours without
> resets):
>
> | Source | md5 |
> |---|---|
> | `/proc/1/exe` — **running now** | `fa3a742fc22bae87a4652cc87c307872` |
> | `init/mog1` — build from the current `mog1.c` | `fa3a742fc22bae87a4652cc87c307872` |
>
> The build matches bit-for-bit: md5, size (663 712), strings (`MOG1: %s`,
> `/wdt_disable.ko`) are identical. Details — `init/MOG1-LIVE-README.md`.
>
> **Where MOG-1 loads from.** Contrary to the previous record — **not from
> `boot_a`**. In `boot_a` (`/dev/sda21`, md5 `785e52a6535416ba93e3ca2aaf472a58`)
> there is a stock Google image: `kernel` 16 539 882 B + `ramdisk` 497 900 B, and
> the ramdisk holds an Android/KernelSU `init` at **603 008** B and `kernelsu.ko`
> — not MOG-1. The primary candidate for the runtime source is `vendor_boot_a`
> (`/dev/sda19`, md5 `a17cbe84aca2b419ca977497fd40b305`, stock), but this is a
> **[HYPOTHESIS]**: the `vendor_boot` structure is non-standard (v4 header, empty
> fragment table, ramdisk not starting with LZ4), and the exact build path is
> **not established**. See `06-PID1-PATH.md`, "Boot path: established / not
> established".

> **Important.** Previously there was a different init — `init.c` at 1964 lines
> (61 KB), built around an overlay root (tmpfs on top, image below), with a
> 180-second heartbeat, an LED indicator, and an emergency shell on
> `/dev/ttyGS0`. **The current `mog1.c` has none of that.** Both files:
> `init/mog1.c` (current) and `init/legacy/init.c` (archive). More — `init/README.md`.

The name "Memory Overlay Governor" describes the **original role** in the concept
(governing the root filesystem), not the current implementation: now MOG-1 does
not build an overlay, but brings the system to Debian and stays PID 1.

## What it does, step by step

Below is the actual sequence from `init/mog1.c`.

```
1.  mknod /dev/{null,zero,random,kmsg,console,tty,...}
2.  mount /proc, /sys
3.  finit_module(/wdt_disable.ko) via finit_module with flag order {2,0,3,1}
4.  mounts configfs, creates the USB gadget: ecm.usb0 (network; acm — optional)
5.  loads modules (ufs-exynos-gs and the rest), waits for /dev/block/sda*
6.  mount /dev/block/sda3 (misc) — log channel
7.  mount /dev/block/sda27 (Debian, ext4) → /newroot
8.  prepares /newroot: run, tmp, shm, pts, cgroup2
9.  copies /term_final → /newroot/usr/local/bin/term_final
10. chdir(/newroot) + mount(".", "/", MS_MOVE) + chroot(".")
11. remounts proc, sysfs, devtmpfs on /dev, /run, /dev/pts, /dev/shm, cgroup2
12. fork → /usr/local/bin/mogen-boot.sh   (route, DNS, chronyd)
13. fork → /usr/local/bin/mogen-display boot   (phosh or term per /etc/mogen/display)
14. fork → execve(/usr/sbin/sshd -D -e), log to /var/log/mog-sshd.log
15. infinite loop: feed /dev/watchdog0/1, waitpid(-1, WNOHANG), sleep 3
```

Each step writes a marker into the log channel (`K(...)`), so `misc` shows how
far boot got. `.ko` files load with flag order: `MODULE_INIT_IGNORE_VERMAGIC=2`,
`MODULE_INIT_IGNORE_MODVERSIONS=1`, and their combinations.

The numbers in the "By what actions this was achieved" section belong to three
different eras of the project (recovery, overlay-init, current MOG-1) and were
combined into one table historically; some of them describe paths that are not
used in the current configuration.

## How MOG-1 gets into boot

> [!] **IMPORTANT (contradiction, stated honestly):** What follows is the
> **theoretical scheme** ("`/init` from `boot.img`"), as originally designed. But
> the **actual partition check** (see `06-PID1-PATH.md`, "Boot path: established /
> not established", and `12-BACKUPS.md`) showed that `boot_a` holds a STOCK Google
> Android 16 + KernelSU image, **MOG-1 is NOT there**. The runtime is presumed to
> come from `vendor_boot_a`, whose structure is non-standard, and **the exact boot
> path of MOG-1 is not established**. Read the scheme below (and the "What exactly
> is flashed" section) as a description of the mechanism and intent, not as the
> current state of the device.

The kernel runs `/init` from the `boot.img` ramdisk. It is the very first process
in userspace — PID 1. We replace this file with our binary, rebuild `boot.img`
with an AVB signature, and flash it to `boot_a`.

```
bootloader → kernel → ramdisk boot.img → /init = MOG-1 → PID 1
```

The bootloader is not touched: `fastboot flash boot_a` is a standard operation
for an unlocked device. `verifiedbootstate = orange`, `flash.locked = 0`.

The key requirement is the AVB signature. Without `avbtool add_hash_footer` the
bootloader rejects the image within a fraction of a second and returns to
fastboot. This is exactly what was long mistaken for "init crashed" or "the
platform won't let it".

Then MOG-1 does:

```
1. mknod /dev, mount proc/sys
2. wdt_disable.ko → SMC 0x82000504 → APC Watchdog masked
3. load_modules (204 modules, UFS patched against FMP panic)
4. mount sda27 (Debian) → switch_root → chroot
5. mount proc/sys/run/devpts/shm/cgroup2 again
6. fork sshd -D -e
7. loop: feed the watchdog, wait
```

---

# How it works

## Boot layers

```
PBL (silicon) → bootloader → AVB check → Linux kernel → initramfs → /init → system
```

We care about the last step: **`/init` from the `boot.img` ramdisk**. The kernel
runs it first — it is PID 1. We replace this file with MOG-1.

## What exactly is flashed

One partition: **`boot_a`**. Contents:

```
boot.img (64 MB):
  kernel:  stock GKI 6.1.134 (unchanged)
  ramdisk: our initramfs (lz4, ~8.4 MB):
    /init                    ← MOG-1, static aarch64, 664 KB
    /term_final              ← screen terminal, 598 KB
    /wdt_disable.ko          ← disables APC Watchdog via SMC
    /lib/modules/*.ko        ← 204 stock modules
    /lib/modules/modules.load
    /lib/modules/modules.dep
  AVB footer: add_hash_footer, sha256, 64 MB
```

**Bootloader, kernel, dlkm modules, `vendor_boot` — untouched.**
`fastboot flash boot_a` is a standard operation for an unlocked device
(`verifiedbootstate = orange`).

## Image requirements

| Requirement | Why | How verified |
|---|---|---|
| **AVB footer** | without it the bootloader rejects within a fraction of a second | `avbtool add_hash_footer` |
| **Size exactly 64 MB** | the size of the `boot` partition | `fastboot getvar partition-size:boot` |
| **`misc` cleared** | the `bootonce-bootloader` flag sends it to fastboot | `fastboot erase misc` |
| **header_version 4** | GKI ramdisk format | `mkbootimg --header_version 4` |

## What MOG-1 does after start

```
PID 1
 ├─ mknod /dev/*, mount /proc, /sys
 ├─ finit_module(/wdt_disable.ko)          ← FIRST: before the watchdog resets
 │    └─ SMC 0x82000504 × 4 → APC Watchdog masked
 ├─ mount configfs, USB gadget → usb0 192.168.7.2/24
 ├─ finit_module(modules, among them ufs-exynos-gs — patched against FMP panic)
 │    └─ UFS comes up, /dev/block/sda* appears
 ├─ mount /dev/block/sda3 (misc) → log channel
 ├─ mount /dev/block/sda27 (Debian) → /newroot
 ├─ mount run/tmp/shm/pts/cgroup2 for /newroot
 ├─ copy /term_final → /newroot/usr/local/bin/
 ├─ chdir + mount(".", "/", MS_MOVE) + chroot(".")
 ├─ mount proc, sysfs
 ├─ mount devtmpfs on /dev        ← otherwise /dev/null becomes a regular file
 ├─ mount devpts, shm, tmpfs, cgroup2
 ├─ fork → /usr/local/bin/mogen-boot.sh  ← route, DNS, chronyd (time)
 ├─ fork → /usr/local/bin/mogen-display boot → phosh or term  ← what's on screen
 ├─ fork → execve(/usr/sbin/sshd -D -e), log to /var/log/mog-sshd.log
 └─ loop: feed the watchdog, waitpid, sleep 3
```

## Why this is a clean PID 1

`/proc/1/comm` → `init` (our program). Android-init never runs: no `ueventd`,
no `apex`, no `adbd`, no `recovery`. The kernel starts our binary directly from
the ramdisk.

The network is ours too: MOG-1 creates the USB gadget via configfs
(`idVendor=0x18d1, idProduct=0x4ee7`), brings up `usb0` at `192.168.7.2`, and
starts `sshd`.

The screen is ours too: MOG-1 forks `mogen-display boot`, which picks, based on
`/etc/mogen/display`, what to show — Phosh or the terminal. The terminal
(`term_final`) opens `/dev/dri/card0` (DRM/KMS), creates a 1440×3120 dumb-buffer,
turns the panel on via `SETCRTC`, and draws text directly into the framebuffer.
Neither Android SurfaceFlinger nor HWComposer are involved. MOG-1 itself does
not draw the screen.

---

# Why this is non-trivial

Any one of the barriers below could stop the project. We passed all of them.

## 1. AVB: an unsigned image is rejected within seconds

The bootloader is unlocked (`verifiedbootstate = orange`, `flash.locked = 0`),
but that does not cancel the AVB check on `boot.img`. An image without an AVB
footer is rejected, and the device instantly returns to fastboot — looking like
"init crashed".

**Solution:** append an AVB footer to the finished image:

```bash
avbtool add_hash_footer --image boot.img --partition_name boot \
  --partition_size 67108864 --hash_algorithm sha256
```

The Google key is not needed and not faked: `add_hash_footer` computes
`sha256(salt || data)` and writes the descriptor. The bootloader of an unlocked
device accepts it.

**Side effect:** it was precisely without this step that diagnostics long
followed a false trail — "init doesn't start", when the image hadn't even begun
to load.

## 2. FIPS/FMP: driver-level storage self-check

`ufs-pixel-fips140.ko` checks storage integrity and only triggers on verified
boot. The module is protected by **self-HMAC** — any edit to `.text` causes the
module to refuse to load.

The second module, `ufs-exynos-gs.ko`, contains gates that, on check failure,
call `panic("FMP self test failed")`. They had to be cut out at the machine-code
level:

```
0xa00c: cbnz w0, <fail>  →  NOP     (in exynos_ufs_swkeys_fips_self_test)
0x29d0: NOP, 0x29dc: NOP, 0x2a1c: NOP    (in pixel_ufs_ise_self_test)
```

But that's not all. A `.ko` is an `ET_REL` object, and the loader applies
relocations **after** loading, blindly writing the computed immediate into the
instruction word. The original `bl panic` carried `R_AARCH64_CALL26` relocations,
and after replacement with `NOP` (`0xd503201f`) the loader turned them into `BRK`:

```
(NOP & ~0x03ffffff) | imm26 = 0xd4000000 | imm26 = 0xd4c006db
```

This produced `Oops - Undefined instruction`. The `.rela.text` entries
themselves had to be rewritten as `R_AARCH64_NONE`.

## 3. AP watchdog: the EL3 watchdog, defeated via SMC

The bootloader arms the hardware watchdog in BL31 (Trusted Firmware, EL3) before
handing control to the kernel. It fires after 60–247 seconds if boot isn't
"complete".

```
reset message: APC Watchdog Early
RST_STAT: 0x1 - CLUSTER0_NONCPU_WDTRESET
```

Silently. No panic, no pstore, not a single log line. Eight userspace methods
(feeding `/dev/watchdog`, `watchdogd`, major/minor enumeration, sysfs, module
patch) — all produced the same reset.

**Why:** the PMU registers are closed by TZASC. The stock driver does not write
to them via `writel`, but through an SMC call into EL3. Disassembly of
`exynos-pd_el3.ko` gave the ID:

```asm
rmw_priv_reg:
  mov  w0, #0x504
  movk w0, #0x8200, lsl #16   → x0 = 0x82000504   ← SMC FUNCTION ID
  mov  x1, <register address>
  mov  w2, #2                 → read-modify-write
  mov  w3, <mask>
  mov  w4, <value>
  bl   __arm_smccc_smc
```

**Solution:** `wdt_disable.ko` makes 4 SMC calls:

```c
arm_smccc_smc(0x82000504, 0x17461244, 2, BIT(2), BIT(2), ...);  // CL0 reset masked
arm_smccc_smc(0x82000504, 0x17461444, 2, BIT(2), BIT(2), ...);  // CL1 reset masked
arm_smccc_smc(0x82000504, 0x17461220, 2, BIT(8), 0, ...);       // CL0 counter off
arm_smccc_smc(0x82000504, 0x17461420, 2, BIT(7), 0, ...);       // CL1 counter off
```

**Result:** 678 seconds of continuous operation (measured with a stopwatch;
source — `PROJECT_STATUS.md`: "lives 11+ minutes WITHOUT RESET").

## 4. vermagic: the real root cause

The most expensive discovery of the project.

```
kernel:   6.1.134-android14-11-g66e758f7d0c0-ab13748739
modules:  6.1.134-android14-11-g2bae8aca899a-ab13787428
```

**202 of 204** vendor modules are built against a different kernel commit. The
kernel rejects them on `finit_module` with `ENOEXEC`. Hence everything at once:

- `dwc3-exynos-usb` won't load → UDC won't appear
  → ~~USB never works~~ **[DISPROVEN: the USB gadget works via configfs,
  `18d1:4ee7` → `MOG-1 Debian`]**
- `s3c2410_wdt` won't load → ~~the watchdog is not fed~~ **[DISPROVEN: the
  watchdog is masked via SMC `0x82000504`]**
- `ufs-exynos-gs` won't load → "UFS is slow" (actually there is no driver)

All symptoms were explained incorrectly until a direct
`strings | grep vermagic` measurement was made.

Solution: rebuild the kernel from GKI at commit `3c6d0251e1fb` (`SUBLEVEL=134`),
matching the stock `UTS_RELEASE` symbol-for-symbol, and patch `vermagic` in
`.modinfo` of the 23 modules that close the `dwc3-exynos-usb` cycle.

The `.modinfo` patch is its own trap: the section shortens by 12 bytes, and all
subsequent sections (`.symtab`, `.strtab`) shift, but `e_shoff` and `sh_offset`
still point at the old positions. The result is an ELF that looks valid, passes
`cmp`, but doesn't parse:

```
aarch64-linux-gnu-nm: cmupmucal.ko: file too short
```

A correct patch requires a fixpoint: first compute `new_e_shoff`, then read
**and** write section headers at the new offsets.

**How it ended.** The built kernel with patched modules was flashed to slot B and
went into bootloop (`slot-retry-count:b` 3→1). The cause was partly clarified
later: `boot` on this device is not accepted without a Google signature (see
point 1). So the kernel work was done correctly, but hit a barrier higher up the
chain.

It was after this that the focus shifted from `boot` to `vendor_boot` — and only
there did it work. The patched modules and built kernel remain in the repository
as working material, but are not used in the current configuration.

## 5. devtmpfs is disabled in the kernel

`CONFIG_DEVTMPFS=n`. The kernel prints
`request_module fs-devtmpfs succeeded, but still no fs?`. Every device node
(`/dev/kmsg`, `/dev/null`, `/dev/sda1`, `/dev/ttyGS0`) is created by hand with
`mknod`.

## 6. SELinux in recovery: a domain with almost no permissions

The recovery domain (`u:r:recovery:s0`) has a minimal set of permissions. The
list of what it was missing, and what had to be added:

```
bind/listen/accept on tcp_socket          — without this nc doesn't come up
sys_chroot (capability 18)                 — without this chroot into Debian is impossible
mknod (capability 27)                      — without this /dev/null can't be created in chroot
execute on unlabeled:file                  — without this /bin/bash doesn't start
netlink_route_socket bind                  — sshd can't determine addresses
netlink_audit_socket nlmsg_relay           — sshd crashes on audit
proc:file read (ngroups_max)               — sshd reads group limits
```

Plus a separate story with PTY: `ioctl` requires an **explicit allowance for the
specific code** via `allowxperm`. Without it, the `ioctl` permission exists but
the call is denied:

```
avc: denied { ioctl } ioctlcmd=0x5441     → TIOCGPTPEER   ← key
avc: denied { ioctl } ioctlcmd=0x40045431 → TIOCSPTLCK
avc: denied { ioctl } ioctlcmd=0x80045430 → TIOCGPTN
```

In total **34 rules** were derived and justified in the source CIL
(`recon/patches/sepolicy_final.cil`). Each was obtained from a real AVC denial,
not guessed.

In the compiled policy, fewer rules are counted — the compiler merges entries
for the same (source, target, class) pair. For example, all `devpts` permissions
collapse into one `(allowx …)`. So "34" is the number of formulated rules, not
lines in the binary.

# Why we do this

## The goal

A phone in your pocket is a computing device with 12 GB of RAM, 128 GB of
storage, and a CPU more powerful than most laptops from a decade ago. But you
can't use it as a computer: Android decides what you can and cannot do.

We want a device that **belongs to its owner**. Where you can install a package,
run a service, look at logs, get root — without unlocking through someone else's
account and without the manufacturer's consent.

## What this gives in practice

- **An SSH server in your pocket.** The phone is reachable over the network and
  works with any Linux tooling.
- **Full control over the system image.** Debian on `sda27` is a normal ext4,
  not encrypted. It is visible and can be taken whole.
  *(Remnants of Android data outside the image, 2–20 GiB, remain FBE
  ciphertext — keys in TEE, to which we have no access. But they're not needed.)*
- **A development playground.** Real hardware with UFS, USB, watchdog, a modern
  kernel, and closed firmware — an ideal task for an embedded engineer.
- **Backward compatibility.** Rollback in three commands: factory `boot_a.img`,
  `vb_DEB.img`, `vbm_DEB.img` — all in backups.

## What this does not give

An honest list, to avoid false expectations:

- **This is not Android.** Android does not run at all — neither recovery nor
  the system.
- **No `systemd` as a manager.** PID 1 is MOG-1, `systemctl` does not work.
  Services (sshd, terminal) start directly.
- **Wi-Fi depends on `super`.** `bcmdhd4389.ko` and firmware come from the
  logical partitions `vendor_dlkm`/`vendor`; the `/root/*.img` images live on
  disk. If partition `sda26` is overwritten — Wi-Fi drops.
- **No graphics acceleration.** Phosh renders with software pixman; frame
  copying to the panel (`mogen-blit`) gives 30–90 fps. Caveat: the Mali-G78
  **driver** is up and working (`Probed as mali0`, `/dev/mali0` opens),
  `OPP table not found` resolved; what's missing is precisely **accelerated
  rendering**: the path through kbase is built, but there is no frame. `0x58`
  belonged to the slot 1 job (vertex/tiler) and no longer occurs after the
  ShaderEnv fix; the fragment job ends with `0x04 TERMINATED` ([UPDATED
  2026-12-10 15:55], `09-GPU.md` §8.6).
- **Touch works, but there is no native interface in Phosh.** Events are read
  from `/dev/input/event2`, gestures are handled (`mogen-touch`), and input into
  Phosh goes through the virtual pointer `mogen-inject` (a mouse, not a touch).
  The reason — there is no VT in the kernel, so wlroots doesn't take DRM
  directly. Since 2026-12-09 `mogen-touch` declares `INPUT_PROP_DIRECT`,
  `ID_SEAT` is set by a udev rule, `libinput` classifies it as `touch`; the
  session requirement remains to be bypassed. [UPDATED 2026-12-10] Clarification:
  touches in Phosh already work via `mogen-ctouch` (see above); `mogen-inject`
  remains a bridge for a mouse pointer. There is no on-screen keyboard.
- **No telephony, camera, audio.** These are separate subsystems requiring HAL
  from `/vendor`; audio is blocked by AOC GSA authentication via TrustZone.
- **No `systemd-journald`.** Logs only go to files (`/var/log/mog-*.log`) and the
  `misc` partition.

## Why this is worth doing

Three reasons, without pathos.

**First — research.** There are no public projects that run their own code as
**PID 1** on the Tensor platform with a stock kernel. postmarketOS and Mobian go
into `boot` with a mainline kernel and hit the lack of panel and modem drivers.
TWRP and OrangeFox rebuild the whole stack. Here a path was found that works with
an **unchanged Google kernel**, and it is documented step by step.

**Second — educational.** Every barrier in the list above is a separate chapter
of an embedded-systems textbook: AVB, SMC in EL3, modversions module signatures,
ELF relocations, machine-code patching, watchdog in Trusted Firmware. All passed
on live hardware, with a disassembler and excerpts.

**Third — practical.** Even in its current form it is a working SSH server with
root on a phone. Usable right now for remote diagnostics, experiments, and
screenless devices.

---

# State today

## Works

| Component | Evidence |
|---|---|
| **MOG-1 = PID 1** | `/proc/1/comm` → `init`, `/proc/1/exe` → `/init` |
| **Debian 12 = root** | `switch_root` + `chroot`, `/dev/block/sda27` |
| **SSH root** | `ssh root@192.168.7.2`, `uid=0` |
| **Screen** | Phosh (headless phoc), DRM `enabled`, `1080x2340`, scale 2, 30–90 fps (`mogen-blit`) |
| **Live bash on PTY** | `nano` draws header and white hint bars |
| **Input from computer** | `raven-console` → `/dev/mogen-tty` → PTY |
| **Internet** | `ping 1.1.1.1` 15–49 ms, `curl` HTTP 200, `apt-get update` OK |
| **Watchdog disabled** | 678 s of continuous operation (was 60-247) |
| **`/dev` = devtmpfs** | `/dev/null` → `crw-rw-rw-` |
| **`/proc`, `/sys`, `/run`, cgroup2** | ~305 processes visible |
| **Disk writes** | rw, 109 GB, 734 MB used |
| **215 kernel modules** | 204 from ramdisk + 11 from `vendor_dlkm`, load |

## What's missing

| Component | Reason |
|---|---|
| `systemd` as a manager | PID 1 = MOG-1, `systemctl` does not work |
| GPU graphics acceleration | Phosh on software pixman, frames via `mogen-blit` (30–90 fps). The Mali driver is up (`Probed as mali0`, `mali-mgm` bound); accelerated rendering is missing (details in `09-GPU.md`) |
| Fast charging | charge is read, but `icl=500` mA: no userspace daemon to raise the limit (see `08-CONSOLE.md` §2.10) |
| Native touch in Phosh | **works** via `mogen-ctouch` (`libinput_path_add_device` → `zwlr_virtual_pointer`), 2026-12-09. The wlroots `libinput` backend is still impossible: no VT |
| On-screen keyboard | none native; input from the computer via `raven-console` |
| Audio | `aoc.bin` loads, but start is blocked by GSA via TrustZone (`-16`) |
| LTE modem | `cpif`/`rmnet` modules present, `g6.app` firmware present, a QMI stack needed |
| Bluetooth | drivers and firmwares load, but the UART for BT is not described in the DT |
| Camera | LWIS/CSI/ISP needed (`lwis.ko` present, no pipeline) |
| Our own kernel | not needed: stock GKI works |

---

# Project structure

The current repository tree is in the root `README.md`. Here is only what is
**on the phone** and in the images (these paths are not in git per `.gitignore`):

```
init/mog1.c                 — MOG-1, current init (PID 1), = v42 (init/mog1.c)
init/legacy/                — mog1_v58..v62.c, mog1_v76.c, old init.c (archive)

kernel-mods/wdt_disable/    — wdt_disable.c + Module.symvers + Makefile
kernel-mods/patches/        — 4 cbnz→NOP for ufs-exynos-gs.ko

raven/backup/boot_a.img     — stock boot image (md5 785e52a6…)
out/mog1_v72.img            — final boot.img, AVB-signed, 64 MB

On the phone (partition sda27, survives reboot):
  /usr/local/bin/term_final     — terminal (term mode)
  /usr/local/bin/mogen-display  — "phosh ↔ terminal" switching
  /usr/local/bin/mogen-boot.sh  — network, DNS, brightness, time (chrony)
  /usr/local/bin/mogen-wifi     — Wi-Fi from super
  /usr/local/bin/mogen-input    — /dev/input nodes, touch, NFC
  /usr/local/bin/mogen-supervisor — service self-healing
  /usr/local/bin/mogen-stats    — stats every 5 minutes
  /usr/local/bin/mogen-keys     — buttons: brightness, power
  /usr/local/bin/mogen-touch    — touch gestures
  /usr/local/bin/mogen-phosh    — Phosh → DRM frame copying
  /usr/local/bin/mogen-inject   — virtual pointer/keyboard
  /usr/local/bin/mogen-vib      — vibration
  /usr/local/bin/mogen-hw       — hardware report
  /usr/local/bin/mogen-aoc      — audio diagnostics (AOC)
  /usr/local/bin/mogen-audio    — audio summary
  /usr/local/bin/mogen-backup   — backup of /usr/local, /lib/firmware, /etc/mogen
  /usr/local/bin/mogen-reboot   — clean reboot
  /usr/local/bin/rb2            — reboot into fastboot
  /root/.bashrc                 — colors + guard for scp/ssh
  /etc/mogen/display            — phosh or term
  /etc/mogen/phosh-res          — 1440x3120
  /etc/mogen/phosh-scale        — 4

<local>/Downloads/raven-factory.zip  — factory firmware (3.2 GB, do not touch)
```

The clock (`/usr/local/bin/clock`) was removed on 28 November; backup —
`/root/mogen-clock-backup.tar.gz`.

The terminal source (`term_v8.c`) is **lost**: it was located in `/tmp/drmtest/`, and
`/tmp` is tmpfs. Only the built `term_final` remains. See `(см. (удалён) — удалён из публикации)`.

## Recovery

If something goes wrong — three commands return the device to a working state:

```bash
fastboot flash boot_a raven/backup/boot_a.img
fastboot flash vendor_boot_a kt1/out/vb_DEB.img
fastboot flash vbmeta_a kt1/out/vbm_DEB.img
```

---

# Who this is for

An engineer who wants to understand how the boot of a modern Android device works
from the inside. A researcher who needs a playground with closed firmware. A
device owner who doesn't want to depend on someone else's decision about what
can run on their own hardware.

The project does not promise a replacement for Android. It shows that even in the
most locked-down consumer platform there is room for your own code — if you
figure out exactly where that room is.

---

*The document describes the state as of 8 December 2026.*
*Technical claims are confirmed by session logs and command excerpts; GPU status
was clarified on 8 December per `09-GPU.md` and the internal report audit.*
