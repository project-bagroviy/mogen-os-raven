# MOGEN OS on Raven Powered by MOG-1
### Project Bagroviy. Pixel 6 Pro

> The document was prepared by an autonomous research agent and checked against
> a reviewer. All facts, except those marked "hypothesis"/"needs verification",
> are backed by commands and output in `PROJECT_STATUS.md`. Nothing new was
> flashed while preparing this document. The device should be on the working
> KT11c image.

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
>
> Full breakdown: **`07-BREAKTHROUGH.md`**

---

# The path to PID 1: passed (27 November 2026)

> **Result:** MOG-1 is executed by the kernel first. `/proc/1/comm` → `init`.
> No Android. Debian 12 is the root. SSH works.

```
PID 1 = init (our C init, 664 KB)
Debian 12 (bookworm), 109 GB
~305 processes · 8 CPU · 11.2 GB RAM
uptime 678+ seconds without resets
ssh root@192.168.7.2
```

---

# How it works

## Boot path: established

The general mechanism is unchanged: the kernel executes the first userspace
process from the ramdisk and hands it PID 1 unconditionally. What exactly sits in
the ramdisk on the current device is a separate question; the partition check
below answers it.

### Established

| Item | Fact |
|---|---|
| `boot_a` = `/dev/sda13`, 64 MiB | **holds MOG-1** ("ANDROID!" header v4 boot image, md5 `8b8890d6fc2f31f77658e5e0308a9cac`). LZ4-compressed initramfs at `0xFC8000`; the unpacked init equals byte-for-byte the live `/proc/1/exe` (MOG-1). |
| `boot_b` (spare) = `/dev/sda21`, 64 MiB | **stock Google + KernelSU** (md5 `785e52a6535416ba93e3ca2aaf472a58`). `kernel` 16 539 882 B + `ramdisk` 497 900 B, in the ramdisk Android/KernelSU `init` **603 008** B + `kernelsu.ko` + `ksu_config`. **NO MOG-1.** |
| `vendor_boot_a` = `/dev/sda19`, 64 MiB | **stock** (md5 `a17cbe84aca2b419ca977497fd40b305`). `vendor_ramdisk` 32 423 742 B, `dtb` 535 818 B, `bootconfig` 108 B. **MOG-1 not identified.** |
| `boot_b` = `/dev/sda17`, 1 MiB | `ANDROID!` hv3, `kernel` 789 952 B, `ramdisk` **0**. NO MOG-1. |
| MOG-1 runs as PID 1 | captured: `/proc/1/comm` → `init`, `/proc/1/exe` dumped to `mog1-live` (md5 `fa3a742fc22bae87a4652cc87c307872`, 663 712 B) |
| Debian on `sda27` | userdata, 110.3 GiB — Debian is placed here |

### Established (supplemented and corrected 2026-12-13)

The exact mechanism by which the ramdisk with MOG-1 gets into RAM is
**established**: MOG-1 sits in `boot_a` = `/dev/sda13` (LZ4-compressed initramfs
at `0xFC8000`), the kernel unpacks it into `/dev/ram0` and runs `/init`=MOG-1.
The previous record "none of the checked partitions contains MOG-1" was an error:
`sda21` (which is `boot_b`, the spare) was checked, not the active `sda13`.
Details — `12-BACKUPS.md`, the closing "CHAIN CLOSED" section.

The diagram "GKI 6.1.134 kernel → boot.img ramdisk → /init → MOG-1 = PID 1"
describes the **mechanism** of handing over PID 1, applicable to any ramdisk; it
does not assert that MOG-1 sits specifically in the `boot_a` of the current
device.

## How to capture MOG-1 (and where it sits on disk)

MOG-1 runs as PID 1, and its source on disk is `boot_a` = `/dev/sda13`
(LZ4 initramfs at `0xFC8000`). The live process is captured directly through the
process image:

```bash
cat /proc/1/exe > mog1-live
md5sum mog1-live     # fa3a742fc22bae87a4652cc87c307872, 663 712 bytes
file mog1-live       # ELF 64-bit ARM aarch64, statically linked, stripped
```

