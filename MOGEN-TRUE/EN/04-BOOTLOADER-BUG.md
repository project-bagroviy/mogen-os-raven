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

# The "bootloader bug" on slot B: analysis

## Which bug is being analyzed here

**Claim:** `fastboot flash vendor_boot` into the **`vendor_boot_b`** partition
reports `OKAY`, but physically **does not write the vendor ramdisk and the
fragment table** (`vendor_ramdisk_table`). Only DTB and bootconfig — the
fixed-size fields in the header — are written. The same file and the same command
into `vendor_boot_a` pass byte-for-byte correctly.

**Source of the claim:** two documents from 19 November 2026:

- `<local>/MOGEN-OS/Mogged OS отчёт о баге vendor_boot (слот B).md` — 25 lines
- `<local>/MOGEN-OS/Mogged OS vendor_boot bug report (slot B).md` — 126 lines, English

> **Both documents are erroneous** and are not used as sources. Their conclusion
> is refuted below and on the device. If they turn up — do not carry claims over
> from them; the correct picture is in this file.

Both begin with the words: "A bug was found and reproduced". Then a table with
`vendor ramdisk total size: 0` and a byte-for-byte comparison.

**This document's verdict: the bug does not exist.** The claim is based on a
measurement made before flashing. Analysis — below.

**Why this matters.** From the false premise the conclusion was drawn that all
previous experiments on slot B were invalid, and that slot B was possibly
functional. The second part may be true — but it was not obtained from this
measurement.

Further in the document:

- **Part 1** — what was claimed (quotes)
- **Part 2** — five tests on the live device
- **Part 3** — what actually happened (chronology from the log)
- **Part 4** — five methodological traps
- **Part 5** — the correct verification procedure
- **Part 6** — what remained unverified
- **Part 7** — the lesson

## Result in two words

**The bug is not reproducible.** `fastboot flash vendor_boot_b` writes the image
byte-for-byte correctly, including the vendor ramdisk and the fragment table.

The 19 November 2026 claim ("slot B loses the ramdisk") arose from a
**methodological error in the investigation itself**: the file for comparison was
downloaded from the partition **79 seconds before** the flash and was not
re-read after it. A new source was compared against the old state of the
partition.

Below — what was claimed, how it was checked, and what actually happened.

---

# Part 1. What was claimed

From the 19 November report `Mogged OS vendor_boot bug report (slot B).md`:

> «the `fastboot flash vendor_boot` command into `vendor_boot_b` reports `OKAY`,
> but physically does not write the ramdisk and its fragment table
> (`vendor_ramdisk_table`). Only DTB and bootconfig — the fixed-size fields in the
> header — are written.»

Table from the report:

| Parameter | `backup/vendor_boot_a.img` | `vendor_boot_b` after flash |
|---|---|---|
| vendor ramdisk total size | 32 423 742 | **0** |
| vendor ramdisk table size | 216 | **0** |
| table entries | `vendor_ramdisk00`, `vendor_ramdisk01` | **empty** |
| dtb size | 535 818 | 535 818 |
| bootconfig | 77 | 77 |
| header version | 4 | 4 |

And a byte-for-byte comparison:

```
backup/vendor_boot_a.img       a17cbe84aca2b419ca977497fd40b305
out/read_vendor_boot_b.img     4e3e7b5792f63b0e86d286dde7cf1a69
differences: 542 588 bytes
first differences: bytes 25-28 (vendor_ramdisk_size) and 2113+
```

The report concluded:

> «`fastboot flash vendor_boot` into slot B writes only the "simple" part of the
> image and loses the vendor ramdisk + fragment table.»

And revised the earlier conclusion about slot B non-functionality:

> «Slot B is possibly **functional** — we simply never flashed a correct
> `vendor_boot` into it.»

**The second part turned out correct. The first — not.**

---

# Part 2. Verification

All tests were run on 26 November 2026 on the same device; slot A was not touched.

**Conditions:** fast boot environment `fastboot 34.0.5-debian`, `current-slot: a`,
`slot-unbootable:b: no`.

## Test 1 — direct partition name

```bash
fastboot flash vendor_boot_b vb_KT10.img     # ramdisk 38 260 566 B
fastboot fetch vendor_boot_b b_after1.img
```

