# MOGEN OS on Raven Powered by MOG-1
### Project Bagroviy. Pixel 6 Pro

> The document was prepared by an autonomous agent. All facts are backed by
> commands and their output, recorded in `PROJECT_STATUS.md`. Claims marked
> "hypothesis" require verification.

---

# BREAKTHROUGH: MOG-1 = PID 1 WITH DEBIAN. GOAL REACHED

> **27 November 2026, 16:53.** Nine barriers defeated in a single session.
> MOG-1 (our C init) runs as PID 1. No Android. Debian 12 is the real root.
> SSH with root access works.

---

# Evidence

```bash
ssh -i $SSH_KEY root@192.168.7.2
```

```
===SSH_OK===
Debian GNU/Linux 12 (bookworm)
PID 1 = init                              ← our MOG-1
uid=0(root)  groups=0(root)
8 CPU · 11.2 GB RAM · 109 GB disk (sda27)
~305 processes
kernel 6.1.134-android14-11-g66e758f7d0c0-ab13748739
uptime 474+ seconds without resets
```

---

# Nine barriers: complete solution map

| # | Barrier | Symptom | Solution | Where |
|---|---|---|---|---|
| 1 | AVB signature | instant fastboot | `avbtool add_hash_footer --partition_size 67108864` | `03-BYPASS.md` |
| 2 | `bootonce-bootloader` | bootloader won't boot | `fastboot erase misc` | §2 |
| 3 | **APC Watchdog** | reset after 60–247 s | **SMC `0x82000504`** | §3 |
| 4 | Modules didn't load | `finit_module` fail | CRC from `__versions` | §4 |
| 5 | **FMP panic** | `KP: FMP self test failed` | **4 `cbnz→NOP` patches** | §5 |
| 6 | UFS didn't come up | no `sda` | patched `ufs-exynos-gs.ko` | §5 |
| 7 | `/sbin/init` not visible | `access() = -1` | absolute symlink → `/lib/systemd/systemd` | §6 |
| 8 | sshd crashed | 1 connection and done | remove the `-d` flag | §7 |
| 9 | `/proc` empty | 0 processes | mount AFTER chroot | §8 |

---

# §1. AVB signature is mandatory

`mkbootimg` builds an image without an AVB footer. The bootloader rejects it,
and the device instantly returns to fastboot. This was mistaken for "init
crashed" — hence 36 blind versions.

**Solution:**
```bash
avbtool add_hash_footer --image boot.img --partition_name boot \
  --partition_size 67108864 --hash_algorithm sha256
```

The bootloader is unlocked (`verifiedbootstate=orange`), the Google signature is
not needed. The GKI kernel accepts our `boot.img` with our own init.

---

# §2. The `bootonce-bootloader` flag in misc

The `misc` partition (sda3, 1 MB) holds the Bootloader Control Block. If the
`bootonce-bootloader` flag remains there, the bootloader goes to fastboot
without trying to boot.

**Solution:** `fastboot erase misc` before every flash.

**Side benefit:** `misc` became an observation channel (see §9).

---

# §3. APC Watchdog defeated via EL3 SMC

## Problem

```
reset message: APC Watchdog Early
RST_STAT: 0x1 - CLUSTER0_NONCPU_WDTRESET
Reboot reason: 0xcbea
```

The CPU cluster watchdog is armed in BL31 (Trusted Firmware, EL3) before
userspace. It fires after 60–247 seconds. 8 userspace methods did not help:
feeding `/dev/watchdog`, `watchdogd`, major/minor enumeration, sysfs, module
patching.

## Reverse: how access works

**Key file:** `exynos-pd_el3.ko`. Disassembly of the `rmw_priv_reg` function:

```asm
rmw_priv_reg:
  234: mov  w0, #0x504
  254: movk w0, #0x8200, lsl #16   → x0 = 0x82000504   ← SMC FUNCTION ID
  258: mov  x1, x8                 → x1 = register address
  25c: mov  w2, #0x2               → x2 = 2 (read-modify-write)
  238: mov  w3, w1                 → x3 = mask
  23c: mov  w4, w2                 → x4 = value
  bl   __arm_smccc_smc             → SMC into EL3/TrustZone
```

**Direct `ioremap+writel` into the PMU is a dead end:** the registers are
closed by TZASC, access is only via SMC.

## Reverse: PMU registers

From the `drv_data_gs101_cl0` / `drv_data_gs101_cl1` symbols in `s3c2410_wdt.ko`:

```
Complete structure (64 bytes):
  offset  8: mask_bit       = 2        (both clusters)
  offset 12: cnt_en_bit     = 8 (CL0) / 7 (CL1)   ← different!
  offset 16: rst_stat_reg   = 0x3B44
  offset 24: mask_reset_reg = 0x1244 (CL0) / 0x1444 (CL1)
  offset 28: cnt_en_reg     = 0x1220 (CL0) / 0x1420 (CL1)
  offset 32: quirks         = 0x1F (all 5 PMU quirks)
```

PMU base `0x17460000` — from the Device Tree `/exynos-pmu` node `reg`.

