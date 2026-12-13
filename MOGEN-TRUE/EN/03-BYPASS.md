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
> This document describes **history**. Current state:
>
> | Achievement | Status |
> |---|---|
> | **MOG-1 = PID 1** | **works, no Android** |
> | **Debian 12 = real root** | `PID1=init`, ~305 processes, 109 GB |
> | **SSH root** | `ssh root@192.168.7.2` |
> | **APC Watchdog** | **defeated via SMC `0x82000504` (EL3)** |
> | **FMP panic** | defeated (4 `cbnz→NOP` patches) |
> | Modules | load (CRC from `__versions` of stock .ko) |
> | USB gadget | `18d1:4ee7` → `MOG-1 Debian` |
> | Bootloader unlocked | `verifiedbootstate=orange` |
>
> Full breakdown of the nine barriers: **`07-BREAKTHROUGH.md`**

---

# Protection bypass: the current method

This document describes how to get our own code to run in the boot chain of a
Google Pixel 6 Pro (`raven`) with an unlocked bootloader **without Google's
private key** and **without rebuilding the kernel**.

This document replaces `AVB-BYPASS-METHOD-RU.md` from 19 November 2026. Some
conclusions of that document were checked and turned out wrong — below is what
specifically changed.

---

# Status relative to the previous version

| Claim from 19 November | Status | What is actually true |
|---|---|---|
| `vendor_boot` protected only by a hash, no RSA | **correct** | `Algorithm: NONE`, `Authentication Block: 0 bytes` |
| Factory `boot.img` has no ramdisk | **correct** | `ramdisk: 0 bytes`, the whole initramfs is in `vendor_boot` |
| `vendor_boot` consists of two fragments | **correct** | `0x1 (platform)` + `0x3 (dlkm)` |
| `--vendor_ramdisk_fragment` goes last in the group | **correct** | otherwise `mkbootimg` creates an empty file |
| `add_hash_footer` without `--key` for `vendor_boot` | **correct** | `sha256(salt ‖ data)` suffices |
| `vbmeta` built from a single `vendor_boot` descriptor | **incorrect** | the **full chain** from the stock `vbmeta` is needed, otherwise `boot` is marked broken |
| `--disable-verification` removes the `boot` check | **incorrect** | the check remains; only the `verifyerrorpart` field changes, via which the bootloader **reports** the error |
| The service in `init.recovery.rc` starts via `on init` | **incorrect** | recovery-init does not register `service` blocks from this file at all |
| `avbtool` 1.3.0 | outdated | 1.4.0 is used |
| SELinux not mentioned | **omitted** | without a policy patch the console is physically impossible |

Three errors from this list cost several hours of blind flashing — each was
discovered via a boot failure, not by reading documentation.

---

# Part 1. Three levels of AVB

Android Verified Boot checks three things in sequence.

## Level 1: `vbmeta`

The main manifest of the `vbmeta` partition. Contains descriptors and is signed
with Google's **RSA4096 key**:

```
Algorithm:   SHA256_RSA4096
Public key:  5f9cdcb2a3e84c93eb031529eb7b3a05b1887861
```

Cannot be forged — there is no private key.

## Level 2: Chain Partition for `boot`

Inside `vbmeta` lies a *Chain Partition descriptor*:

```
Chain Partition descriptor:
  Partition Name:          boot
  Rollback Index Location: 2
  Public key (sha1):       5f9cdcb2a3e84c93eb031529eb7b3a05b1887861
```

This means: "check the `boot` partition by its **own** embedded vbmeta, with this
key". The bootloader goes into `boot.img`, reads the `AVBf` footer in the last 64
bytes, takes the vbmeta from there, and verifies the signature with Google's key.

## Level 3: Hash descriptor for `vendor_boot`

For the remaining partitions — only a hash:

```
Hash descriptor:
  Partition Name:        vendor_boot
  Hash Algorithm:        sha256
  Salt:                  6cbae9cb3fd8cb5ad101705697130d43a29a41557a1237251c54b2ef0438e5ba
  Digest:                f79ef2d549126fc1d25ebc7916ef5813f6b9e2ea06ef2d35f10ee4981006ea6a
```

## Why `orange` is not a refusal

The bootloader is unlocked, `verifiedbootstate: orange`. In this state, on an
invalid `vbmeta` signature it **does not refuse to boot**, but goes into
fallback-recovery, after writing to the BCB:

```
ro.boot.bootreason:        [reboot,recovery]
ro.boot.verifiedbootstate: [orange]
ro.boot.verifiedbooterror: [ERROR_VERIFICATION]
ro.boot.verifyerrorpart:   [boot]
```

This mechanism is what makes the whole method possible.

---

# Part 2. What is open and what is closed

## `vendor_boot` — open

Verification of the factory image:

```
$ avbtool info_image --image vendor_boot.img
Algorithm:            NONE
Authentication Block: 0 bytes
Auxiliary Block:      ...
Original image size:  32 968 704
```

**No RSA.** It suffices to compute the hash and put it into our own `vbmeta`.

## `boot` — closed

Verified on 19 November. All attempts — into `boot_a`, each with immediate
rollback:

| Scheme | What was done | Result |
|---|---|---|
| 1 | Own RSA4096 key, `add_hash_footer`, `Flags: 3` | fallback |
| 2 | Our `vbmeta` with `Flags: 2`, **without** chain descriptors | fallback |
| — | `fastboot boot` without writing to the partition | stayed in fastboot |

Separately and importantly: **`Flags: 3` for `boot` does not help.** The flags
disable the chain check via `vbmeta`, but do not cancel the self-check of the hash
inside the AVB footer of `boot`, to which the chain-descriptor with Google's key
points.

**Conclusion: the Pixel bootloader does not accept its own `boot` with any flags.**

The reason is probably that the chain-descriptor points at Google's key, and the
bootloader verifies the signature of the embedded vbmeta **independently** of the
`VERIFICATION_DISABLED` flag of the main `vbmeta`. `boot` stays stock.

This is not a flaw of the method. It is a hard boundary.

## Final configuration

```
boot_a        = stock, with Google's signature     ← do not touch
vendor_boot_a = ours                               ← our code
vbmeta_a      = ours, full chain, Flags: 2
slot          = a
```

---

# Part 3. The full procedure

## Step 0. Backups

Mandatory before everything else. Without them any mistake means a lost device.

```bash
mkdir -p backup
for p in boot_a vendor_boot_a dtbo_a vbmeta_a vbmeta_system_a vbmeta_vendor_a; do
    fastboot fetch "${p}" "backup/${p}.img"
done
md5sum backup/*.img
```

Expected values for this device (Android 16 `BP3A.250905.014`):

```
785e52a6535416ba93e3ca2aaf472a58  boot_a.img
a17cbe84aca2b419ca977497fd40b305  vendor_boot_a.img
2874a82a5c93dc8ad5bf5e6bd51266df  dtbo_a.img
7d39f9714cbba3207cd83148eb8b5972  vbmeta_a.img
```

If `fastboot fetch` for `vbmeta_a` answers `Fetching restricted partition` — the
partition is protected from reading. Then `vbmeta_a` must be taken from the
factory image.

## Step 1. Tools

```bash
# avbtool (in Android build-tools)
avbtool version          # → avbtool 1.4.0

# mkbootimg and unpack_bootimg with fragment support
mkbootimg --help | grep vendor_ramdisk_fragment

# checkpolicy, secilc, setools — for the SELinux patch
which checkpolicy secilc sesearch
```

## Step 2. Unpack the stock `vendor_boot`

```bash
unpack_bootimg --boot_img backup/vendor_boot_a.img --out fvb/
# fvb/dtb              535 818 bytes
# fvb/bootconfig            77 bytes
# fvb/vendor_ramdisk00  25 934 994 bytes  (type 0x1, platform)
# fvb/vendor_ramdisk01   6 488 748 bytes  (type 0x3, dlkm)
```