```
Sending 'vendor_boot_b' (65536 KB)                 OKAY [  1.838s]
Writing 'vendor_boot_b'                            OKAY [  0.315s]
Fetching vendor_boot_b (offset=0, size=4000000)    OKAY [  1.940s]

afa61bd9e5c2ec7c2e435bf81ec2ec27  vb_KT10.img
afa61bd9e5c2ec7c2e435bf81ec2ec27  b_after1.img
```

Byte-for-byte. The ramdisk was not lost.

## Test 2 — the `--slot=b` form

```bash
fastboot --slot=b flash vendor_boot backup/vendor_boot_a.img   # stock first
fastboot --slot=b flash vendor_boot vb_KT10.img                # then ours
fastboot fetch vendor_boot_b b_after3.img
```

```
afa61bd9e5c2ec7c2e435bf81ec2ec27  vb_KT10.img
afa61bd9e5c2ec7c2e435bf81ec2ec27  b_after3.img
```

Both command forms behave identically. No behavioral difference.

## Test 3 — an image 123 times smaller

```bash
fastboot flash vendor_boot_b vendor_boot_my.img   # 542 720 bytes
fastboot fetch vendor_boot_b b_small.img
```

```
Sending 'vendor_boot_b' (530 KB)                   OKAY [  0.017s]
Writing 'vendor_boot_b'                            OKAY [  0.045s]
```

The full md5 doesn't match and **shouldn't**: `fetch` reads the whole partition
(64 MB), while a 530 KB image was flashed — the rest remains from the previous
contents. Prefix comparison:

```
source size: 542720
5fd6a54959749205b97f4f6290b7a123  vendor_boot_my.img
5fd6a54959749205b97f4f6290b7a123  b_small_head.bin (first 542720 bytes)
PREFIX_MATCH_OK
```

## Test 4 — flashing the **active** slot

The most suspicious condition: writing to the slot one booted from.

```bash
fastboot --set-active=b
fastboot getvar current-slot        # → current-slot: b
fastboot flash vendor_boot_b backup/vendor_boot_a.img
fastboot fetch vendor_boot_b b_active.img
fastboot --set-active=a             # restore
```

```
Setting current slot to 'b'                        OKAY [  0.078s]
current-slot: b
Writing 'vendor_boot_b'                            OKAY [  0.250s]
a17cbe84aca2b419ca977497fd40b305  b_active.img
```

Matches the source. Slot activity does not affect the write.

## Test 5 — final: unpack the downloaded one

```bash
fastboot flash vendor_boot_b vb_KT10.img
fastboot fetch vendor_boot_b b_final.img
unpack_bootimg --boot_img b_final.img --out b_fin
```

```
afa61bd9e5c2ec7c2e435bf81ec2ec27  vb_KT10.img
afa61bd9e5c2ec7c2e435bf81ec2ec27  b_final.img

vendor ramdisk total size: 38260566
vendor ramdisk table size: 216
        type: 0x1  name:
        type: 0x3  name: dlkm
dtb size: 535818
vendor bootconfig size: 77

-rw-rw-r-- 1 user user 31771818 b_fin/vendor_ramdisk00
-rw-rw-r-- 1 user user  6488748 b_fin/vendor_ramdisk01
```

**Ramdisk 38 MB, table 216 bytes, both fragments in place.**

## Test summary

| # | Condition | Result |
|---|---|---|
| 1 | direct name `vendor_boot_b` | byte-for-byte |
| 2 | `--slot=b` flag | byte-for-byte |
| 3 | 530 KB image | prefix matches |
| 4 | flashing the active slot | byte-for-byte |
| 5 | unpacking the downloaded one | ramdisk 38 MB intact |

After the tests, slot B was returned to its initial state (`a17cbe84`), the active
slot — `a`, `slot-retry-count:a: 3`, `vendor_boot_a` = `afa61bd9` (untouched).

---

# Part 3. What actually happened

## Chronology from the session log

Recovered from the tool call records of 19 November 2026:

```
05:11:07  fetch vendor_boot_b → out/read_vendor_boot_b.img     ← READ
05:12:26  flash (clone A→B, loop with --slot=b)                ← WRITE
05:16:51  fetch misc, fetch metadata                            (not vendor_boot)
05:32:xx  analysis: comparison with out/read_vendor_boot_b.img  ← OLD FILE
05:46:43  fetch vendor_boot_A                                   (a different partition)
```