Copy: `init/mog1-live-fa3a742f` in the repository, description —
`init/MOG1-LIVE-README.md`. This is the **verified working** binary (the system
stayed up 4+ hours), and it **matches bit-for-bit** the `init/mog1` build (md5
`fa3a742f…`) — details in `01-MANIFEST.md`, section "What MOG-1 is".

## What MOG-1 does

```
1. mknod /dev/{null,zero,random,kmsg,console,tty}
2. mount /proc, /sys, configfs
3. finit_module(/wdt_disable.ko)          ← FIRST, before the watchdog resets
     └─ SMC 0x82000504 ×4 → APC Watchdog masked in the PMU
4. USB gadget via configfs → usb0 192.168.7.2/24
5. finit_module(modules, among them ufs-exynos-gs — patched against FMP panic)
     └─ UFS comes up, /dev/block/sda* appears
6. mount sda3 (misc) → log channel
7. mount sda27 (Debian) → /newroot
8. switch_root: chdir /newroot, mount . / MS_MOVE, chroot .
9. mount proc/sys/devtmpfs/run/devpts/shm/cgroup2 again
10. fork → /usr/local/bin/mogen-boot.sh   (route, DNS, chronyd)
11. fork → /usr/local/bin/mogen-display boot   (phosh or term)
12. fork → execve(/usr/sbin/sshd -D -e)
13. loop: feed the watchdog, waitpid, sleep 3
```

## Image requirements

| Requirement | Value | Why |
|---|---|---|
| AVB footer | `add_hash_footer`, sha256 | without it the bootloader rejects within seconds |
| Size | exactly 67108864 (64 MB) | the size of the boot partition |
| `header_version` | 4 | GKI format |
| `misc` | cleared | the `bootonce-bootloader` flag sends it to fastboot |

---

# What had to be solved

## Barrier: APC Watchdog (the main one)

A watchdog in BL31 (EL3) resets after 60–247 seconds. 8 userspace methods did
not help: feeding `/dev/watchdog`, `watchdogd`, major/minor enumeration, sysfs,
module patching, `soft_noboot=1`.

**Cause:** the PMU registers are closed by TZASC. The stock driver writes to
them via SMC into EL3, not via `writel`.

**Solution:** reverse-engineering `exynos-pd_el3.ko` gave the SMC ID
`0x82000504`. Reverse-engineering `s3c2410_wdt.ko` gave the registers.
`wdt_disable.ko` masks the reset:

```c
arm_smccc_smc(0x82000504, 0x17461244, 2, BIT(2), BIT(2), ...);  // CL0
arm_smccc_smc(0x82000504, 0x17461444, 2, BIT(2), BIT(2), ...);  // CL1
arm_smccc_smc(0x82000504, 0x17461220, 2, BIT(8), 0, ...);       // CL0 counter
arm_smccc_smc(0x82000504, 0x17461420, 2, BIT(7), 0, ...);       // CL1 counter
```

**Result:** 678 seconds and growing (was 60-247). Source — `PROJECT_STATUS.md`:
"MOG-1 as PID 1 lives 11+ minutes WITHOUT RESET".

## Barrier: modules did not load

`finit_module` returned an error. Cause: the stock GKI has
`CONFIG_MODVERSIONS=y`. A module without a CRC table is rejected.

**Solution:** extract 13 CRCs from the `__versions` section of the stock `.ko`
→ `Module.symvers` (5 fields, namespace required) → rebuild the module.

## Barrier: FMP panic

`ufs-exynos-gs.ko` called `panic("FMP self test failed")` at probe. Google
anti-tamper. `use_hw_keys=false` does not help.

**Solution:** the disassembler found 4 conditional jumps to panic. Replaced with
`NOP`:
```
0xa00c, 0x29d0, 0x29dc, 0x2a1c → 0xd503201f
```
`bl panic` untouched (otherwise a relocation would turn a NOP into BRK → Oops).