The values were checked against the public source `drivers/watchdog/s3c2410_wdt.c`:
`EXYNOS850_CLUSTER0_NONCPU_INT_EN = 0x1244`, `NONCPU_OUT = 0x1220` — they match.

## Solution: `wdt_disable.ko`

```c
#define SMC_RMW_PRIV_REG   0x82000504UL
#define PMU_BASE           0x17460000

arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1244, 2, BIT(2), BIT(2), ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1444, 2, BIT(2), BIT(2), ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1220, 2, BIT(8), 0, ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1420, 2, BIT(7), 0, ...);
```

`mask_reset_inv=true` for gs101 → writing `BIT(2)` into `NONCPU_INT_EN`
**masks the WDT reset**. Counting down is via `NONCPU_OUT`.

**Result:** MOG-1 lives 11+ minutes (678 seconds, measured with a stopwatch;
source — `PROJECT_STATUS.md`). The watchdog no longer resets the system.

---

# §4. Module loading: CRC from stock .ko

## Problem

`finit_module` for the built module returned an error. Cause: the stock GKI
kernel has **`CONFIG_MODVERSIONS=y`**. A module without a CRC table is rejected.

## Solution: extract CRC from stock modules

The CRCs are stored in the `__versions` section of each `.ko`:

```
0xea759d7f  module_layout
0x92997ed8  _printk
0xf93aae46  __arm_smccc_smc
0xc2c193d2  __stack_chk_fail
0x40863ba1  ioremap_prot
0xedc03953  iounmap
0xf9a482f9  msleep
0xf1e046cc  panic
0xaf56600a  arm64_use_ng_mappings
0x6b722180  log_read_mmio
0x0c1a5ee3  log_post_read_mmio
0xc905402b  log_write_mmio
0xfa4d3c24  log_post_write_mmio
```

Written into `Module.symvers`. **Critical format nuance:** modpost requires
**5 fields** (the last — namespace, may be empty):

```
0xea759d7f<TAB>module_layout<TAB>vmlinux<TAB>EXPORT_SYMBOL<TAB>
```

After this the module builds with a correct `__versions` and loads.

---

# §5. FMP panic defeated with a patch

## Problem

```
reset message: KP: FMP self test failed
Reboot reason: 0xbaba - Kernel PANIC
```

`ufs-exynos-gs.ko` calls `panic("FMP self test failed")` at probe. This is
Google anti-tamper: the FIPS metadata is tied to verified boot. The parameter
`use_hw_keys=false` **does not help** — the check still fails.

## Two panic sites

The disassembler found **four** conditional jumps to panic:

```asm
exynos_ufs_swkeys_fips_self_test:
  a008: bl   ufs_pixel_fips_verify
  a00c: cbnz w0, a01c        ← patch 1
  a01c: ... bl panic

pixel_ufs_ise_self_test:
  29d0: cbnz x8, 2a48        ← patch 2
  29d8: bl   ufs_pixel_fips_verify
  29dc: cbnz w0, 2a54        ← patch 3 (this is the FMP!)
  2a14: bl   __arm_smccc_smc
  2a1c: cbnz x8, 2a60        ← patch 4
```

## Solution: replace `cbnz` with `NOP`

```
0xa00c: 0x35000080 → 0xd503201f
0x29d0: 0xb50003c8 → 0xd503201f
0x29dc: 0x350003c0 → 0xd503201f
0x2a1c: 0xb5000228 → 0xd503201f
```

**Critically important:** patch the `cbnz` itself, NOT the `bl panic`
instructions (0x2a50, 0x2a5c, 0x2a68). `cbnz` has no relocations — the
replacement is safe. If you touch `bl panic`, the kernel applies the
`R_AARCH64_CALL26` relocation on top of the `NOP` and turns it into `BRK` →
Oops — Undefined instruction.

**Result:** the UFS modules load cleanly, `sda` appears.

---

# §6. `/sbin/init` — the absolute symlink trap

## Problem

```
DIAG: sbin=0  init=-1  systemd=0  etc=0
```

`/sbin/init` exists, but `access("/newroot/sbin/init")` returns -1.

**Cause:** `/sbin/init` is an absolute symlink to `/lib/systemd/systemd`.
Before `chroot` it resolves into the initramfs root, not `/newroot`.

## Solution

Check existence by the real path inside `/newroot`:
```c
int a3 = access("/newroot/lib/systemd/systemd", F_OK);   // diagnostics
if (a3 == 0) {
    /* Debian is mounted — switch_root is allowed */
}
```

> **Clarification.** In the original edition of the document there was an
> `execve("/lib/systemd/systemd", ...)` here. **There is no such call in the
> code.** `mog1.c` calls `execve` only for `/bin/sh` (mogen-boot.sh,
> mogen-display) and `/usr/sbin/sshd`. The `access()` check is a "Debian is in
> place" signal, not a launch path. PID 1 stays MOG-1 forever; `systemd` is not
> executed at all. See `06-PID1-PATH.md`, the same barrier.

---

# §7. sshd: the `-d` flag handles ONE connection

## Symptom

