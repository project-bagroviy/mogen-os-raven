# 12-BACKUPS.md — backups and rollback

> md5s verified on disk 2026-12-08 (boot_a, dtbo_a, vb_DEB, vbm_DEB); the
> previous values for vb_DEB and vbm_DEB were wrong and have been corrected. The
> files live outside the repository (`.gitignore`: `backup/`, `*.img`).

> [UPDATED 2026-12-10] Verifications added: 2026-12-09 21:45 — direct reads of
> the device partitions; 2026-12-10 — `/root/gl` backups. The section that
> (internal charter, not published) §2 calls "WARNING" is now called "CHECK 2026-12-09 21:45" (same
> information, renamed during verification).

## Partitions

| Partition | File | md5 | Size |
|---|---|---|---|
| `boot_a` | `raven/backup/boot_a.img` | `785e52a6535416ba93e3ca2aaf472a58` | 64 MB |
| `vendor_boot_a` | `kt1/out/vb_DEB.img` | `1a4fbafd25d1518bac8b44af3981d960` | 64 MB |
| `vbmeta_a` | `kt1/out/vbm_DEB.img` | `780f792cbdbfaf5cc01b114d09ce40a9` | 64 KB |
| `dtbo_a` | `raven/backup/dtbo_a.img` | `2874a82a5c93dc8ad5bf5e6bd51266df` | — |

> [UPDATED 2026-12-10] The `boot_a` row in the table is the **file**
> `raven/backup/boot_a.img`; by content it equals slot B (`sda21`, `785e52a6…`),
> not slot A. Details — "CHECK 2026-12-09 21:45" below.

### CHECK 2026-12-09 21:45 — direct md5 of all partitions from the device

`/dev/disk/by-partlabel` is absent on the device, `/dev/block/*` are only
symlinks to `sdaN`. Numbering was verified by size (`/sys/class/block/sdaN/size`)
and by md5, not by file name. Result of reading the partitions themselves:

```
sda10  2874a82a5c93dc8ad5bf5e6bd51266df    16 MiB   dtbo_a
sda18  2874a82a5c93dc8ad5bf5e6bd51266df    16 MiB   dtbo_b (identical to dtbo_a)
sda11  edccce583b7d54a38343aca184228ff4    64 MiB   vendor_boot_b
sda19  a17cbe84aca2b419ca977497fd40b305    64 MiB   vendor_boot_a  ← STOCK
sda21  785e52a6535416ba93e3ca2aaf472a58    64 MiB   boot_a         ← stock Google (KernelSU)
sda17  25fab419d0be198d1bccad625b236d95     1 MiB   boot_b (truncated header)
sda25  d41d8cd98f00b204e9800998ecf8427e     1 MiB   empty
sda14/15/16  64 KiB  vbmeta_a / vbmeta_system_a / vbmeta_vendor_a
sda22/23/24  64 KiB  vbmeta_b / vbmeta_system_b / vbmeta_vendor_b
sda26  16 662 528 sectors  super (8.1 GiB)
sda27  231 248 040 sectors userdata (110.3 GiB) — Debian lives here
```

[FACT 2026-12-10, captured by the lead] `/dev/disk/by-partlabel/` is absent on
the device — direct confirmation of the audit's F-09 ("no udev, `/dev` is
static"). Partition labels cannot be read from the device; sizes are only
visible by number: `sda21` = 131 072 sectors (64 MB), `sda19` = 131 072 (64 MB),
`sda20` = 409 600 (200 MB), `sda17` = 2 048 (1 MB).

`boot_a` (sda21) is byte-for-byte equal to the old `raven/backup/boot_a.img`
(`785e52a6…`) and is **not** equal to `8b8890d6fc2f31f77658e5e0308a9cac`.
The image with md5 `8b8890d6…` was **not found on any device partition** — so
the current `boot_a` is stock, not our MOG-1.

**Fresh backups captured 2026-12-09 19:23 and verified by double read:**

| File | md5 | Size |
|---|---|---|
| `/root/backup/sda21_bootA.img` (and a copy on the host) | `785e52a6535416ba93e3ca2aaf472a58` | 64 MiB |
| `/root/backup/sda17_bootB.img` (and a copy on the host) | `25fab419d0be198d1bccad625b236d95` | 1 MiB |

On the host: `<local>/mogen-backup-host/`.

