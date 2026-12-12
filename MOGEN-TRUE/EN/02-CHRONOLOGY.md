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

# Chronology

> **Path historicity.** The document uses working-tree paths of that era
> (`raven/ramdisk_new/`, `/tmp/`, `/root/` on the phone). In the current repository
> they moved: the init source is `init/mog1.c`, the module is `kernel-mods/wdt_disable/`,
> the documents are `MOGEN-TRUE/`. The `/tmp` directory is tmpfs, and the files from there
> did not survive. Path mapping: `(см. (удалён) — удалён из публикации)`.
>
> Also, the `init.c` from this chronology is **not** the current MOG-1. It is an
> earlier program (1964 lines, overlay + heartbeat), its archive is in
> `init/legacy/init.c`.

Recovered from the logs of three working sessions:

| Session | Interval | Records | Volume |
|---|---|---|---|
| 1 | 15 Nov 19:25 → 16 Nov 08:53 | 3 290 | 10.7 MB |
| 2 | 16 Nov 08:55 → 19 Nov 23:30 | 11 560 | 17.7 MB |
| 3 | 23 Nov 22:14 → 26 Nov 18:03 | 7 336 | 10.3 MB |

Each fact is confirmed by a log or a command excerpt.

**Device:** Google Pixel 6 Pro (`raven`), Tensor GS101, Android 16 `BP3A.250905.014`,
bootloader `slider-16.3-13642543`, unlocked.

---

# Phase 0. Before the start: what was known

The project did not start from zero. The preceding post-mortem (`log.txt`) recorded
four discoveries that determined everything further:

1. **The stock kernel** `6.1.134-android14-11-g66e758f7d0c0-ab13748739`, GKI `android14-6.1`.
2. **The FIPS chain neutralized** at the machine-code level in `ufs-exynos-gs.ko`.
3. **`ufs-pixel-fips140.ko` is not patchable** — self-HMAC. Parameters via `finit_module`.
4. **The AP watchdog** requires `clk_exynos_gs` + `cmupmucal`, otherwise a reset in ~4 s.

Also: `devtmpfs` is off in the kernel, the bootloader ignores the `cmdline` from
`boot.img` and substitutes its own.

---

# Phase 1. 15 November — first contact

## 19:25 — problem statement

The start formulation: "port Debian to the Pixel 6 Pro via Halium", a stock kernel,
the main file — `init.c`, which must bring up USB, load `.ko` from `dlkm` and do
`switch_root`.

About Halium — an important clarification. The idea was abandoned on the very first
day: Halium implies an Android container, while the goal was the opposite — to
remove Android.

## 19:36 — the first version of `init.c` (MOG-1)

`init.c` written — the future **MOG-1**, our own `init` as PID 1. The idea: replace
the Android first-stage init entirely and hand control to Debian directly.

What it should do by design:

```
1. heartbeat: pipe + poll(), reboot after 180 s of silence
2. /persist read-only + dumping the last boot log into kmsg
3. mounting proc, sysfs, configfs, pstore
4. LED (camera flash) as a progress indicator
5. loading modules from /lib/modules/modules.load via finit_module()
6. USB gadget via configfs: acm.usb0 (console) + ecm.usb0 (network)
7. searching for userdata via /sys/class/block/*/uevent
8. switch_root and execv /sbin/init (systemd)
9. on error — an emergency shell on /dev/ttyGS0 and an infinite loop
```

The final size — 1964 lines, 61 KB. Each step with a timeout and non-blocking wait:
PID 1 has no right to hang.

**How it ended:** MOG-1 never became PID 1. It requires replacing `boot.img`, and
`boot` is protected by Google's signature. The working configuration uses the stock
Android init plus our files in `vendor_boot` — see `01-MANIFEST.md`, the "What MOG-1
is" section.

## 19:53 — the first failure

The image was flashed to slot B. The phone fell back to slot A.

An attempt to pull the logs via `pstore`:

```
adb shell su -c "setenforce 0; cat /sys/fs/pstore/console-ramoops-0"
→ Permission denied
```

SELinux blocked it. Then the LED indication idea appeared: a phone without a screen,
the only indicator is the camera flash. Five flashes = five boot milestones, fast
blinking = a fatal error.

## 20:03 — logging to disk

To see where it crashes, logging to `/persist/mogged_init.log` with `O_SYNC` was
added — each line reaches the flash even if the watchdog kills the boot in a second.

## 20:16 — autonomous mode

Permission for self-flashing. Task: figure out why it doesn't work.

## 20:35 — the overwrite theory disproven, alignment found

The hypothesis was: Android overwrites our `/init`. The check showed the opposite:

```
the vendor-ramdisk holds first_stage_ramdisk/
the top-level /init is only in the boot-ramdisk, which we replace
```

So our `/init` did run. It remained to explain why there was no log and `pstore` was
empty.

Along the way it turned out the issue was not `/init`, but the layout: both stock and
our image put the kernel at offset 4096, and the ramdisk at 4096 alignment. The stock
ramdisk is `lz4-legacy`, starting with `02 21 4c 18`. Ours was `gzip`. Repacking to
`lz4` — the first of a long series of small edits.

## 20:43 — pstore started working

**Breakthrough:** `console-ramoops-0`, **169 KB** of log from our flash. For the
first time there is something to analyze. In the log — the full panic call trace and
which ramdisk was loading at the panic moment.

## 21:13 — the `/persist` trap

**The main find of the evening.** The staging-ramdisk has a `/persist` directory. So
`open("/persist/mogged_init.log")` in init **successfully created a file in RAMFS**,
`init_log()` instantly reported success, while the real partition never mounted. The
log resided in RAMFS and was lost on reboot.

Hence the rule still in force: `/persist` must not be written from the initramfs
without an explicit check that it is a block device, not an in-memory directory.

The second find of the same moment: ECM came up (0.252 s), but without the TCPM
chain (`tcpci_max77759`) `dwc3` doesn't see VBUS — the port doesn't enumerate.

## 21:23 — `devtmpfs` is disabled in the kernel

**Theory confirmed:** on this kernel `devtmpfs` is off. On slot A `/dev` is a `tmpfs`
with manual nodes from `ueventd`, not `devtmpfs`.

So all our `mount -t devtmpfs` silently failed: there was neither `/dev/kmsg` (1:11),
nor block nodes. `ttyGS0` = 508:0.

Also found: `userdata` is `dm-53` over the raw `sda27` (28 `sda` nodes in total).

## 21:39 — the log is there, three problems visible

```
(1) the UFS driver is a module (ufs-exynos-gs.ko), not in the closure
    → no block devices at all, persist can't be mounted
(2) configfs symlinks are created with a relative target,
    and the kernel resolves them from CWD → ENOENT
(3) the UDC appears later than the module load
```

## 21:48 — FIPS suspicion

All 37 modules loaded, but the init log breaks right after. The kernel went into a
hard reset **~130 ms** after loading `ufs-exynos-gs.ko` — without a panic.