**Between 05:12:26 and 05:32:xx there is not a single `fetch vendor_boot_b`.**

The file `out/read_vendor_boot_b.img` has mtime **05:11** — i.e. created 79 seconds
before the flash and not updated afterwards.

`backup/vendor_boot_a.img` (the new source) was compared against the partition
contents as they were **before** the flash.

## What was in the partition before the flash

The file `out/read_vendor_boot_b.img` survived. Its structure:

```
vendor boot image header version: 4
vendor ramdisk total size: 0
vendor ramdisk table size: 0
dtb size: 535818
vendor bootconfig size: 77
```

This is an image **with an empty vendor ramdisk** — a legacy of a deliberate
decision from 16 November, when the Android first-stage init was removed on
purpose.

So slot B held a correctly-formed but ramdisk-empty image. After the flash it
should have been replaced with the full one. That check never happened.

## Why the comparison showed 542 588 differences

The layout of the two images is **physically different**, because the ramdisk has
a different length. The `vendor_boot` v4 structure:

```
header (2128 B, aligned to page_size=2048 → data from 4096)
  ↓
vendor ramdisk            (vendor_ramdisk_size bytes)
  ↓
vendor ramdisk table      (216 B, only if ramdisk_size > 0)
  ↓
dtb                       (535 818 B)
  ↓
bootconfig                (77 B)
```

**The full image (`backup/vendor_boot_a.img`):**

```
header:     0 .. 2127
ramdisk:    4096 .. 32 428 038        (32 423 742 B, starts with LZ4 magic 02 21 4c 18)
table:      32 428 032                (216 B)
dtb:        32 430 080                (535 818 B)
bootconfig: 32 966 656                (77 B)
```

**The empty image (`read_vendor_boot_b.img`):**

```
header:     0 .. 2127
ramdisk:    none (size 0)
dtb:        4096                      (535 818 B, starts with DTB magic d0 0d fe ed)
bootconfig: 540 672                   (77 B)
```

The DTB lies at offset 4096 instead of 32 430 080. All fields after the header
are shifted by 32 MB. So a byte-for-byte comparison at identical offsets yields
tens of thousands of random mismatches — 43 860 separate regions.

**The number 542 588 is an artifact of comparing two images with different
layouts.** It says nothing about the partition contents after the flash.

## About the "control experiment on slot A"

The English version of the report gives a control experiment that makes the
conclusion outwardly irrefutable:

```bash
fastboot flash vendor_boot_a backup/vendor_boot_a.img
fastboot fetch vendor_boot_a out/read_vendor_boot_a.img
cmp backup/vendor_boot_a.img out/read_vendor_boot_a.img
```

> «the files are byte-for-byte identical (MD5 `a17cbe84aca2b419ca977497fd40b305`
> for both)»

Per the log this experiment really was performed — the flash at 05:45, the read at
05:46. It is correct: the file was read **after** the write.

**But it does not save the conclusion.** Two measurements with different
methodology are being compared:

| Partition | When read | Relative to the write |
|---|---|---|
| `vendor_boot_a` | 05:46 | **after** (05:45) |
| `vendor_boot_b` | 05:11 | **before** (05:12) NO |

The asymmetry of the result is explained by the asymmetry of the methodology, not
by a difference between the partitions. A correct control experiment requires an
identical procedure on both partitions — and in my 26 November tests this
condition is met: five flashes into `vendor_boot_b`, the read **always** after
the write, matches in all cases.

## What supports the version

| Sign | Value |
|---|---|
| mtime of `read_vendor_boot_b.img` | 05:11 — before the flash (05:12:26) |
| `fetch vendor_boot_b` after the flash | absent from the log |
| file structure | exactly "empty vendor_boot" — the 16 November state |
| dtb and bootconfig | byte-for-byte match stock (1cc80ca9 / e6425927) — the image is built correctly, just without a ramdisk |
| current check (5 tests) | the flash works in all modes |