## Step 3. Unpack the platform fragment

```bash
mkdir -p vr0 && cd vr0
lz4 -dc ../fvb/vendor_ramdisk00 | cpio -idm --quiet
find . | wc -l
# → 536   (535 objects + the "." directory itself
#          exactly as many as cpio entries + 1)
```

**Critical check.** `find .` on a clean stock gives **536** (535 objects plus the
`.` directory itself, i.e. `cpio -it | wc -l` = 535). If you get fewer — the
unpack is incomplete, and the image won't boot.

Typical error: `cpio -idm file1 file2` unpacks **only the named** files, not the
whole tree. Symptom — the image goes into fastboot without a single log line.

## Step 4. Inject our code

Four independent changes. Order does not matter, but all four are needed.

### 4.1 busybox

```bash
cp busybox system/bin/busybox
chmod 755 system/bin/busybox
```

Statically linked `aarch64`. Android-initramfs has none.

### 4.2 `sepolicy` patch

Without this step everything else is useless: the `recovery` domain has neither
`bind()` on TCP, nor `sys_chroot`, nor `mknod`.

```bash
# decompile the binary policy into CIL
checkpolicy -b -M -C -o policy.cil sepolicy

# add our rules (see Part 4)
cat >> policy.cil <<'EOF'
(allow recovery self (tcp_socket (ioctl create bind listen accept read write getattr setopt getopt shutdown name_bind connect lock map append)))
(allow recovery port_type (tcp_socket (name_bind)))
(allow recovery node_type (tcp_socket (node_bind)))
(allow recovery self (capability (sys_chroot sys_admin mknod dac_override dac_read_search chown setuid setgid fowner fsetid kill net_bind_service)))
(allow recovery unlabeled (file (execute execute_no_trans read open getattr map ioctl lock)))
(allow recovery unlabeled (dir (read getattr open search lock ioctl)))
(allow recovery unlabeled (lnk_file (read getattr open ioctl)))
(allow recovery unlabeled (chr_file (create read write open getattr setattr ioctl map)))
(allow recovery unlabeled (dir (create write add_name remove_name setattr mounton)))
(allow recovery unlabeled (file (create write setattr unlink link)))
(allow recovery tmpfs (dir (mounton read getattr search open)))
(allow recovery devpts (chr_file (ioctl read write open getattr setattr map lock)))
(allow recovery devpts (dir (search open read getattr create)))
(allow recovery devpts (file (create)))
(allowx recovery devpts (ioctl chr_file ((0x5441 0x40045431 0x80045430 0x5401 0x5402 0x5403 0x5404))))
(allow recovery proc (file (read open getattr)))
(allow recovery self (netlink_route_socket (create bind read write getattr getopt setopt connect)))
(allow recovery self (netlink_audit_socket (nlmsg_relay read write create bind getattr setopt)))
(allow recovery configfs (dir (search read open write add_name create)))
(allow recovery configfs (file (getattr create write open)))
(allow recovery configfs (lnk_file (getattr read create)))
(allow recovery sysfs_udc (file (read open)))
EOF

# compile back
secilc -m -M true -c 30 -o sepolicy_patched policy.cil
```

Check:

```bash
grep -c dontaudit policy.cil            # → 1868 (preserved)
sesearch -A -s recovery -c tcp_socket sepolicy_patched
# → allow recovery recovery:tcp_socket { accept bind create ... listen ... }
```

### 4.3 Wrapper over `recovery`

**This is the entry point.** Not `init.rc`, not `init.recovery.rc` — recovery-init
does not register services from there. The `recovery` service is declared without
`disabled` and starts automatically, so the wrapper over it always runs.

```bash
# keep the original alongside
mv system/bin/recovery system/bin/recovery.real

# wrapper
cat > system/bin/recovery <<'EOF'
#!/system/bin/busybox sh
/system/bin/busybox nc -ll -p 2323 -e /system/bin/sh &
exec /system/bin/recovery.real "$@"
EOF
chmod 755 system/bin/recovery
```