SSH worked exactly once, then `Connection refused`.

## Cause

`sshd -D -e -d` — the `-d` (debug mode) flag makes sshd handle one connection
and exit.

## Solution

```
ExecStart=/usr/sbin/sshd -D -e     ← without -d
```

---

# §8. `/proc` must be mounted AFTER chroot

## Symptom

SSH works, but `/proc` is empty: 0 processes, no `/proc/1/comm`, `ps` fails.

## Cause

Mounting `/newroot/proc` before `MS_MOVE` does not survive `switch_root`.

## Solution

Mount again inside the chroot:

```c
chroot(".");
mount("proc",  "/proc",  "proc",  0, NULL);
mount("sysfs", "/sys",   "sysfs", 0, NULL);
mount("tmpfs", "/run",   "tmpfs", 0, "mode=755");
mount("devpts","/dev/pts","devpts",0, "mode=620,ptmxmode=666");
mount("tmpfs", "/dev/shm","tmpfs", 0, "mode=1777");
mount("cgroup2","/sys/fs/cgroup","cgroup2",0,NULL);
```

**Result:** ~305 processes, `/proc/1/comm = init`, full functionality.

---

# §9. Observation channel: misc (sda3)

36 versions failed due to **blindness**. Channels:

| Channel | Status |
|---|---|
| pstore/ramoops | NO, empty (hardware reset erases RAM) |
| `fastboot oem dmesg` | only the LK log, not the kernel |
| reboot reason | NO, doesn't arrive without BCB/UFS |
| `/dev/kmsg` | lost on reset |
| **misc (sda3, 8:3)** | **works if UFS is up** |

**Key detail:** `sda1–sda13` have major **8**, while `sda26–sda27` have major
**259**. `mknod("/dev/block/sda3", S_IFBLK, makedev(8,3))`.

**The log is written to the tail of misc** (offset 960 KB), read from recovery:
```bash
dd if=/dev/block/sda3 bs=512 skip=1920 count=200 | strings
```

This gave precise diagnoses for §5–§8.

---

# Final architecture

```
PBL → bootloader → AVB (orange) → GKI 6.1.134 kernel
                                     ↓
                          boot.img → MOG-1 (C init)
                                     ↓ PID 1
                          1. mknod /dev, mount proc/sys, configfs
                          2. wdt_disable.ko → SMC 0x82000504 → watchdog masked
                             ↑ FIRST: otherwise a reset before UFS comes up
                          3. USB gadget → usb0 192.168.7.2/24
                          4. finit_module (modules, among them patched ufs-exynos-gs)
                          5. mount sda3 → log to misc
                          6. mount sda27 → Debian
                          7. copy term_final into Debian
                          8. switch_root + chroot
                          9. post-chroot mounts (+ devtmpfs on /dev)
                         10. mogen-boot.sh → route, DNS, chronyd (time)
                         11. mogen-display boot → CLOCK or TERMINAL on screen
                         12. fork sshd -D -e
                         13. loop: feed the watchdog, wait
                                     ↓
                          Debian 12 (PID 1 = MOG-1)
                                     ↓
        phone screen: Phosh (30-90 fps, mogen-blit) or bash terminal  +  SSH root@192.168.7.2
                                     ↓
                        internet via laptop NAT
```

**Android is completely absent.** No intermediate layers.

---

# Artifacts

```
mog1_v72.img       AVB-signed, 64 MB, md5 d42f566518c0e67ee31804d8044acb8b
mog1_v71           md5 7eaa38f2c514e4c51c317f149a0d7074
                   (build from mog1.c; on the device 2026-12-10 a DIFFERENT
                    build was running — md5 fa3a742fc22bae87a4652cc87c307872,
                    captured from /proc/1/exe, in init/mog1-live-fa3a742f)
clock              md5 not verified: the claimed af3db7bb... was not found in
                   any file; the ramdisk holds build e86c425552fd84b5bf1bb4941fece84b
                   (clock removed 28 November, backup in /root/mogen-clock-backup.tar.gz)
term_final         md5 cdfeb55a891c97987ac24a50a812c9c5 (terminal, PTY + ANSI)
wdt_disable.ko     md5 916148be1fcc599435450abe158e3db0
ufs-exynos-gs.ko   md5 4eff58aefdc46054e90c033925515f7f (patched)
```

Recovery: `raven/backup/boot_a.img` + `kt1/out/vb_DEB.img` + `vbm_DEB.img`.

> [CONTRADICTION 2026-12-10] `raven/backup/boot_a.img` is, by content, **slot B**
> (md5 `785e52a6…`), not our system: restoring from it returns Android/KernelSU,
> not MOG-1. See `12-BACKUPS.md`, section "CHECK 2026-12-09 21:45".

---

*The document describes the 27 November 2026 breakthrough (MOG-1 = PID 1).
Historical artifact md5s were verified 8 December 2026: `mog1_v72.img`,
`term_final`, `wdt_disable.ko`, `ufs-exynos-gs.ko` matched; the `clock` md5
could not be verified (the build was rebuilt, there is no file with the claimed
checksum).*