> [CONTRADICTION, noted 2026-12-10; clarified by the lead's facts] (internal charter, not published) §2
> (GO-criteria) requires the reference `8b8890d6…` for `boot_a`, while the
> `sda21` captured on 2026-12-09 gave `785e52a6…` (stock Google). The active
> `boot_a` is not MOG-1; L3 for `boot_a` stays forbidden. But per the AVB
> analysis (below), signature verification is disabled (`flags = 2`) and there is
> no `boot` chain descriptor, so the `05-APPROACHES.md` configuration's
> operability does not require `boot_a` = MOG-1. Where exactly MOG-1 is placed
> is not established by these checks — the question is open.

### boot_a must NOT be changed (confirmed by document 03-BYPASS.md)

The Pixel bootloader does not accept our own `boot` either with `Flags:3`, or
with `Flags:2` plus a chain descriptor, or hash-only. Three schemes were tested
on 23 November — each caused a fallback to fastboot. The working layer for our
own code is `vendor_boot_a`, not `boot_a`.

> [FACT 2026-12-10, captured by the lead] The AVB analysis closes F-01 (read-only,
> L1; `avbtool` is not on the machine — the image was parsed with an AVB parser).
> Our image's `vbm_DEB.img` (65 536 B): AVB 1.0, `algorithm = 0 (NONE)`,
> `flags = 2` (the `VERIFICATION_DISABLED` bit set), `rollback_index = 0`,
> `rollback_index_location = 0`, release_string `avbtool 1.4.0`.
> In the descriptors: Property blocks (fingerprints
> `com.android.build.dtbo` / `vendor_boot` / `vendor_dlkm`) and **10 Hash
> descriptors** (sha256; image sizes 1 871 872, 12 288, 544 768, 90 112,
> 1 855 269, 278 528, 4 096 000, 49 152, 5 824 512, 38 809 600).
> **There is not a single chain descriptor (tag = 4)** — there is no `boot`
> chain in our `vbmeta` at all. The stock
> `known-good/raven-working/vbmeta_a.img`: also `algorithm = 0 (NONE)`,
> `flags = 2`, 0 chain descriptors.
>
> **Conclusion (F-01).** With `flags = 2` verification is disabled, and there is
> no `boot` chain descriptor in our `vbmeta` — so the claim in `03-BYPASS.md`
> ("the bootloader independently verifies the signature of the embedded `vbmeta`
> in `boot`") is **not confirmed**. This agrees with audit model H (E3) and
> explains why the `05-APPROACHES.md` configuration works. This is a fact about
> our image, not a complete theory of AVB.
> `getprop` is absent on the device (Debian, not Android) — checking Android
> properties is unavailable by design; instead `/proc/1/cmdline` = `/init`,
> `/proc/1/comm` = `init`.

## Additionally saved

| File | md5 |
|---|---|
| `raven/backup/efs_backup.img` | `180b2d87f927847608cd5d6715e692ed` |
| `raven/backup/efs.img` | `0ef7925b2c029a0c915d90c350f6b82a` |
| `raven/backup/modem_userdata.img` | `d1bca627be25f0b56a228bc2fe936944` |
| `raven/backup/persist.img` | `c7d376db7a2796a3f48d11c1ffaa0624` |
| `raven/backup/vbmeta_system_a.img` | `b82ab5e6dd46fead1d0b65d5803dfe11` |
| `raven/backup/vbmeta_vendor_a.img` | `e91a53761ee514c74389518df4a690e1` |

## Backups on the device: `/root/gl` (Mesa libraries, 10 December 2026)

Source: internal T-03 session reports (`-device-build`,
`-position-ok`, `-fragdraw`, `-fragment-draw`, `-build-trap`), not published.

### The working library

| File | md5 | What it is |
|---|---|---|
| `/root/gl/libgallium-26.3.0-devel.so` | `ab56350fb44037f339966782a203a446` | **current working** build (15:30, with the ShaderEnv fix; 26 206 720 B) |
| `/root/gl/libgallium-good-1328.bak` and the other `.bak`s | `9226f42463a607ce91d6ddc319e3ddbc` | **rollback reference** — the previous working build (26 172 048 B); this is exactly what was restored after each failed substitution |

[FACT] A successful test run without an md5 check guarantees nothing: only the
file with the right md5 is considered working. `/root/gl` also holds
`libEGL.so.1.0.0` (`e3b18acb…`, fix for returning the `MOGEN:`-logs).
[UPDATED 2026-12-10 15:55] As of 15:55 `/root/gl` holds the build with the
ShaderEnv fix — md5 `ab56350fb44037f339966782a203a446` (26 206 720 B); four
`.bak`s = `9226f424…` (26 172 048 B) — the rollback reference. Source:
(internal report, not published).

### Backup copies next to the working one (in `/root/gl`)

| File | Role |
|---|---|
| `libgallium-good-1328.bak` | copy of the working build |
| `libgallium-full-1309.so.bak` | **verified rollback source**: on 10 December `libgallium` was restored from it (md5 `9226f42463a607ce91d6ddc319e3ddbc`) |
| `libgallium-orig-1318.so.bak` | the original of the copy |
| `libgallium-cur.bak` | the current copy at the moment of the last substitution |

[FACT] Experimental builds are kept **alongside**, not instead of the working
one: `libgallium-new-s.so` (contains `FRAGDUMP`/`FRAGDRAW` diagnostics, 26 MB).

### The whole user layer

| File | Size | What's inside |
|---|---|---|
| `/root/hostess_backup_0933.tar` | 237 MB | `/etc/mogen`, `/etc/udev`, `/usr/local/bin`, `/usr/local/share/mogen-proto`, `/lib/firmware`, `/lib/modules`, `/root/gl` |

Separately: `/usr/local/bin/mogen-blit.real` — backup copy of the real
`mogen-blit` (md5 `cb9a1bb3…`), restored in place.

### The rule

**Before substituting a library — make a copy.** Rollback — return the backup
with the `cp` command (argument order `cp <backup> <restore target>`):

```
cp -a /root/gl/libgallium-full-1309.so.bak /root/gl/libgallium-26.3.0-devel.so
```

After substitution, check the md5 and that `gl_smoke` behaves as before
(P9 = 135/65536, `0x58`), not crashing at initialization. Full user-layer
restore — unpack `hostess_backup_0933.tar` into `/`.

[UPDATED 2026-12-10 15:55] The "P9 = 135/65536, `0x58`" reference belongs to the
rollback build `9226f424…`. For the current ShaderEnv-fixed build (`ab56350f…`)
the correct reference is **P9 = 190/65536, `0x58` does not occur**, the fragment
job is still `0x04 TERMINATED`.

### Verification 2026-12-10 15:30

Checked per the T-03 session reports (`-device-build`, `-position-ok`,
`-fragdraw`, `-fragment-draw`, `-build-trap`, `-session-summary`): the section
is complete, nothing was lost.

### Verification 2026-12-10 15:55

Added the `-shaderenv-offsets.md` report (the fifteenth of the day). New data:
the working library with the ShaderEnv fix — md5
`ab56350fb44037f339966782a203a446`, 26 206 720 B; the rollback reference
(`libgallium-good-1328.bak` and the other `.bak`s) —
`9226f42463a607ce91d6ddc319e3ddbc`, 26 172 048 B. The 26 206 720 B size is
confirmed by `ls -l` on the device; the previous 20.9 / 26.2 MB discrepancy
belongs to builds **before** the fix.

- the working `libgallium-26.3.0-devel.so` — md5 `9226f42463a607ce91d6ddc319e3ddbc`
  (after `strip --strip-debug`; the size differs in the reports: 20.9 MB in
  `-device-build.md` vs 26.2 MB in `-position-ok.md` — requires an `ls -l` check
  on the device);
- all four `.bak`s are in place: `libgallium-good-1328.bak`,
  `libgallium-full-1309.so.bak`, `libgallium-orig-1318.so.bak`,
  `libgallium-cur.bak`;
- `libgallium-new-s.so` (`FRAGDUMP`/`FRAGDRAW` diagnostics) lies **alongside**,
  not instead of the working one;
- `/root/hostess_backup_0933.tar` — 237 MB, the user layer;
- `mogen-blit.real` — backup copy of the real `mogen-blit`;
- the rollback rule above was verified in this session: on 10 December the
  library was restored precisely from `libgallium-full-1309.so.bak` (md5 matched).

[FACT] Separately: the thin archive `libpanfrost-v9.a` (2286 bytes) is **not** a
Mesa backup, but a build trap; it has no relation to the `/root/gl` backups,
analysis — `09-GPU.md` §8.6 and `11-BUILD.md` §7f.

---

## Rollback

```bash
./build/rollback.sh            # all three partitions
./build/rollback.sh --dry-run  # view the plan
./build/rollback.sh --boot-only
```

Manually:

```bash
fastboot flash boot_a         raven/backup/boot_a.img
fastboot flash vendor_boot_a  kt1/out/vb_DEB.img
fastboot flash vbmeta_a       kt1/out/vbm_DEB.img
```

## Factory firmware

`<local>/Downloads/raven-factory.zip` — 3.2 GB, full stock. **Do not touch** unless
necessary; it is the last line of recovery.

## The rule

Before **any** flash — verify the md5 of what you are flashing against this
table. After flashing — `build/verify-flash.sh`, because `OKAY` does not mean
"written".

---

*The table was verified against disk on 8 and 9 December 2026. The md5s for
`vb_DEB` and `vbm_DEB` were corrected: the previous values did not match the
files, although they had been recorded as verified on 7 December.*

> **[RESOLVED 2026-12-10 15:35, verified on the device]** Size after `strip`:
> the working library — **26 172 048 bytes (≈26.2 MB)**, md5
> `9226f42463a607ce91d6ddc319e3ddbc` (all four `.bak`s are identical).
> **20.9 MB (20 929 704)** — this is the first build variant (md5 `c3ae539b`,
> crashed with `Segmentation fault`), not part of the working chain.

> [FACT 2026-12-10, captured by the lead] Clarification to the block above: the
> working `/root/gl/libgallium-26.3.0-devel.so` at 15:30 — **26 206 720 B** (our
> 15:30 build, already with the ShaderEnv fix); the backups — **26 172 048 B**
> (md5 `9226f42463a607ce91d6ddc319e3ddbc`). 26 172 048 — the previous working
> build, 20.9 MB — the first crashing variant.

---

## [FACT 2026-12-12 18:21, captured by the lead from fastboot+Debian] FINAL verification of MOG-1 placement

Goal — close the audit HOLE (the real placement of MOG-1 is not established).

Captured in fastboot (`getvar current-slot: a`, has-slot boot/vendor_boot/vbmeta
= yes), then in Debian (root) the block partitions were checked:

| Partition | Device | Size | md5 | Contents |
|---|---|---|---|---|
| boot_a | `/dev/sda21` | 64 MiB | `785e52a6535416ba93e3ca2aaf472a58` | **stock Google Android 16 (BP3A.250905.014) + KernelSU** (`Hello, KernelSU!`, `kernelsu.ko`). NO MOG-1. |
| vendor_boot_a | `/dev/sda19` | 64 MiB | `a17cbe84aca2b419ca977497fd40b305` | **stock Android vendor_boot** (`VNDRBOOT`, Android init scripts). NO MOG-1. |
| sda17 | 1 MiB | — | not boot_b (boot_b should be 64 MiB) |

**CONCLUSION:** MOG-1 is **physically ABSENT** from both `boot_a` and
`vendor_boot_a`. Both versions of the docs ("boot.img → /init = MOG-1" and
"MOG-1 in vendor_boot as a recovery wrapper") **do NOT match the current
contents of the partitions**. The real placement of MOG-1 on the media remains
**not established** — as the audit recorded (HOLE 2). fastboot `fetch boot_a` is
blocked (restricted partition), so the only way to read is dd in Debian (root),
which is what was done.

Next step on this hole: find WHERE exactly MOG-1 is placed during "flashing"
(which image file is actually written and to which slot), re-checking the
build scripts.

---

## [CHECK 2026-12-13 01:29, Debian] Toolchain + vendor_boot_a structure

**Live PID 1 (MOG-1):**
- `exe` md5 = `fa3a742fc22bae87a4652cc87c307872`
- BuildID = `23ff79cffeb694b2b2318af4d9888aa6208163a6`
- **Toolchain = GCC (Debian 14.2.0-19) 14.2.0** (from `.comment` section) — version PINNED.

**vendor_boot_a (`/dev/sda19`, md5 `a17cbe84…`):**
- Signature `VNDRBOOT`, header version = 4 (`04 00 00 00`).
- Immediately after the header (offset 0x10) comes **bootconfig** (cmdline:
  `fips140.load_sequential=1 … bootconfig`), NOT the standard v4 fragment table.
- Inside there are `LZ4` markers (ramdisk LZ4-compressed), but the ramdisk is
  not at standard v4 placement.
- **Confirms**: vendor_boot_a structure is non-standard (bootconfig-without-table),
  so the exact MOG-1 load path remains unresolved — but toolchain and format
  markers are now pinned.

Battery at check time: 75%.

---

## fa3a742f reproducibility — reproduced bit-for-bit

Analysis 2026-12-13:
- Toolchain = **GCC (Debian 14.2.0-19) 14.2.0** (matches the host). `.text`
  matches `init/mog1.c` (= label `v42`).
- The USB-gadget MAC `a2:87:9b:1d:0e:01/02` — these are **locally-administered**
  addresses (our choice for ECM, not burned-in hardware MAC → NOT PII), restored
  in `init/mog1.c`.
- The only string difference of the live binary was: `v42 START` (live) vs
  `v76 START` (the code at the time); the `v42` label has been restored.
- The previous non-reproducibility causes are resolved: (1) the `p2` buffer had
  been widened `128→320` "just in case" and changed the stack offsets; (2) the
  `v42` label had been renamed to `v76` and changed a string literal.
- **Result: `init/mog1.c` (label `v42`) reproduces bit-for-bit** —
  md5 `fa3a742fc22bae87a4652cc87c307872`, matching the live build
  (`/proc/1/exe`). Code structure, strings, and toolchain version are PINNED.

## [HOLE 2 — progress 2026-12-13 01:55] Boot mechanism narrowed down

Verified in Debian (root):
- `cat /proc/cmdline` → **`root=/dev/ram0`** + `bootconfig`.
- `/proc/1/exe` → `/init` (inode 26808), `/proc/1/root` → `/dev/block/sda27` (Debian ext4).
- Search for the MOG-1 signature ("SMC watchdog" / "v42 START") in a full dump of
  `sda21` (boot_a) and `sda19` (vendor_boot_a) → **0 matches** (confirmed via `dd`+`strings`).

**Conclusion (refined):** boot goes `root=/dev/ram0` → initramfs in RAM → `/init`=MOG-1
(PID 1) → mounts sda27 (Debian). BUT the initramfs with MOG-1 **is absent from boot_a
and vendor_boot_a** (both are stock Android 16 + KernelSU). Therefore the initramfs is
either embedded in the kernel image (CONFIG_INITRAMFS_SOURCE), or resides in an
unchecked slot/logical volume (super). Exact location — open question (full
chain-of-boot reverse-engineering is a separate task).

## [HOLE 2 — exhaustive reverse 2026-12-13 02:50] MOG-1 not found in any boot partition

Full unpack of ALL boot images (dd + md5 + lz4 + cpio):
- `boot_a` (sda21) = KernelSU **ksuinit** (init d66d6c41, 603 008 B) — NOT MOG-1.
- `boot_b` (sda1, 64 MB) = **erased** (all zeroes, md5 154143ab).
- `boot_b` small (sda17, 1 MB, v3, kernel+AVB without ramdisk).
- `vendor_boot_a` (sda19) and `vendor_boot_b` (sda11) = VNDRBOOT v4: default-ramdisk (stock)
  + recovery-ramdisk (LZ4@0x18bcc92, 21.5 MB, stock recovery libs). MOG-1 NOT there.
- `system_a` (super, src_lba=2048) = stock AOSP init 598 008 (e96f4b43) + init.real 3 448 944.
  `system_b` (src_lba=11780096, COW/snapshot) = no init.
- Search for "MOGEN0001"/"MOG-1 Debian" across sda1..sda21 → **only in live /proc/1/exe**,
  0 plaintext matches on disk.

**Chain (confirmed):** bootloader(slot_a, recovery, root=/dev/ram0) → kernel
6.1.134-android14-11-g66e758f7d0c0 → initramfs `/init`=MOG-1(fa3a742f) → switch_root into
Debian(/dev/sda27) → systemd → mogen-boot.sh. /proc/modules has no kernelsu — ksuinit from
boot_a did NOT run in this boot (MOGEN modules loaded instead).

**Remaining (honest):** the physical location of the MOG-1 initramfs was NOT found on any
partition. All boot images were unpacked and contain no MOG-1. Candidates (unchecked without
a reboot): (1) ABL loads initrd from bootloader stages bl1/pbl/abl (sdb/sdc/sdd, 32 MB, no
/dev nodes); (2) MOGEN injects a boot image at reboot (mogen-reboot + /root/backup/mog1-live-fa3a742f);
(3) a separate init_boot/medium invisible from Linux. Next step — at live boot find where
ABL reads the initrd from (getvar / sys/firmware), or unpack sdb/sdc/sdd.