If SSH is also needed, `recovery.real` is made two-stage:

```bash
mv system/bin/recovery system/bin/recovery.real_orig
cat > system/bin/recovery.real <<'EOF'
#!/system/bin/busybox sh
/system/bin/busybox nc -ll -p 2323 -e /system/bin/sh &
exec /system/bin/recovery.real_orig "$@"
EOF
chmod 755 system/bin/recovery.real
```

Note: `#!` points at `/system/bin/busybox sh`. A link to `/system/bin/sh` also
works (it's toybox), but busybox is more predictable.

### 4.4 Check before packing

```bash
ls -l system/bin/recovery system/bin/recovery.real system/bin/busybox
head -1 system/bin/recovery             # → #!/system/bin/busybox sh
cmp sepolicy policy_orig                 # → differ (expected)
find . | wc -l                          # → 536 + number of added files
```

## Step 5. Pack

```bash
find . -print0 | cpio --null -o --format=newc --owner root:root 2>/dev/null \
  | lz4 -l -q > ../vr0_new.lz4
```

`lz4 -l` — legacy frame. Stock uses exactly that. Plain `lz4` (without `-l`)
gives a different format, and the kernel may fail to unpack the ramdisk.

Integrity check:

```bash
lz4 -dc ../vr0_new.lz4 | cpio -it --quiet 2>/dev/null | wc -l
# → 538 with three added files (535 + 3)
```

## Step 6. Build `vendor_boot`

```bash
mkbootimg --vendor_boot vb_raw.img \
  --ramdisk_type platform --ramdisk_name "" \
    --vendor_ramdisk_fragment vr0_new.lz4 \
  --ramdisk_type dlkm --ramdisk_name dlkm \
    --vendor_ramdisk_fragment fvb/vendor_ramdisk01 \
  --dtb fvb/dtb \
  --vendor_bootconfig fvb/bootconfig \
  --header_version 4 --pagesize 2048
```

Three points:

- `--vendor_ramdisk_fragment` — **last in each group**.
- `--ramdisk_name ""` for platform — as in stock (empty name). With a non-empty
  name the image also builds, but it's better to repeat stock.
- `--dtb` and `--vendor_bootconfig` — **mandatory** from stock. Without them the
  bootloader cannot initialize the hardware.

Check:

```bash
unpack_bootimg --boot_img vb_raw.img --out chk/
# vendor boot image header version: 4
# vendor ramdisk table size: 216
#         type: 0x1  name: (empty)
#         type: 0x3  name: dlkm
# dtb size: 535818
# vendor bootconfig size: 77
```

## Step 7. AVB footer for `vendor_boot`

```bash
cp vb_raw.img vb.img
avbtool add_hash_footer \
  --image vb.img \
  --partition_name vendor_boot \
  --partition_size 67108864 \
  --hash_algorithm sha256
```

`--key` is **not specified**. The footer will contain only the hash.

```bash
avbtool info_image --image vb.img
# Original image size: <size of vb_raw.img>
# Algorithm:                NONE
# Authentication Block:     0 bytes
```

## Step 8. `vbmeta` with the full chain

**Here was the main error of the previous version of the document.** Building
`vbmeta` from scratch, only from our `vendor_boot`, is wrong: the bootloader
will find that there is no descriptor for `boot` and go into fallback.

Correctly — take all descriptors from the stock `vbmeta` and add our own:

```bash
avbtool make_vbmeta_image \
  --output vbm.img \
  --algorithm NONE \
  --flags 2 \
  --include_descriptors_from_image backup/vbmeta_a.img \
  --include_descriptors_from_image vb.img
```

Order matters: stock first (gives the chain descriptors `boot`, `vbmeta_system`,
`vbmeta_vendor` and the hashes `abl`, `bl1`, `bl2`, `bl31`, `dtbo`, `gsa`, `ldfw`,
`pbl`, `tzsw`, `vendor_dlkm`), then ours (replaces `vendor_boot`).

Check — there should be 14 descriptors:

```bash
avbtool info_image --image vbm.img
# Algorithm: NONE
# Flags:     2
# Chain Partition: boot, vbmeta_system, vbmeta_vendor
# Hash: abl, bl1, bl2, bl31, dtbo, gsa, ldfw, pbl, tzsw, vendor_boot, vendor_dlkm
```

Pad to the partition size (65536):

```bash
python3 -c "
d = open('vbm.img','rb').read()
open('vbm.img','wb').write(d + b'\x00' * (65536 - len(d)))
"
```

## Step 9. Manually verify the hash

`avbtool verify_image` for `Algorithm: NONE` does not work (it requires a key).
You have to check yourself:

```bash
python3 - <<'PY'
import hashlib, subprocess
AVB = 'avbtool'
d = open('vb.img','rb').read()
out = subprocess.run([AVB,'info_image','--image','vbm.img'],
                     capture_output=True, text=True).stdout
lines = out.splitlines()
size = int(subprocess.run([AVB,'info_image','--image','vb.img'],
             capture_output=True, text=True).stdout.split('Original image size:')[1].split()[0])
salt = dig = None
for i, l in enumerate(lines):
    if 'Image Size:' in l and str(size) in l:
        for j in range(i, min(i+7, len(lines))):
            if 'Salt:'   in lines[j]: salt = bytes.fromhex(lines[j].split('Salt:')[1].strip())
            if 'Digest:' in lines[j]: dig  = lines[j].split('Digest:')[1].strip()
        break
calc = hashlib.sha256(salt + d[:size]).hexdigest()
print('calc  :', calc)
print('vbmeta:', dig)
print('MATCH :', 'YES' if calc == dig else 'NO')
PY
```

It should be `MATCH : YES`. If not — `vbmeta` was built from the wrong file.

## Step 10. Flash

```bash
fastboot flash vbmeta_a      vbm.img
fastboot flash vendor_boot_a vb.img
fastboot --set-active=a
fastboot reboot recovery
```

**Do not touch `boot_a`.** It must stay stock.

## Step 11. Verify

After boot (about 20 seconds):

```bash
adb devices
# → <SERIAL>  recovery

adb shell getprop ro.boot.verifyerrorpart
# → vbmeta        ← NOT boot

adb shell getprop ro.boot.verifiedbootstate
# → orange

adb shell getprop ro.boot.slot_suffix
# → _a

adb shell netstat -ltn | grep 2323
# → tcp6 0 0 [::]:2323 [::]:* LISTEN
```

If `verifyerrorpart` shows `boot` — `vbmeta` was built without the chain. If
`netstat` shows nothing — `sepolicy` is unpatched or the wrapper is not in place.

---

# Part 4. SELinux: why it doesn't work without it

A separate section, because this is the least obvious part.

## Problem

The `u:r:recovery:s0` domain has minimal permissions. The initial state for
sockets:

```
(allow recovery self (tcp_socket (ioctl create)))
```

Only `create` and `ioctl`. No `bind`, `listen`, `accept`. Any attempt to open a
port is denied.

## How to derive the rules

Don't guess. Switch the domain to permissive, collect all denials, generate the
rules.

```bash
# diagnostic policy
sed -i 's/^/(typepermissive recovery)\n/' policy.cil
secilc -m -M true -c 30 -D -o sepolicy_diag policy.cil
#                        ↑ -D = do not write dontaudit rules,
#                          otherwise denials are silenced
```

`-D` is critical. The stock policy has **1868** `dontaudit` lines — they suppress
writing the denial to the log. Without `-D` you will see 5 denials instead of 56.

Flash the diagnostic image, run the scenarios, capture `dmesg`, convert:

```bash
avc2cil /tmp/avc_all.log > patches.cil
```

## The four most important rule classes

**1. TCP for the console.** `bind` is not enough:

```
(allow recovery self (tcp_socket (… bind listen accept name_bind …)))
(allow recovery port_type (tcp_socket (name_bind)))   ← without this bind is silently denied
(allow recovery node_type (tcp_socket (node_bind)))
```

**2. chroot.** Three separate capabilities:

```
(allow recovery self (capability (sys_chroot sys_admin mknod dac_override dac_read_search …)))
```

`sys_chroot` — the actual `chroot(2)`. `mknod` — creating `/dev` nodes.
`dac_override` — reading the image files.

**3. unlabeled.** The ext4 image files are not labeled — their context is
`unlabeled`:

```
(allow recovery unlabeled (file (execute execute_no_trans read open getattr map …)))
```

Without `execute` on `unlabeled:file`, even `/bin/bash` won't start.

**4. PTY — the most subtle.** `ioctl` requires an explicit allowance for **each
code** via `allowxperm`. If there is at least one `allowx` rule for the (source,
target, class) pair, then everything not listed is denied — even with a general
`ioctl`-permission present.

```
(allowx recovery devpts (ioctl chr_file ((0x5441 0x5401 0x5402 0x5403 0x5404))))
```

Codes (per `asm-generic/ioctls.h`):

| Code | Macro | Why |
|---|---|---|
| `0x5401` | `TCGETS` | read terminal parameters |
| `0x5402` | `TCSETS` | set parameters |
| `0x5403` | `TCSETSW` | set and wait |
| `0x5404` | `TCSETSF` | set and flush |
| `0x540E` | `TIOCSCTTY` | assign the controlling terminal |
| `0x5441` | **`TIOCGPTPEER`** | **safely open the slave — key for sshd** |
| `0x40045431` | `TIOCSPTLCK` | unlock the slave (the manual `grantpt`/`unlockpt` path) |
| `0x80045430` | `TIOCGPTN` | the pty number |

**What exactly was needed.** `TIOCSCTTY` (`0x540E`) is already covered by the
base policy rule:

```
allowxperm domain devpts:chr_file ioctl { 0x5401-0x5404 0x540b 0x540e-0x5411 … };
```

What was missing was **`TIOCGPTPEER` (`0x5441`)** — modern OpenSSH opens the slave
with exactly it, bypassing `grantpt`/`unlockpt`. After adding this code, the PTY
worked.

**The minimal set that suffices** (it is exactly what's in the working image):

```
(allowx recovery devpts (ioctl chr_file (((range 0x5401 0x5404) 0x5441))))
```

**The set with margin** — what is given in the recipe below. It additionally
allows `TIOCSPTLCK` (`0x40045431`) and `TIOCGPTN` (`0x80045430`), which are only
needed for the manual C test (`posix_openpt` + `grantpt` + `unlockpt` + `open`),
where sshd is not involved. Allowing them in advance is safe.

**The working image also contains the invalid codes `0x5430` and `0x5431`** —
traces of an erroneous diagnostic test. They affect nothing (no such requests
exist), but they do not need to be included in a new build.

**Diagnostic trap.** The first tests used `0x5430` and `0x5431` as "TIOCGPTN" and
"TIOCGPTPEER". This is **wrong** — no such requests exist, the kernel answers
`ENOTTY` (`Inappropriate ioctl for device`). The correct values:
`TIOCGPTN = 0x80045430`, `TIOCGPTPEER = 0x5441`. The symptom was deceptive:
`ENOTTY` looked like "almost worked", although it meant "no such ioctl".

Symptom when the required permissions are missing:

```
PTY allocation request failed on channel 0
```

Symptom on the wrong code in the manual test:

```
TIOCGPTN: rc=-1 (Inappropriate ioctl for device)
```

## CIL format

Two syntax traps.

**`allowx`, not `allowxperm`:**

```
(allowx recovery devpts (ioctl chr_file ((0x5441 0x40045431))))
NO: (allowxperm recovery devpts (ioctl chr_file (…)))
```

**The class — outside, after the ioctl name:**

```
(allowx recovery devpts (ioctl chr_file (…)))
NO: (allowx recovery devpts (ioctl (chr_file (…))))
```

Also: **you cannot declare `allowx` twice for the same (source, target) pair.**
A second declaration gives `Post process failed`. One rule with the full list of
codes is needed.

---

# Part 5. What the method does not give

Honest boundaries. Verified, not assumed.

| Limitation | Reason |
|---|---|
| Own kernel via `boot` | the chain-descriptor points at Google's key |
| Replacing `/system/bin/init` | the bootloader validates the `vendor_boot` structure more strictly than `avbtool` |
| Full replacement of `recovery` with an ELF | same |
| Adding a musl tree with `sshd` | same |
| USB networking (`usb0`) | the UDC is held by `adbd` via `ffs`; there are no `adb,ncm` triggers in `init.rc` |
| Wi-Fi | the firmware in `/vendor/firmware` is not mounted |
| Persistent storage | the overlay upper = tmpfs |
| Installing packages | works only after chroot into Debian |

## What passes and what doesn't

Verified empirically, each row is a separate boot failure:

| Change | Boots |
|---|---|
| Add `busybox` | yes |
| Add our scripts | yes |
| Replace `sepolicy` | yes |
| Swap `recovery` for a shell script | yes |
| Replace `recovery` with an ELF | NO, fallback |
| Replace `system/bin/init` | NO, fallback |
| Add an `alpine/` directory with musl + sshd | NO, fallback |
| Remove `first_stage_ramdisk/` | NO, fallback |

Rule: **only additive changes and only files that Android does not execute at the
first stage.**

---

# Part 6. Rollback

Three commands. Keep them at hand for the whole time.

```bash
fastboot flash vendor_boot_a backup/vendor_boot_a.img
fastboot flash vbmeta_a      backup/vbmeta_a.img
fastboot reboot recovery
```

Check after rollback:

```bash
fastboot fetch vendor_boot_a /tmp/chk.img
cmp backup/vendor_boot_a.img /tmp/chk.img && echo ROLLBACK_OK
adb shell getprop ro.boot.verifyerrorpart   # → boot (the initial state)
```

> **This comparison has already lied once.** A byte-for-byte `cmp` of two
> `vendor_boot` images built with different layouts gives almost continuous
> mismatch — there were 542 588 differing bytes on the device with a fully
> correct flash. `fetch` also returns before the write completes, and `OKAY` from
> `fastboot flash` only means "the command was accepted".
>
> Do not trust `cmp` as a criterion. Full analysis: `04-BOOTLOADER-BUG.md`,
> "Why the comparison showed 542 588 differences". The working check is to unpack
> the image via `unpack_bootimg`, compare the ramdisk size and the presence of the
> needed files, not the whole partition byte-for-byte.

If `vbmeta_a` is not readable via `fetch` (restricted) — take it from the factory:

```bash
unzip -o image-raven-*.zip vbmeta.img -d fac/
fastboot flash vbmeta_a fac/vbmeta.img
```

## Snapshot of the working state

It is useful to capture the already-running image from the device — in case the
working directories get overwritten by later builds:

```bash
mkdir -p known-good
fastboot fetch vendor_boot_a known-good/vendor_boot_a.img
md5sum known-good/vendor_boot_a.img
```

---

# Part 7. Checklist

Before every flash, check:

```
[ ] backups taken, md5s recorded and matching
[ ] boot_a not touched
[ ] slot a (fastboot getvar current-slot)
[ ] 535+ objects unpacked (not fewer)
[ ] busybox executable, static aarch64
[ ] sepolicy patched, dontaudit preserved, no typepermissive
[ ] recovery wrapper in place, recovery.real alongside
[ ] mkbootimg: both fragments in place, dtb and bootconfig from stock
[ ] add_hash_footer without --key, Algorithm: NONE
[ ] vbmeta: 14 descriptors, Flags: 2
[ ] sha256(salt ‖ data) == Digest in vbmeta   → MATCH: YES
[ ] rollback path recorded
[ ] fetch+cmp after flash, reboot only after a successful cmp
```

---

# Appendix. Reference values

Partition sizes (sectors × 512):

```
boot_a / boot_b              131 072 →  64 MiB      (0x4000000)
vendor_boot_a / _b           131 072 →  64 MiB      (0x4000000)
dtbo_a / _b                   32 768 →  16 MiB      (0x1000000)
metadata                      32 768 →  16 MiB      (0x1000000)
vbmeta_a / _b                    128 →  64 KiB      (0x10000)
vbmeta_system_a / _b             128 →  64 KiB      (0x10000)
vbmeta_vendor_a / _b             128 →  64 KiB      (0x10000)
userdata                 231 248 040 → 110.3 GiB    (0x1b91215000)
super                     16 662 528 →   7.94 GiB   (0x1fc800000)
```

Values obtained via `fastboot getvar partition-size:<partition>`.

Working image (verified on the device):

```
vendor ramdisk total size: 38 260 566
vendor ramdisk table size: 216
  type 0x1  name ""      (platform)
  type 0x3  name "dlkm"
dtb size:                  535 818
vendor bootconfig size:         77
header version:                  4
```

---

*The document describes the state as of 26 November 2026.*
*The method was verified on the device: Google Pixel 6 Pro (`raven`), Android 16
`BP3A.250905.014`, bootloader `slider-16.3-13642543`.*

---

## [HOLE 2 — honest 2026-12-13] Actual MOG-1 boot mechanism is NOT established

Everything above in this document describes how the `vendor_boot` image is built and
signed, and the intent to `flash vendor_boot_a` with our own. But a full reverse-engineering
of the live device (2026-12-13, dd + md5 + unpacking of every boot image) showed that **none
of that matches what actually boots**:

- `boot_a` (sda21) ramdisk = KernelSU **ksuinit** (init `d66d6c41`, 603 008 B) — NOT MOG-1.
- `vendor_boot_a` (sda19) = **stock** VNDRBOOT (md5 `a17cbe84`), inside stock
  `first_stage_ramdisk` + recovery-ramdisk — **MOG-1 is NOT there** (the claim "vendor_boot_a
  = ours" above is refuted by actual unpacking).
- `system_a` = stock AOSP init.

**Live PID1 = MOG-1** (`/proc/1/exe` = `/init`, 663 712 B, md5 `fa3a742f…`) — confirmed
three times. But the physical location of its initramfs on the partitions was **not found**:
all boot images (boot_a/b, vendor_boot_a/b, recovery-ramdisk) were unpacked and contain no
MOG-1; searching for "MOGEN0001"/"MOG-1 Debian" across sda1..sda21 gave 0 matches (only in
the live /proc/1/exe).

**What is established about boot:** `mode=recovery`, `slot_suffix=_a`, `root=/dev/ram0`,
`CONFIG_INITRAMFS_SOURCE=""`, `CONFIG_BLK_DEV_INITRD=y`. Chain: bootloader → kernel
6.1.134-android14-11-g66e758f7d0c0 → initramfs `/init`=MOG-1 → switch_root into Debian
(sda27) → systemd → mogen-boot.sh. /proc/modules has no kernelsu — ksuinit did NOT run
in this boot.

**Candidate sources of the initramfs (NOT confirmed):**
1. ABL loads initrd from the bootloader stages bl1/pbl/abl (sdb/sdc/sdd, 32 MB, no /dev nodes in Linux);
2. MOGEN injects a boot image at reboot (`/usr/local/bin/mogen-reboot` + `/root/backup/mog1-live-fa3a742f`);
3. a separate init_boot/medium invisible from the current Linux.

**Status:** the mechanism of "how MOG-1 becomes PID 1" is an open question. Next step — at
the next live boot, find where ABL reads the initrd from (`getvar`/sys/firmware) or unpack
the bootloader stages sdb/sdc/sdd.