**What this is NOT confirmed by:** I have no record "the partition after the flash
contained X". It is impossible to prove retroactively that the 05:12 flash
succeeded — no file from that moment survived. The claim rests on (a) the
measurement was made before the write, (b) the current device behavior is stably
correct.

---

# Part 4. Why such an error arises

Five traps, each of which fired.

## 1. `fetch` does not verify that the write happened

`fastboot fetch` reads the partition. If the file already exists on disk, `fetch`
overwrites it. But if `fetch` fails (timeout, cable disconnect), the old file
**stays in place**, and `head -2` shows only the beginning of the output — the
error at the end may go unnoticed.

Correctly:

```bash
rm -f check.img                      # guarantee the absence of an old file
fastboot fetch vendor_boot_b check.img || exit 1
[ -s check.img ] || exit 1           # file is not empty
```

## 2. `OKAY` in `fastboot flash` means "command accepted", not "write verified"

`Writing 'vendor_boot_b' OKAY` — this is a protocol acknowledgement. It does not
mean the data on the flash matches what was sent. The only way to be sure is to
read it back and compare.

## 3. md5 comparison without considering the moment

`md5sum` shows that the files are different. It does not show **when** each of
them appeared. A file downloaded before the flash is no different from one
downloaded after — by content it is simply "different".

Correctly: look at the `mtime`, or better, delete the file before `fetch`.

## 4. Comparing different-layout images at identical offsets

If one image contains a ramdisk and the other doesn't — all fields after the
header are shifted. `cmp` gives tens of thousands of mismatches, from which it is
impossible to tell what exactly is wrong.

Correctly: compare the **structure** (`unpack_bootimg`), not the bytes. Or compare
bytes only within the header (the first 2128 bytes) plus each component
separately.

## 5. The control experiment with a different methodology

The control experiment formally existed — the same command into `vendor_boot_a`,
read and `cmp`. And it gave the "right" answer: the file matched.