Looks like the UFS FIPS check: a silent reboot on mismatch. Comparison with
`modules.load` showed that in stock `ufs-pixel-fips140` loads **after**
`ufs-exynos-gs` (#100 → #101), while our order came out reversed.

## 22:33 — the real cause of the resets: the AP watchdog

**The FIPS hypothesis was incomplete.** The resets happened not because of the check,
but because the bootloader's AP watchdog (**~4 seconds**) is fed by no one until the
ACPM driver (`gs_acpm`) comes up.

In the first working attempt the modules loaded in 0.2–0.3 s, ACPM came up in time,
the kernel ran 10.5 s before the reset. Then we started spending 3.7 s on persist-retries **before**
the modules — ACPM didn't make it, and the reset came at ~4 s with any module set.

Fix: cut `init_log()` from 8 retries to 2, load the modules right away. The modules
started at ~1.3 s.

**Result:** the reset remained.

## 22:58 — `RST_STAT` confirms the reset source

```
RST_STAT: 0x1 - CLUSTER0_NONCPU_WDTRESET
```

It's the AP watchdog that resets, not UFS.

**The real cause:** the watchdog is fed not by ACPM, but by the `s3c2410_wdt` driver
— module #133, which was not in our set. On slot A it is loaded.

Added `s3c2410_wdt`. The driver loaded at 0.76 s — but the reset remained.

**Cause:** the driver requires the clock providers `clk_exynos_gs.ko` and
`cmupmucal.ko`. Without them the probe goes into an infinite deferred, no one feeds
the watchdog.

After adding both, the driver completed the probe, the reset stopped.

## 23:01 — with the watchdog fixed, the real panic became visible

As soon as the AP watchdog stopped masking everything with a reset, the kernel had
time to show the panic:

```
Kernel panic - not syncing: FMP self test failed
```

in `exynos_ufs_swkeys_fips_self_test`. Earlier it simply wasn't seen in time.

Assembly analysis of `.text + 0x9ff8`:

```
9ff8: paciasp
9ffc: stp x29,x30,[sp,#-16]!
a004: mov x0, x1
a008: bl  ufs_pixel_fips_verify      ; exported by ufs-pixel-fips140.ko
a00c: cbnz w0, a01c                  ; non-zero -> failure
a010: ldp x29,x30,[sp],#16
a018: ret
a01c: adrp x0, <"FMP self test failed">
a024: bl   panic
```

**First attempt:** replace `cbnz` (0xa00c) with `NOP`.

## 23:07 — relocations: a `NOP` that became `BRK`

**Result of the first attempt:** `Oops - Undefined instruction` in
`pixel_ufs_ise_self_test+0xec`, faulting instruction `0xd4c006db`.

**Cause — the key find of the phase:** a `.ko` is `ET_REL`. The original `bl panic`
carry `R_AARCH64_CALL26` relocations. The loader applies relocations **after**
loading `.text`, blindly writing the immediate into the instruction word:

```
(NOP & ~0x03ffffff) | imm26 = 0xd4000000 | imm26 = 0xd4xxxxxx
```

`0xd4xxxxxx` — the `BRK` space. The loader turned our `NOP` into a breakpoint.

**Solution:** rewrite the `.rela.text` entries to type `R_AARCH64_NONE` (0) — the
loader skips them. Verified with `readelf -r`: three `CALL26` are now
`R_AARCH64_NONE`.

The final `ufs-exynos-gs.ko` patch:

```
0xa00c:  cbnz w0, <fail>  →  NOP
0x29d0:  NOP
0x29dc:  NOP
0x2a1c:  NOP
block 0x2a48–0x2a68 left as dead code, relocations zeroed
```

## 23:18 — `ufs-pixel-fips140` is not patchable, only parameters

The module is protected by self-HMAC: any `.text` edit causes a load refusal. It
can't be patched. But parameters can be passed via `finit_module(fd, args, 0)`:

```
fips_first_lba=30086 fips_last_lba=30597 fips_lu=0 use_hw_keys=false
```

Software keys were chosen because the hardware-key path depends on a round-trip of
Trusty/GSA, which does not complete in a minimal initramfs.

## 15 November summary

Four mechanisms bypassed: the FIPS gate, the FMP panic, relocations, the watchdog.
Plus two architectural discoveries: `devtmpfs` is off (all nodes manual), `/persist`
inside the initramfs is a trap (mounting silently doesn't happen, writing goes to
RAMFS).

## 16 November, 00:10 — the 1443rd second

The log finally worked. And gave something unexpected:

```
persist device: /dev/sda1 (try 1)   ← at the 1443rd second
```

`find_partition` was blocked **~24 minutes** waiting for the first UFS I/O. This was
the "6–24 minute stall" previously explained as slow hardware.

Reaction: switch the FIPS module to software keys (the hardware ones wait for a
Trusty/GSA answer that never comes).

**Didn't help.** `verify` still failed — the FIPS metadata is tied to verified boot,
this is anti-tamper by design.

Then the decision changed: **always do the ISE-setup, ignoring the verify verdict.**
Our Debian doesn't use inline encryption, so the "garbage" keys are harmless.

The second fix of the same evening: the `/sys/class/block` scan moved out of the hot
path. `persist` mounts directly from `/dev/sda1`, `userdata` from `/dev/sda27`.

The session ended with a technical post-mortem (`log.txt`, 148 lines) — the first
document of the project.

---

# Phase 2. 16 November — init.c and slot B

## 08:55 — a new session, full access

Transition to `danger-full-access` mode. Task: autonomous debug and launch.

## 09:00–09:50 — recovery and the worked-out rollback procedure

Several cycles of "flashed → fell back → restored slot A from backup". A procedure
was worked out that was later used twice more:

```
fastboot --slot=a flash boot        backup/boot_a.img
fastboot --slot=a flash vendor_boot backup/vendor_boot_a.img
fastboot --slot=a flash dtbo        backup/dtbo_a.img
fastboot --slot=a flash vbmeta      backup/vbmeta_a.img
fastboot --slot=a flash vbmeta_system backup/vbmeta_system_a.img
fastboot --slot=a flash vbmeta_vendor backup/vbmeta_vendor_a.img
fastboot --set-active=a && fastboot reboot
```

## 09:14–18:19 — slot B: 13 flashes of one image

| Image | Flashes | Result |
|---|---|---|
| `boot_hb.img` | 11 | return to fastboot in ~75–105 s |
| `boot_hb_dbg.img` | 2 | same |

The same thing every time. **Key fact:** the image reset in 75–105 seconds — long
before any UFS stall. So the barrier was before UFS.

Hence the working hypothesis: remove UFS from the boot path entirely. It couldn't be
tested that day — see the next section.

## 10:14 — a requirement to rewrite the liveness mechanism

Formulation: "we already fed the dog (watchdog) in `timed_mount`, it doesn't bite;
add `heartbeat()` around the module load."

Key changes in `init.c`:

| Area | Was | Became |
|---|---|---|
| Reaper | `sleep(10) × 360`, then reboot | heartbeat: pipe + `poll()`, reboot only after 180 s of silence |
| `timed_mount()` | blocking `read()` | `O_NONBLOCK` + 100 ms polling |
| `timed_mount()` | blocking `wait4()` | `wait4(WNOHANG)` after `SIGKILL` — a **critical fix** |
| `/persist` | log writing | `MS_RDONLY,noload`, log only to `/dev/kmsg` → pstore |
| LED | only success | `flash(1..5)` + `flash_error()` = infinite blinking |

**Why `WNOHANG` is critical:** a child hung in uninterruptible UFS I/O ignores
`SIGKILL`. A blocking `wait4()` there hung PID 1 forever. Symptom: the heartbeat logs
broke exactly 180 s before each reset.

The new `init` build finished at 17:54.

## 10:41 → 17:54 — seven hours on the logo

Flashing `boot_hb.img` at 10:41 put the phone into "hangs on the logo". It returned
to fastboot only at **17:54** — after **7 hours 13 minutes**. The user was asleep.

The hard requirement received at 18:00: **any test must have automatic termination.**

From this point on, every experiment has a 15-minute (900 s) watchdog and monitoring
every 12–15 seconds. This is where all the later "900 s" and the "20:45 deadline"
come from.

Side conclusion: a boot that neither crashes nor returns to fastboot is more
dangerous than a crash — it looks like work and gives no signal.

## 16 November summary

Not a single sign of life of our code on slot B. Twelve flashes, one result. The
"it's UFS" hypothesis not tested — the phone didn't live to UFS.

An interpretation error: the conclusion "it's UDC / ACPM" was made that day from the
"USB doesn't appear" symptom. The real cause — `vermagic` — would be found only on
18 November.

---

# Phase 3. 17 November — a pause

The session was interrupted. No messages.

---

# Phase 4. 18 November — vermagic: the real root cause

This is the most important day of the project.

## 19:57 — resumption, the "Alpine in RAM" plan

API funds nearly exhausted. Hard economy: minimum actions, an Alpine minirootfs (4
MB) loads entirely into tmpfs, UFS not touched at all.

## 19:59 and 20:30 — two runs of `boot_ram.img`, 900 s each

`boot_ram.img` mounts neither `persist` nor `userdata`. Instead it brings up a 1 GB
tmpfs, unpacks `alpine.tar.gz` (Alpine 3.24.4 + openssh-server + bash) and does
`switch_root`.

| Run | Start | Deadline | Result |
|---|---|---|---|
| 1 | 19:59:37 | 20:14 | USB didn't come up |
| 2 (+ telnet, log mirror) | 20:30:52 | 20:45:52 | USB didn't come up |

**Main observation:** both times the phone ran the full **900 seconds** without a
reset. Previous builds reset in 75–105 s. So the barrier that interrupted the boot was
bypassed — but there is no USB gadget: no `usb0`, no `ttyACM0`, no `adb`, no
`fastboot`.

Hence the working hypothesis of that moment: the problem is the UDC (`dwc3` +
Type-C/ACPM chain). It would turn out wrong.

## 20:51 — the "solve the UDC problem" command

Diagnostics: `/sys/class/udc` is empty. So `dwc3-exynos-usb` does not load. Task
formulation: 15 minutes to charge the phone, find the root in that time.

> *Relevance note:* this is a historical record. On 27 November the USB gadget was
> brought up via configfs directly (`18d1:4ee7` → `MOG-1 Debian`) — without `dwc3`.
> See `07-BREAKTHROUGH.md` §9.

## 20:52 — vermagic: the root found

A direct measurement instead of hypotheses:

```
for f in out/ramdisk_root/lib/modules/*.ko; do
    strings -a "$f" | grep -m1 '^vermagic='
done
```

Result:

```
kernel:   6.1.134-android14-11-g66e758f7d0c0-ab13748739
modules:  6.1.134-android14-11-g2bae8aca899a-ab13787428 SMP preempt mod_unload modversions aarch64
```

**202 of 204 modules are built against a different kernel commit.** Only
`zsmalloc.ko` matches.

This explained everything at once:

- `dwc3-exynos-usb`, `phy-exynos-usbdrd-super`, `google_tcpci_shim`,
  `tcpci_max77759`, `usb_psy` → `ENOEXEC` → **the UDC is never created** → no `usb0`,
  no `ttyACM0`
- `s3c2410_wdt` + `clk_exynos_gs` → also rejected → the watchdog not fed
- "UFS stalls 6–24 minutes" — not a stall, there is simply no driver

All the previous days' symptoms were explained incorrectly.

## 21:06 — an exhaustive search for suitable modules

| Source | Modules | Fit under `g66e758f7d0c0` |
|---|---|---|
| `raven/rootfs/usr/lib/modules` | 204 | **1** (`zsmalloc`) |
| `out/ramdisk_root/lib/modules` | 48 | **0** |
| `unpacked/vendor_boot/vendor_ramdisk01` | 204 | **1** |
| `vendor_dlkm.img` (extracted `debugfs`) | 323 | **59**, all generic (usbnet, cdc_ether, r8152, bluetooth, ppp, can, 802.11) |

Not one of `dwc3-exynos-usb`, `phy-exynos-usbdrd-super`, `tcpci_max77759`, `usb_psy`.

**Important:** the factory `boot.img` kernel is byte-for-byte identical to the used
one (`g66e758f7d0c0`), while its `vendor_boot`/`vendor_dlkm` are from `2bae8aca899a`.
The Google factory image is **internally inconsistent**: the kernel and modules are
from different builds.

## 21:24 — option 3: logs into pstore

An attempt to avoid a kernel build: set up writing into pstore directly from `init.c`
and see what's actually happening.

Failed — the phone began cycling reboot every ~5 seconds (bootloader retry). At
21:32 the cycle was stopped, the logs taken.

## 21:35 — the directive that closed the stage

The user formulated it directly:

> «Stop. You are now looking for logs in a system where 202 of 204 modules are
> incompatible with the kernel. You won't find the USB crash cause there.»

This instruction: stop searching for logs and start building the kernel. At 21:47
the build was approved, at 21:59 started.

## 22:15 — public sources

```
https://android.googlesource.com/kernel/gs
→ 199 branches, none with 6.1 (all raviole — 5.10-*)

https://android.googlesource.com/kernel/common/+/2bae8aca899a
→ HTTP 404
```

Commit `2bae8aca899a` — a Google internal build, not publicly available.

## 23:17 — bypass via gitiles archive

An attempt to clone `prebuilts/clang` monolithically: the pack exceeded 3.5 GB, the
free space dropped to 17 GB, the clone didn't finish in 50 minutes.

Solution — take only the needed folder via gitiles `+archive`:

```
curl -sL -o clang-r487747.tar.gz \
  'https://android.googlesource.com/platform/prebuilts/clang/host/linux-x86/+archive/refs/heads/llvm-r487747/clang-r487747.tar.gz'
# 707 MB, gzip -t OK
```

---

# Phase 5. 19 November — the kernel build and the AVB bypass

## 00:01 — the GKI build

Clone of `kernel/common` `android14-6.1` (1.7 GB) + `prebuilts/build-tools` (588 MB).

**The first build from HEAD** gave `.177` instead of `.134` — a drift of 43 patch
levels, structurally dangerous for the vendor modules.

**The exact config was obtained without a live Android** — `IKCONFIG` is enabled in
the stock kernel:

```
lz4 -dc raven/out/kernel > /tmp/stock_kernel.raw
kernel-common/scripts/extract-ikconfig /tmp/stock_kernel.raw > /tmp/stock.config
# 7549 lines
```

The diff with `gki_defconfig` — only 35 lines, but exactly the blockers are in them:

| Option | Stock | Why important |
|---|---|---|
| `CONFIG_MODULE_SIG` + `_PROTECT` | y | only GKI-key-signed modules load |
| `CONFIG_MODVERSIONS` | y | the CRC check would reject every vendor module |
| `CONFIG_TRIM_UNUSED_KSYMS` + whitelist | y | the whitelist is generated by the Android build, absent here |
| `CONFIG_DEBUG_INFO_BTF` | y | requires `pahole` |
| `CONFIG_CFI_CLANG` | y | the kCFI hashes are generated by the compiler (we have 17.0.0 vs 17.0.2) |

All five turned off.

## 02:00 — pinning the exact commit

```
git fetch --unshallow --filter=blob:none origin android14-6.1
# 1 179 276 commits, no blobs
```

A binary search by dates, then a linear pass at `SUBLEVEL = 134`:

```
2025-04-05 -> 131
2025-04-10 -> 133
2025-04-15 -> 134     (first 134)
2025-05-20 -> 134     (last)   <- 3c6d0251e1fb "ANDROID: ABI: Update pixel symbol list"
2025-06-01 -> 140
```

`git checkout -f 3c6d0251e1fb` — clean tree.

## 02:20 — the trailing "+" in the version

`scripts/setlocalversion` adds `+` when the **environment variable** `LOCALVERSION`
is not set, regardless of `CONFIG_LOCALVERSION`:

```sh
elif [ "${LOCALVERSION+set}" != "set" ]; then
	scm=$(scm_version --short)
	res="$res${scm:++}"
fi
```

Fix: explicitly pass `LOCALVERSION=` to `make`. Verified:

```
$ LOCALVERSION= sh ../scripts/setlocalversion
-android14-11-g66e758f7d0c0-ab13748739
```

## 02:40 — closing the modules by symbols

Not by names, but by `nm`. For each module, its `U` symbols intersect with the
exports of each other, then BFS until a module that isn't there yet appears:

```
iteration 1: +5   -> 6
iteration 2: +7   -> 13
iteration 3: +10  -> 23
iteration 4: +2   -> 21
iteration 5: +0   -> 21   (FIXPOINT)
```

**The one-pass trap:** one iteration would give 6 modules and lose 15.

**Self-correction #1:** `exynos-pm.ko` got into the set by the prefix confusion with
`exynos_pm_qos`. Check via `nm`: `exynos-pm` exports only `is_test_pcieon_suspend_set`
and `register_pcie_is_connect`; `exynos_pm_qos_*` are needed. Removed.

**Self-correction #2:** `s3c2410_wdt` and `clk_exynos_gs` were not in the USB closure,
but are needed for the watchdog. Added as 22/23.

Result: **23 modules**.

## 03:00 — topological order

Kahn's algorithm inside the closure, then an **independent check**: for each module,
each of its `U` symbols defined by another module in the list must be provided by a
module with a strictly lower index.

```
35 dependency edges, 0 violations
```

`s3c2410_wdt` stands at position 16 — **before** the whole USB branch, after all
providers. This is fundamental: the watchdog must be fed before anything hangs.

## 03:10 — symbol check against the new kernel

Each `U` symbol of the 23 modules resolved against `out/System.map` + the remaining
modules:

```
dwc3-exynos-usb: 109 symbols    phy-exynos-usbdrd-super: 72
exynos-cpupm: 83                 cmupmucal: 85
gs_acpm: 71                      vh_sched: 263
...
TOTAL unresolved: 0
```

## 03:15 — the .modinfo patch: three attempts

Goal: replace

```
6.1.134-android14-11-g2bae8aca899a-ab13787428 SMP preempt mod_unload modversions aarch64   (88 bytes)
```

with

```
6.1.134-android14-11-g66e758f7d0c0-ab13748739 SMP preempt mod_unload aarch64               (76 bytes)
```

**Attempt 1 — splice in place.** `nm: file too short`, no `.symtab` and `.strtab`.

Cause: shrinking the section by 12 bytes shifts everything after it, but `e_shoff`
and all `sh_offset` still point at the old positions. `readelf -h` meanwhile showed a
valid ELF, and `cmp` of the ramdisk passed — **the damage is invisible to any check
except symbol parsing**.

**Attempt 2 — shift correction, but the headers were read at old offsets and written
into a new buffer.** `nm: out of memory allocating 8122899848233501 bytes`.

**Attempt 3 — fixpoint.** First compute `new_e_shoff`, then read **and** write each
header at new offsets, correcting only `sh_offset > modinfo_off` and skipping
`SHT_NOBITS`:

```python
nd = d[:mi_off] + nb + d[mi_off+mi_size:]
ne = e_shoff + delta
for i in range(e_shnum):
    o = ne + i*e_shentsize
    t,  = struct.unpack("<I",  nd[o+4:o+8])
    so, = struct.unpack("<Q", nd[o+0x18:o+0x20])
    if i == mi_idx:            nd[o+0x20:o+0x28] = struct.pack("<Q", len(nb))
    elif t != 8 and so > mi_off: nd[o+0x18:o+0x20] = struct.pack("<Q", so + delta)
nd[0x28:0x30] = struct.pack("<Q", ne)
```

Verification:

```
nm cmupmucal.ko → 2350 symbols (identical to the original)
per-section diff → only ['.modinfo', 818 → 806]
23/23 modules: nm reads, vermagic exact
```

## 03:24 — building boot_mod.img

```
CMP_OK ramdisk + CMP_OK kernel
out/boot_mod.img  25 735 168 bytes  md5 b1e94ec1e9b7e5441f85da0980e6dfe3
```

## 03:35 — bootloop

Flashed to slot B. Result: hang on the logo, `slot-retry-count:b` 3→1.

**Diagnosis:** `CONFIG_PANIC_ON_OOPS=y` + `CONFIG_PANIC_TIMEOUT=-1` — inherited from
`stock.config`. Any oops panics immediately, and the panic **never** reboots. A
crashing kernel hangs on the splash until the hardware watchdog fires; the panic
record into pstore is not written.

Config fix: `PANIC_ON_OOPS=n`, `PANIC_TIMEOUT=10` (via `--set-val`, because it's an
`int`, while `--set-str` silently gave `0`).

## 05:00–05:30 — slot B: clone and the "wiped" BCB

Before accepting the "slot B doesn't boot" conclusion, two things were checked.

**A full A→B clone** — all six partitions (`boot`, `vendor_boot`, `dtbo`, `vbmeta*`).
Result: `retry-count:b` 3→2, i.e. the attempt happened and failed.

**Wiping the BCB via `erase misc`** — the `misc` partition holds the Bootloader
Control Block with boot flags. It was "dirty" from the previous experiments:

```bash
fastboot --set-active=b
fastboot erase misc          # wipes the BCB
fastboot reboot
```

The wipe worked (reset the retry-count), but didn't solve the problem: slot B fell
again.

**The conclusion at that moment:** slot B doesn't boot in any form.

**What turned out later:** the clone was not complete. `vendor_boot_b` had been with
an empty ramdisk all along due to the bootloader bug. The test did not check what it
was supposed to check.

## 05:45–06:37 — a series on slot A: six flashes

All flashes — into `boot_a`, each with an immediate rollback to stock.

| Time | Image | Kernel | Initramfs | AVB footer | Result |
|---|---|---|---|---|---|
| 05:57 | `boot_hb.img` | ours | ours (4.2 MB) | no | no |
| 06:12 | `boot_hb.img` repeat | ours | ours | no | no |
| 06:17 | `boot_hybrid.img` | **stock** | ours (4.2 MB) | no | no |
| 06:20 | `boot_hybrid.img` repeat | stock | ours | no | no |
| 06:23 | `boot_mini.img` | stock | minimal (1.4 MB) | no | no |
| **06:27** | **`boot_mini_avb.img`** | stock | minimal | **YES** | **recovery in 49 s** |

**What each step excluded:**

- `boot_hb` → `boot_hybrid`: replacing our kernel with stock **changed nothing**. So
  it's not the kernel.
- `boot_hybrid` → `boot_mini`: replacing our initramfs with a minimal busybox script
  **changed nothing**. So it's not `init.c`.

After these two exclusions, the only remaining distinguisher was the **AVB footer**,
which stock has and our images don't.

This is said directly in the 06:24 log:

```
Stock kernel + 1.4 MB busybox script = doesn't boot.
```

## 06:25 — AVB: byte-by-byte analysis

```
file size:            67 108 864 (64 MB)
data (kernel+ram):    17 037 782
after data:           50 071 082 bytes, of them nonzero 12 280

AVBf magic at position 67 108 800 (the last 64 bytes):
  version:             1.0
  original_image_size: 17 063 936
  vbmeta_offset:       17 063 936
  vbmeta_size:         2 368
```

**The stock `boot.img` contains an embedded AVB footer + vbmeta.** Our images — not.

## 06:27 — the first success: gluing a foreign footer

Our data + padding + **foreign** vbmeta from stock + **foreign** AVBf footer, with
manually corrected `original_image_size` and `vbmeta_offset`. Result: **recovery in
49 seconds**. The first time in the project.

## 06:32 — control experiment: an empty vendor_boot

After the first success one more condition was checked: a `vendor_boot` with DTB and
bootconfig, but **without a ramdisk**. Result — worse: the phone didn't even reach
recovery. Rollback at 06:37.

This confirmed that the Android first-stage init from `vendor_boot` is mandatory for
booting recovery.

## 06:40 — live diagnostics

The first time `adb shell` worked in recovery:

```
ro.boot.bootreason:        [reboot,recovery]
ro.boot.mode:              [recovery]
ro.boot.verifiedbootstate: [orange]
ro.boot.verifiedbooterror: [ERROR_VERIFICATION]
ro.boot.verifyerrorpart:   [boot]              ← the boot partition is at fault
ro.boot.vbmeta.device_state: [unlocked]
ro.boot.veritymode:        [enforcing]
```

**The mechanism fully recovered:**

1. The bootloader checks `vbmeta_a`.
2. Inside — a `Chain Partition descriptor` for `boot` (key `5f9cdcb2...`).
3. The bootloader goes to check the embedded AVB footer in `boot`.
4. Our footer contains a hash of the stock data → `ERROR_VERIFICATION`.
5. With `orange` the bootloader **does not refuse** to boot, but writes into the BCB
   `bootreason=reboot,recovery` and goes into **fallback recovery**.
6. In recovery, control is taken by **the Android first-stage init from vendor_boot**
   — our `/init` never becomes PID 1.

**Why the footerless images didn't boot at all:** the bootloader, expecting a footer
per the chain-descriptor, can't parse the data boundaries and crashes before handing
control to the kernel. Hence the "silent" hang without a single byte of log.

## 18:32–18:49 — all direct paths through `boot` checked and closed

The attempts were collected into one pass, because after the 05:45–06:37 series only
one distinguisher remained — the AVB footer.

| Time | Scheme | Result |
|---|---|---|
| 18:33 | own RSA4096 key + `add_hash_footer` + `Flags: 3` (HASHTREE_DISABLED \| VERIFICATION_DISABLED) | NO fallback |
| 18:45 | our `vbmeta` with `Flags: 2`, **without** chain descriptors | NO fallback |
| — | `fastboot boot` (without writing to the partition) | NO, stayed in fastboot |

**How this differs from the `vendor_boot` success:** there the hash is checked
directly from `vbmeta`, and `Algorithm: NONE` is accepted by the bootloader. For
`boot` the check goes through the **chain-descriptor**, which points at Google's key
— and the `VERIFICATION_DISABLED` flags in the main `vbmeta` do not cancel that.

The final wording, recorded the same day:

> «`--disable-verity --disable-verification` act, but are insufficient. They disable
> the chain via `vbmeta`, but **do not cancel the self-check of the hash inside the
> AVB footer of `boot`**.»

**Conclusion: `boot` is closed. `vendor_boot` is the only remaining entry.**

## Side find: the `vbmeta_a` discrepancy with the backup

During the analysis it turned out the device holds **not the** `vbmeta_a` that is in
the backup:

```
on the device:  digest 53c65586...
in backup/:      digest bc54bf6d...
```

This is the `vbmeta` that `fastboot` rebuilt during one of the early flashes with the
`--disable-verity --disable-verification` flags.

Practical conclusion: `backup/vbmeta_a.img` is not the reference of what was on the
device by 19 November. On rollback it restores the initial state (which is what's
needed), but comparing the current contents with it as "the same file" is wrong.

## 18:44 — оператор hits the limit

Word for word: "flash it, bagroviy is on line. claude drove off for a 5-hour limit,
I'll curate you personally". The owner becomes the curator.

## 19:04 → 19:11 — a map of all the options

Task: "dig out all the cracks, assemble a list of ALL options, from simple to the
most complex".

A map by complexity levels was composed. Level 0 — already checked and not working
(own `boot`, own `vbmeta`, `fastboot boot`). Level 1 — `avbctl disable-verification`
via recovery, KernelSU. Levels 2–3 — complex.

**Side find of the same moment (unconfirmed):** traces of KernelSU were found in the
working stock recovery:

```
/proc/modules → kernelsu 225280 Live    (the module loaded)
/ksu_config   → bundled=1
/kernelsu.ko  → 413 296 bytes
```

**Couldn't be verified.** Neither in the stock `vendor_ramdisk00` (535 entries), nor
among the 1 363 `.ko` files in the project, nor by the 413 296 byte size was anything
found. The file disappeared together with the stock ramdisk after the first 19
November flash. The claim stays asserted but unconfirmed — if KernelSU really is
sewn into this firmware, it is a separate path to root worth re-checking on a clean
stock.

## 19:18–19:43 — first attempts via `vendor_boot`, all missed

```
19:18  vendor_boot_a <- vb_ours.img     → rollback
19:21  rollback
19:38  vendor_boot_a <- vb_ours.img     → verifyerrorpart still boot
19:43  rollback
```

The 19:38 conclusion: the `boot` error is there **even with the stock image**. So
it's not our `vendor_boot`.

## 19:24–19:35 — `top.md`

The tree of all attempts in an `htop` style: 304 lines. Plus `History-MOGEN-OS.md`
(748 lines) and the Russian version, `ОБЪЯСНЯЛКА` (754 lines).

## 21:54 — the first real shift

`verifyerrorpart` changed from `boot` to **`vbmeta`**:

```
WAS:   ro.boot.verifyerrorpart: boot
BECAME:  ro.boot.verifyerrorpart: vbmeta
```

The error moved up the chain. This meant `boot` was no longer the first suspect, and
confirmed: `vendor_boot` can be placed in `vbmeta` by hash.

## 22:08–22:14 — the structure is correct, no boot

A `vendor_boot` identical to factory in structure was built:

```
vendor_ramdisk00: size=31 754 489  type=0x1 (platform)  ← our init + busybox
vendor_ramdisk01: size= 6 488 748  type=0x3 (dlkm)      ← stock modules
dtb size:         535 818
ramdisk table:    216
```

`vbm2` + `vb2` flashed at 22:14. Result:

```
+15s .. +172s   USB absent
22:17:11        the device disappeared
22:18:24        returned to fastboot
retry-count:a: 1
```

## 22:18 — a wrong conclusion living to this day

Right after the `vb2` failure, a conclusion was made:

> «`vbmeta` must be **signed with Google's RSA4096 key**. Our `Algorithm: NONE` is
> accepted by the bootloader for `vendor_boot`, but not for `vbmeta` — `vbmeta` is
> the root of trust.»

**The conclusion was wrong.** A minute later it was refuted by its own flash. The
`vb2` failure cause was elsewhere — and remained unanalyzed.

Exactly this wrong conclusion later got into `AVB-BYPASS-METHOD-RU.md` as the claim
"`--disable-verification` removes the `boot` check" — and is analyzed in
`03-BYPASS.md`, the "Status relative to the previous version" section.

## 22:19:32 — breakthrough: our `vendor_boot` booted

```
22:19:32  flash vbmeta_a      = vbm3.img (Algorithm NONE, Flags 2, our hash)
          flash vendor_boot_a = vb3_raw.img (the platform fragment with mogged.sh)
22:19:32  reboot
+52s      USB 18d1:d001 → recovery booted
22:22:04  adb works
```

Check:

```
ro.boot.verifyerrorpart: vbmeta       ← not boot
ls -la /system/bin/mogged.sh
-rwxr-xr-x 1 root root 734 2026-11-19 20:18 /system/bin/mogged.sh
```

**Our file is physically in the system.** The ramdisk booted, the Android init ran.

Manual script launch confirmed it executes:

```
$ /system/bin/mogged.sh
/system/bin/mogged.sh: line 6: can't create /dev/kmsg: Permission denied
rc=1
```

The script worked — only SELinux on `/dev/kmsg` got in the way.

**What distinguished `vb3` from `vb2`?** Besides the rebuild, in `vb3` the
`init.recovery.raven.rc` was modified — our service added. The exact reason `vb2`
didn't boot is not recorded in the logs. This remains an open question: perhaps it
was the `.rc` file itself, perhaps something else.

## 22:32–22:44 — polishing to stability

Three more iterations (`vbm5`..`vbm7` + `vb5`..`vb7`) within twelve minutes. Goal: to
make the `.rc` service really start, not just register.

Failed: `init.svc.mogged-init` stayed `[stopped]`. The cause would be found only on
24 November — recovery-init does not register `service` blocks from
`init.recovery.<hw>.rc` at all.

## 23:30 — documenting the method

`AVB-BYPASS-METHOD-RU.md` (504 lines) created. It contained a working procedure, but
with three wrong conclusions, corrected in `03-BYPASS.md`.

---

# Phase 6. 23–24 November — the console

## 22:14 — shift handover

A new model took over the project. The first task — a checkpoint: offline analysis,
no writes to the device.

**Result:** the backups checked (all four md5s matched), the current `vendor_boot`
unpacked, it was found that the `mogged-init` service is **not in the image at all**.

## 22:30 — the first flash

The device in fastboot, permissions granted. The flash passed:

```
vendor_boot_a:  Writing OKAY
vbmeta_a:       Writing OKAY
fetch + cmp:    CMP_VENDOR_BOOT_OK
```

## 23:08 — re-reading the documentation

The owner pointed at `AVB-BYPASS-METHOD-RU.md`, where it was written directly:
recovery boots, our code is in the filesystem, but the service from
`init.recovery.rc` **does not start** — the `on init`/`on late-init`/`on boot`
triggers don't fire for `disabled` services.

The document was right. The service did not start.

## 23:15 — оператор's hypothesis about ro.bootmode

The check gave an exact answer:

```
ro.boot.verifyerrorpart: boot
ro.boot.verifiedbootstate: orange
ro.boot.mode: recovery
ro.boot.bootreason: reboot,recovery
```

The recovery cause is not the `vendor_boot` contents, but **`boot`**, which failed
the check because our `vbmeta` did not contain a Chain Partition descriptor for it.

**Fix:** build `vbmeta` from the stock one with an extension, not from scratch:

```bash
avbtool make_vbmeta_image --algorithm NONE --flags 2 \
  --include_descriptors_from_image backup/vbmeta_a.img \
  --include_descriptors_from_image new_vendor_boot.img
```

Result: `verifyerrorpart` changed from `boot` to `vbmeta`. The full chain of 14
descriptors was preserved.

## 23:43 and 00:02 — an attempt to make MOG-1 a real PID 1

The first approach after `vbmeta` worked: replace `init` inside `vendor_boot`, not
`boot.img`.

```
23:43  MOG-1 copied to raven/out/ramdisk_root/init
00:02  MOG-1 put in place of /system/bin/init
       (binary 598 096 bytes, md5 05aa9258a8595b490f3a460bc97532fb)
       vb_init.img built
00:06  Fallback to fastboot
00:16  «Result: replacing /system/bin/init also gives a fallback»
```

`init` in the stock ramdisk is a symlink to `/system/bin/init`. The target was
replaced with our binary, the symlink left. Didn't help.

**The conclusion this gave:**

> «The bootloader checks the `vendor_boot` structure, not just the hash. Any
> replacement of the key Android-init files breaks the boot.»

Right after this a formulation of the further path appeared:

> «A path remains that we haven't tried and that doesn't touch init: leave the
> Android recovery fully alive, but add our code through an already-working
> mechanism. A wrapper over `/system/bin/recovery` is guaranteed to start.»

This became the working scheme. The check confirmed: in the `vb_CONSOLE.img` image
(02:19), in place of `/system/bin/init` lies the **stock** 3 009 512 byte binary, and
from us — only the `recovery` wrapper (61 bytes), `recovery.real` (176 bytes) and
`busybox`.

**Hence the answer to a frequent question:** MOG-1 didn't "fail to reach a working
build by oversight". It was tried in place of init on 24 November at 00:02, and the
bootloader rejected the image. The working console was obtained another way.

## 00:39–01:13 — searching for the entry point

Tried: `init.recovery.rc` (services not registered), the main `init.rc` (also), `on
early-init`, `on fs`, `class_start`, `ctl.start` (closed to the shell).

**Found:** the wrapper over `/system/bin/recovery` **starts**, because the `recovery`
service is declared without `disabled` and starts automatically.

But the `nc` from the wrapper didn't come up. Cause — SELinux: `u:r:recovery:s0` has
no `bind()` right on TCP.

## 01:13–02:19 — the sepolicy patch

`checkpolicy`, `secilc`, `setools` installed. The binary policy decompiled into CIL
(5.1 MB of text):

```bash
checkpolicy -b -M -C -o policy.cil sepolicy
```

The original rule found:

```
(allow recovery self (tcp_socket (ioctl create)))
```

Only `create` and `ioctl`. No `bind`, `listen`, `accept`.

**The key discovery:** `bind` is not enough — `name_bind` on `port_type` and
`node_bind` on `node_type` are also needed. Without them the kernel rejected the
bind **silently**.

After adding all three:

```
uid=0(root) gid=0(root) groups=0(root) context=u:r:recovery:s0
```

**The console worked.**

## 02:33 — Debian on `userdata` found and mounted

```
/dev/block/sda27 → /tmp/ud   (ext4, 1.5 GB, 369 MB used)
PRETTY_NAME="Debian GNU/Linux 12 (bookworm)"
/usr/sbin/sshd — present, 1 314 416 bytes
```

It had been lying there all along. Until this moment we worked in recovery and never
looked at `userdata`.

## 02:43 — the `raven` script

One command: finds the phone, moves from fastboot to recovery, forwards the port,
checks root.

```bash
raven                          # console
raven "id; uname -r"           # a command
raven --status                 # state
```

## 03:05 — chroot into Debian; 03:11 — `raven-up`

Debian 12 found on `userdata` (`sda27`, 110 GB, ext4, **not encrypted**). Mounted via
overlayfs, a chroot obtained:

```
uid=0(root) gid=0(root) groups=0(root)
PRETTY_NAME="Debian GNU/Linux 12 (bookworm)"
```

## 03:36 — «PTY allocation request failed»

The first SSH attempt gave an error: sshd could not allocate a pseudo-terminal.

The cause was in `devpts`. For a PTY, the master (`ptmx`) and the slave
(`/dev/pts/N`) must be in **one** devpts instance. We had three.

## 04:00–04:30 — the PTY bypass: three levels

**Level 1 — structure.** `/dev/ptmx` was a 5:2 char device, not a symlink:

```
crw-rw-rw- 1 root root 5, 2 /tmp/root/dev/ptmx
```

Fixed: `rm ptmx && ln -s pts/ptmx ptmx` + one `newinstance` devpts.

**Level 2 — ioctl.** A C test written (`posix_openpt` + `TIOCGPTN` + `TIOCSPTLCK`):

```
open ptmx: 3 (OK)
TIOCGPTN: rc=-1 (Permission denied)          ← 0x80045430
TIOCSPTLCK unlock: rc=-1 (Permission denied) ← 0x40045431
```

**Discovery:** the `ioctl`-permission in SELinux is there, but each **code** requires
an explicit allowance via `allowxperm`. The CIL format — `(allowx …)`, the class
outside:

```
(allowx recovery devpts (ioctl chr_file ((0x5441 0x40045431))))
```

After this `TIOCSPTLCK` returned `rc=0`, the slave opened, the write passed.

**Level 3 — `TIOCGPTPEER` and small things.** sshd still crashed. Three final rules:

```
(allow recovery proc (file (read open getattr)))            ← /proc/ngroups_max
(allowx recovery devpts (ioctl chr_file (… 0x5441 …)))      ← TIOCGPTPEER
(allow recovery self (netlink_audit_socket (nlmsg_relay …))) ← audit
```

`0x5441` = **TIOCGPTPEER** — "safely open the slave". Exactly this code was missing:
the base policy rule covered `TIOCSCTTY` (`0x540E`), but not this.

One own error worth recording separately: in the first tests `0x5430` and `0x5431`
were taken for `TIOCGPTN` and `TIOCGPTPEER`. That's wrong — such requests don't
exist, the kernel answers `ENOTTY`. The correct values: `0x80045430` and `0x5441`.
The error cost an extra flash cycle.

**Result:**

```
PTY_OK
/dev/pts/0
uid=0(root) gid=0(root) groups=0(root)
STDIN_IS_TTY / STDOUT_IS_TTY
GNU bash, version 5.2.15(1)-release (aarch64-unknown-linux-gnu)
```

## 04:30 — consolidation

`sepolicy_final.cil` created — 76 lines, **34 rules** (in the source CIL; some merge
after compilation), each with a "why" comment. Checked: compiles, `dontaudit`
preserved (1868), no `typepermissive`.

The `avc2cil.c` tool (C11, no dependencies, `gcc -Wall -Wextra -Wpedantic` without
warnings) converts AVC denials into CIL rules.

## 24 November, day — an incident

In recovery, "Run graphics test" was pressed. The phone ended up in fastboot. The
check showed: **nothing was flashed**, all partitions intact, `userdata` mounts, the
backups untouched. The graphics test writes nothing.

## 26 November — known-good

A snapshot of the working state was taken directly from the device:

```
vendor_boot_a.img   afa61bd9e5c2ec7c2e435bf81ec2ec27   (fetch, matched vb_KT10)
vbm_KT10.img        4d24932a207e9f323acb50ea2654fda5   (fetch restricted, local copy)
```

Rollback no longer depends on what lies in the working folders.

## 26 November — the state at writing time

**Flashed:** `vb_KT10` + `vbm_KT10` (enforcing, 34 rules in the source CIL). The
console works, the PTY works, interactive SSH.

**Ready but not flashed:** `vb_KT10b` — the same image plus the block
`on property:sys.usb.config=adb,ncm` in `init.rc` (a patch for USB networking). The
hash verified, the fragments intact, but a separate "go" is required.

**Not started:** Wi-Fi, persistent storage, telephony, camera, audio, desktop.

**Project artifacts:**

```
raven/ramdisk_new/init.c        — MOG-1, 1964 lines (not in the working build)
recon/patches/sepolicy_final.cil — 34 rules with justification
recon/patches/avc2cil.c         — the AVC → CIL converter, C11
recon/patches/init.rc.adbncm.diff — the USB-networking patch
known-good/kt10/                — rollback
<local>/bin/raven, <local>/bin/raven-up     — automation
```

---

# Summary: what exactly was bypassed

| # | Barrier | Mechanism | How bypassed |
|---|---|---|---|
| 1 | AVB for `boot` | Chain Partition + RSA4096 Google | **not bypassed** — 2 signing schemes + `fastboot boot` |
| 2 | AVB for `vendor_boot` | only sha256, no RSA | rebuilding `vbmeta` with the full chain, `Flags: 2` |
| 3 | UFS FIPS gate | `ufs_pixel_fips_verify` | NOP on `cbnz` + relocation cleanup |
| 4 | FMP/ISE panic | `bl panic` in `ufs-exynos-gs.ko` | NOP + `R_AARCH64_CALL26` → `NONE` |
| 5 | Self-HMAC | `ufs-pixel-fips140.ko` | parameters via `finit_module`, the module not patched |
| 6 | AP watchdog | 4 seconds to reset | `s3c2410_wdt` + `clk_exynos_gs` + `cmupmucal` |
| 7 | vermagic | 202/204 modules under a foreign commit | kernel rebuild from `3c6d0251e1fb` + `.modinfo` patch |
| 8 | devtmpfs | `CONFIG_DEVTMPFS=n` | manual `mknod` |
| 9 | SELinux | `recovery:s0` without rights | 34 rules from real AVCs |
| 10 | PTY | `ioctl` by codes | `allowxperm` on `TIOCGPTPEER 0x5441` + `TIOCSPTLCK 0x40045431` |
| 11 | vendor_boot structure | the bootloader validates | only additive changes |

---

# What didn't work and why

**Our own kernel via `boot`.** AVB for `boot` is enforced even under `orange`. Two
signing schemes were checked — with our own RSA4096 key and `Flags: 3`, and `Flags: 2`
without chain descriptors. Both give a fallback. `fastboot boot` without writing to
the partition is also rejected.

**Replacing `/system/bin/init`.** The bootloader validates the `vendor_boot`
structure more strictly than `avbtool` shows. Replacing key Android files → fallback.

**`usb0`.** The `ncm.usb0` and `ecm.usb0` functions are created in configfs, but the
UDC is held by `adbd` via `ffs`. Freeing the UDC breaks adb — the only channel. There
are no `adb,ncm` triggers in `init.rc`. The patch is ready, not flashed.

**Wi-Fi.** The `/vendor/firmware` firmware is not mounted, `cfg80211` was not checked.

---

## 27 November — how it all ended

Everything above described the search for a path; by this moment it ceased to be
current as a "state". The system now looks like this:

```
PID 1        = init (MOG-1, our C init)
root         = Debian 12 on /dev/block/sda27, 109 GB
processes    ≈ 300
screen       = an HH:MM clock with RGB shimmer (DRM/KMS 1440×3120@60)
               a bash terminal switches: raven-display term
internet     = via USB and laptop NAT: ping 15–49 ms, apt works
python       = absent (purged; the clock syncs via chrony)
Android      = absent (no adbd, ueventd, apexd, system_server)
image        = mog1_v72.img, AVB-signed, 64 MB
```

Done later: Wi-Fi (module and firmware from `super`), touchscreen, buttons, scanner,
vibration. Not done: graphical environment, input from the phone, audio, modem,
camera.

Details on screen and network: **`08-CONSOLE.md`**.

---

# Lessons

**Symptoms deceive.** "UFS stalls 6–24 minutes" was not a stall, but the absence of
a driver. "Silent reset" was not the watchdog as such, but an unloaded watchdog
driver.

**A direct measurement is cheaper than a hypothesis.** All the prior explanations
crumbled from one `strings | grep vermagic` command.

**Check yourself.** The `.modinfo` patch passed `cmp`, but broke the ELF. Only the
`nm` check saved it — symbol parsing, not byte comparison.

**One experiment — one variable.** The "stock kernel + our initramfs" test excluded
the kernel. The "busybox + 20 lines" test excluded `init.c`. After that only one
suspect remained — AVB.

**Rules from data, not guesses.** All 34 SELinux rules (the source CIL) were derived
from real AVC denials under permissive. Guessing one rule at a time — a path to tens
of reflashes.

---

# What follows from this

> **The section was rewritten 27 November 2026.** The previous version claimed that
> "the path through `boot` was closed from the start" and that the platform "doesn't
> let" the MOG-1 approach. **This is refuted.**

The chronology shows otherwise: the path through `boot` **was not closed** — it
required an AVB signature on the image. All first-stage images were built via
`mkbootimg` without `avbtool add_hash_footer`; the bootloader rejected them, the
device returned to fastboot within seconds, and this was mistakenly taken for "init
crashed" or "the platform doesn't let it".

After adding the AVB signature, MOG-1 **worked as PID 1** (ran up to 247 seconds,
until the APC Watchdog fired). The bootloader is unlocked: `ro.boot.verifiedbootstate
= orange`, `fastboot flash boot_a` passes.

### How it ended (27 November, 16:53)

**MOG-1 = PID 1. No Android. Debian 12 is the root. SSH works.**

The final session (27 November) added nine decisive steps to the chronology:

| Time | Event |
|---|---|
| 09:25 | AVB signature → MOG-1 executed as PID 1 for the first time |
| 10:25 | The APC Watchdog prevents living longer than 60–247 s (8 methods) |
| 11:15 | Working Debian via chroot in recovery (SSH, 109 GB) |
| 11:35 | Document revision: 3 systemic lies found and fixed |
| 13:05 | `exynos-pd_el3.ko` reverse → SMC ID `0x82000504` |
| 13:30 | `s3c2410_wdt.ko` reverse → PMU registers (0x1244/0x1444 bit2) |
| 14:20 | CRC extracted from the stock `.ko` → modules load |
| 14:40 | **SMC masking → the watchdog off, MOG-1 lives 12+ minutes** |
| 15:00 | FMP panic defeated (4 `cbnz→NOP` patches) |
| 15:35 | `switch_root` into Debian + systemd exec |
| 16:53 | **SSH into Debian: PID 1 = init, ~305 processes, 109 GB** |

Detailed technical breakdown of each barrier: **`07-BREAKTHROUGH.md`**.

---

# The main lesson of the chronology

**36 versions failed not because of platform complexity, but because of the absence
of an observation channel.** Each test was blind: it wasn't visible whether a module
loaded, whether the code runs, what the SMC returned.

The breakthrough happened when a channel appeared:
1. `misc` (sda3) as a log partition — but it needs UFS
2. UFS came up only after the FMP panic patch
3. The FMP patch was found by a disassembler, not guesses

**Hence the rule:** the first step in any low-level project is to build
observability. Otherwise it doesn't matter how many attempts are made.

---

*The chronology was recovered from the logs of four DSH sessions.*
*Total volume of the source logs: 40.5 MB (3290 + 11560 + 7336 records).*
*The final session: 27 November 2026, 09:00–19:00 (screen and network — after 16:53).*