## Barrier: Debian did not mount

`/sbin/init` is an absolute symlink to `/lib/systemd/systemd`. Before `chroot`
it resolves into the initramfs root, not `/newroot`, so the check
`access("/newroot/sbin/init")` returns -1 even though the file exists on disk.

**Solution:** check existence by the real path inside `/newroot` —
`access("/newroot/lib/systemd/systemd", ...)` — and use the same checks
(`etc`) as the "Debian is in place" signal before doing `switch_root`.

> The check is needed for **diagnostics** only. MOG-1 does not run `systemd`
> itself: PID 1 stays ours, and `sshd`, `mogen-boot.sh`, and `mogen-display` are
> forked directly. The symlink here is a measurement trap, not a launch path.

## Barrier: sshd exited after one connection

`sshd -D -e -d` — the `-d` (debug) flag handles one connection and exits.

**Solution:** remove `-d`.

## Barrier: /proc empty

Mounting `/newroot/proc` before `MS_MOVE` did not survive `switch_root`.

**Solution:** mount again inside the `chroot`.

---

# Predictions vs facts

| # | Previous prediction | Fact |
|---|---|---|
| 1 | "diagnostics via `/init` + handover, 60–70%" | NO, the symlink is overlaid by the ramdisk |
| 2 | "incremental A→B, 70–80%" | partially, via a different path |
| 3 | "full MOG-1 without handover, 10–15%" | **works** |
| 4 | "system/super partition, 10–20%" | NO, not needed |
| 5 | **"own `boot.img`, <5%"** | **historically this path did yield PID 1** (see "Boot path" above) |

The "<5%" probability estimate for the own-ramdisk approach was too low: placing
MOG-1 in the ramdisk was the path that led to a clean PID 1. The current contents
of the `boot_a` partition (`/dev/sda13`, holds MOG-1) are described in the "Boot
path" section above.

---

# What remains

| Task | Status |
|---|---|
| `systemd` as service manager | NO, MOG-1 is PID 1 itself, services are forked directly |
| Terminal on the phone screen | works (DRM/KMS + PTY + ANSI), `term` mode |
| **Graphical environment (Phosh)** | works: headless `phoc` → screencopy → `mogen-blit` → DRM, 30–90 fps, scale 2 |
| Internet | Wi-Fi primary (`wlan0`), USB-NAT fallback; `apt` works |
| Wi-Fi of the phone itself | `wpa_state=COMPLETED`, 192.168.0.103 |
| Input from the phone | touch is read, gestures work; touches in Phosh work via `mogen-ctouch` (2026-12-09), native wlroots backend impossible — no VT ([UPDATED 2026-12-10], `13-DEVICES.md`) |
| On-screen keyboard | NO, none native; input from the computer or `zwp_virtual_keyboard_v1` |
| Audio | NO, blocked by AOC GSA authentication via TrustZone |
| LTE modem | NO, a QMI stack is needed |
| Camera | NO, LWIS/CSI/ISP are needed |
| GPU (Mali-G78) | driver up (`Probed as mali0`, `mali-mgm` bound, `OPP table not found` resolved); no application acceleration. [UPDATED 2026-12-10 15:55] the kbase path is built: context and draw exist; `0x58` was on slot 1 (vertex/tiler) and is gone after the ShaderEnv fix, the fragment job is `0x04 TERMINATED`, no frame (P9 = 190/65536) — `09-GPU.md` §8.6 |
| Charging | fully read, but `icl=500` mA — there is no daemon to raise the limit |

Full technical breakdown: **`07-BREAKTHROUGH.md`**.
Screen, Phosh and network: **`08-CONSOLE.md`**.

---

*Created 27 November 2026, verified against the device 7 December 2026, clarified
8 December 2026. [UPDATED 2026-12-10] Clarified Phosh (`mogen-blit`, 30–90 fps),
input (`mogen-ctouch`), and GPU (`0x58` on slot 1 fixed, fragment — `0x04
TERMINATED`, no frame). Describes the working state.*