The error is that the **methodology of the two measurements differed**: slot A was
read after the write, slot B — before. The observed asymmetry ("A works, B
doesn't") is fully explained by this difference, without any bug hypothesis.

Rule: a control experiment is only valid with an **identical procedure** on both
sides of the comparison. Otherwise it confirms not a property of the object, but a
difference in the measurement method.

---

# Part 5. The correct flash verification procedure

Universal, for any partition.

> **Implemented:** the working version is in `build/verify-flash.sh` and is called
> after every flash. It checks the size against the partition, unpacks the image
> via `unpack_bootimg` (the "empty ramdisk" trap), does a `fetch` and compare, and
> on mismatch prints exactly the four reasons analyzed in Part 4. Below — the
> original specification from the report.

```bash
#!/usr/bin/env bash
# verify-flash.sh <partition> <image>
set -euo pipefail
PART="$1"; IMG="$2"
TMP="/tmp/flashcheck-$$"
mkdir -p "$TMP"

echo "== source =="
ls -l "$IMG"
md5sum "$IMG"

echo "== layout =="
timeout 10 fastboot getvar "partition-size:${PART}"
IMG_SZ=$(stat -c %s "$IMG")
echo "image size: $IMG_SZ"

echo "== flash =="
timeout 180 fastboot flash "$PART" "$IMG" | tee "$TMP/flash.log"
grep -qE '\bFAILED\b|error:' "$TMP/flash.log" && { echo "FLASH_FAILED"; exit 1; }

echo "== read back (file deleted in advance) =="
BACK="$TMP/back.img"
rm -f "$BACK"                       # ← the key point
timeout 120 fastboot fetch "$PART" "$BACK" || { echo "FETCH_FAILED"; exit 1; }
[ -s "$BACK" ] || { echo "FETCH_EMPTY"; exit 1; }
ls -l "$BACK"

echo "== comparison =="
if cmp -s "$IMG" "$BACK"; then
    echo "RESULT: MATCH"
elif [ "$IMG_SZ" -lt "$(stat -c %s "$BACK")" ]; then
    head -c "$IMG_SZ" "$BACK" > "$TMP/head.bin"
    if cmp -s "$IMG" "$TMP/head.bin"; then
        echo "RESULT: PREFIX_MATCH (image smaller than partition, normal)"
    else
        echo "RESULT: PREFIX_MISMATCH"
        cmp -l "$IMG" "$TMP/head.bin" 2>/dev/null | head -20
    fi
else
    echo "RESULT: MISMATCH"
    cmp -l "$IMG" "$BACK" 2>/dev/null | head -20
fi

echo "== structure of what was read =="
unpack_bootimg --boot_img "$BACK" --out "$TMP/unpacked" 2>&1 | head -20
echo "== structure of the source =="
unpack_bootimg --boot_img "$IMG" --out "$TMP/unpacked_src" 2>&1 | head -20

rm -rf "$TMP"
```

Plus three rules:

1. **Delete the target file before `fetch`.** Otherwise the old one remains on failure.
2. **Check `mtime`.** If the file is older than the flash command — it's about the wrong thing.
3. **Compare structure, not only bytes.** `unpack_bootimg` will show whether the
   component sizes match, even if the layout differs.

## Quick check "is the ramdisk empty?"

```bash
python3 - <<'PY' vendor_boot.img
import struct, sys
d = open(sys.argv[1],'rb').read(4096)
print("magic            :", d[0:8].decode(errors='replace'))
vrs, = struct.unpack('<I', d[24:28])
tbl, = struct.unpack('<I', d[2112:2116])
num, = struct.unpack('<I', d[2116:2120])
dtb, = struct.unpack('<I', d[2100:2104])
bcs, = struct.unpack('<I', d[2124:2128])
print(f"vendor_ramdisk_size      = {vrs}")
print(f"vendor_ramdisk_table_size= {tbl}")
print(f"table_entry_num          = {num}")
print(f"dtb_size                 = {dtb}")
print(f"bootconfig_size          = {bcs}")
print("verdict:", "empty ramdisk" if vrs == 0 else "ramdisk present")
PY
```

The `vendor_boot` v4 header field offsets:

| Offset | Field |
|---|---|
| 0 | magic `VNDRBOOT` |
| 8 | header_version |
| 12 | page_size |
| 24 | **vendor_ramdisk_size** |
| 28 | cmdline (2048 B) |
| 2076 | tags_addr |
| 2080 | name (16 B) |
| 2096 | header_size |
| 2100 | dtb_size |
| 2104 | dtb_addr (8 B) |
| 2112 | **vendor_ramdisk_table_size** |
| 2116 | table_entry_num |
| 2120 | table_entry_size |
| 2124 | bootconfig_size |

---

# Part 6. What remained unverified

An honest list.

| Question | Status |
|---|---|
| Did the 19 November 05:12 flash succeed | Unknown. No record survived |
| Does slot B work with a full `vendor_boot` | **Not verified by boot.** The partition receives a correct image, but whether B actually booted with it was not tested |
| Are there conditions under which the bug arises | Not found. Checked: both syntaxes, sizes 530 KB / 32 MB / 38 MB, active slot |
| Does `is-userspace` (fastbootd vs bootloader) matter | The report had `is-userspace: no`. Same in the tests. fastbootd was not tested |
| Whether a different cable/USB port behaves differently | Not tested |

**Worth checking if an opportunity arises:** boot slot B with a full `vendor_boot`
(our KT10 + stock `boot_b`). This will either confirm B's functionality or give
new data. It was not done because it requires switching the active slot and
verifying boot — a risk to the working system.

---

# Part 7. The lesson

**A conclusion drawn from a wrong measurement is more dangerous than no
conclusion.**

The 19 November report was written confidently, with tables and a byte-for-byte
comparison. It looked like proof. In fact it compared two different objects with
no causal link between them.

The error is not in the logic — the logic is correct. The error is that **the
source fact was not checked**: does the measured file contain the state it claims
to.

A rule worth adopting: **before any conclusion about a write — re-read and make
sure what was read appeared after the write.** The file's modification time,
deletion before `fetch`, the `-s` check — three seconds of work that cost several
hours of wrong direction and one false conclusion in the documentation.

The second part of the report's conclusion — "slot B is possibly functional" —
turned out correct. But it was obtained from a false premise, and that makes it a
careless guess, not knowledge.

---

*The document describes the state as of 26 November 2026.*
*All tests were run on a Google Pixel 6 Pro (`raven`), fast boot environment
`fastboot 34.0.5-debian`. Slot A was not touched.*
