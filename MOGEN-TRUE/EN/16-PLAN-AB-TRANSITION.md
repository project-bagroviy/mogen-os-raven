# PLAN-16 — Deterministic transition A(pandecode-diff) → B(Phosh via panvk)

> Compose 2026-12-12. Based on the facts of doc-15 + an environment check.
> Principle: every condition is VERIFIABLE and MEASURABLE (file created, size>0,
> pid alive, "F-PASS" output). NO "I see/probably/we'll try": only IF condition →
> THEN action.

## Verified environment facts (unchanging at plan time)

- The pandecode BINARY (trace decoder) — **ABSENT** in both mesa trees.
  Only present: `pan_trace.c` (the trace generator in the driver) and
  `libpandecode-arch-*.a` (a static lib in ref-build, part of the driver, NOT an
  external tool). There is no standalone decoder.
- wlroots: no sources and no .deb on the host. Debian 12 ships wlroots 0.15 =
  `libwlroots.so.10` WITHOUT the vulkan-renderer (the reason a 0.17 = `.so.12`
  rebuild is needed to go around GL).
- The panvk reference (working): `<local>/ref-build/build-panvk/src/panfrost/vulkan/libvulkan_panfrost.so`.
- sysroot: `<local>/mesa-bw/sysroot` (present), cross-file `aarch64-cross.txt`, clang aarch64.
- Phone: charging, the network recovers.

---

# BRANCH A — pandecode/trace diff (only if pandecode or an alternative is available)

## A0. PRE-CONDITION (resolved BEFORE starting A, on the host, WITHOUT the phone)

IF `libvulkan_panfrost.so` (the reference) exists (VERIFIED: yes)
AND the pandecode binary is NOT found (VERIFIED: yes)
THEN: build pandecode OR find an alternative. Actions A0.1–A0.3 strictly in order.

### A0.1. Try to find pandecode in mesa (cheap, 5 min)
Search command (run it; result = MEASURABLE: path to the binary OR "no"):
```
find ~/ -maxdepth 8 -name 'pandecode' -type f 2>/dev/null
find ~/ -maxdepth 8 -name 'pan_pretty_print*' 2>/dev/null
```
IF the `pandecode` binary is found → THEN go to A1.
IF NOT found → THEN A0.2.

### A0.2. Build pandecode from ref-build mesa (30–60 min, host only, not the phone)
Known: pandecode.c SOURCE is not in the trees (verified). So a standalone build
is impossible without downloading. Therefore the AVAILABLE alternative — the
genxml decoder (`libpandecode-arch-v9.a`) is already built in ref-build. Use it
NOT as a binary, but via `decode_common`/`pandecode_log` inside the driver: the
action = do NOT build separately, but enable `PAN_MESA_DEBUG=trace` and decode via
`pandecode_abort_on_fault`/`pandecode_dump_mappings` (already present in panvk
gpu_queue.c:230-234).

IF "build pandecode" is impossible within 60 min (no source, no network) → THEN
TRANSITION to B (see the A-failure condition at the bottom).

### A0.3. Alternative without pandecode: gfxrecon (only if there is a network and a binary)
IF `gfxrecon-replay`/`gfxrecon-capture` are ABSENT and there is NO network → THEN
TRANSITION to B.
IF gfxrecon is available → THEN capture panvk (working) and our GL, `gfxrecon-info`
diff. (Low priority; does not block B.)

## A1. Capture the trace (only if A0 produced a decoder)

### A1.1. Our GL (tri1):
```
PAN_MESA_DEBUG=trace PAN_MESA_TRACE_FILE=/tmp/gl_tri.trace ./tri1
```
SUCCESS CONDITION A1.1: the file `/tmp/gl_tri.trace` is created AND `stat -c%s` > 0.

### A1.2. The panvk reference (Vulkan triangle client):
```
VK_ICD_FILENAMES=<local>/ref-build/build-panvk/src/panfrost/vulkan/../... .
PANVK_DEBUG=trace ./<vulkan-triangle-client>
```
SUCCESS CONDITION A1.2: the trace file is created AND >0, AND the output contains
"F-PASS" (the reference draws red).

## A2. Decode BOTH with one tool

Command (the pandecode path = the result of A0):
```
pandecode /tmp/gl_tri.trace  > /tmp/gl_dec.txt
pandecode /tmp/vk_tri.trace  > /tmp/vk_dec.txt
```
SUCCESS CONDITION A2: both `/tmp/*_dec.txt` are created AND >0 lines.

## A3. Tool-based diff (NOT by hand)
```
diff -u /tmp/gl_dec.txt /tmp/vk_dec.txt | head -200
```
Focus fields (check exactly these, per doc-15 §4):
- BLEND staging registers (sr_count/sr_wcount),
- the blend-descriptor source (the first 64-bit src),
- sample coverage (the second src),
- regfmt/vecsize of the final tile-store (`0xf0` vs `0x84` in the low byte).

SUCCESS CONDITION A3: `diff` produced EXACTLY ONE meaningful difference in the
tile-store/DCD (not address noise).

## A4. FULL SUCCESS CONDITION OF BRANCH A
IF a single difference in the tile-store/DCD is found, describing "BLEND does not
write the tile" → THEN fix that field, rebuild, run tri1, criterion: `red≈2048`
(not 5). Done.

## A5. BRANCH A FAILURE CONDITION → TRANSITION to B
The transition happens on ANY of:
1. pandecode/gfxrecon is not built and not found within 60 min (A0.2), OR
2. no network to download the pandecode source/tool, OR
3. `diff` produced no meaningful difference (only address/regalloc noise), OR
4. 90 minutes passed since A started without captured trace files (condition
   A1.1/A1.2 not met).
THEN: UNCONDITIONALLY switch to BRANCH B. Do NOT return to manual candidates.

---

# BRANCH B — Phosh via panvk/wlroots-vk (working around the GL bug)

## B1. Rebuild wlroots with the vulkan renderer

### B1.0. PRE-CONDITION (hard)
IF there is NO network (cannot download wlroots sources + dependencies) → THEN the
B-branch is IMPOSSIBLE. Record this fact and STOP (report: "B requires network,
network is absent").
IF there is a network → THEN B1.1.

### B1.1. Get the wlroots sources:
Version = compatible with the installed `libwlroots.so.12` (phoc is built against
.so.12 → wlroots 0.17.x is NEEDED, the one that gives soname .so.12). Version
check WITHOUT guessing:
```
# on the host: what phoc is built against (NEEDED):
objdump -p <local>/MOGEN-OS/display/phosh 2>/dev/null | grep -i wlroots
file /path/to/libwlroots.so.12 2>/dev/null
strings /path/to/libwlroots.so.12 | grep -iE 'wlroots [0-9]|WLR_VERSION' | head
```
SUCCESS CONDITION B1.1: the EXACT wlroots version is determined (e.g. 0.17.1),
the source is downloaded (tar.gz), unpacked.

### B1.2. Build wlroots under the sysroot with vulkan:
```
cd wlroots-<ver>
meson setup build --cross-file <local>/mesa-bw/aarch64-cross.txt \
  -Drenderers=gles2,vulkan -Dxwayland=disabled -Dexamples=false \
  --prefix=/usr --sysconfdir=/etc
meson compile -C build
```
SUCCESS CONDITION B1.2: `build/libwlroots.so.<soname>` is created AND
`meson configure build | grep renderers` = gles2,vulkan.

### B1.3. Check vulkan presence in the built wlroots (MEASURABLE):
```
strings build/libwlroots.so.12 | grep -i 'vulkan\|wlr_renderer.*vulkan' | head
```
SUCCESS CONDITION B1.3: the output contains `wlr_vulkan` / vulkan-renderer symbols.
IF there are NO vulkan symbols → THEN the build failed → report the reason, do NOT
continue.

## B2. Hook up the panvk ICD + run phoc through vulkan

### B2.1. Lay out the artifacts:
- `libwlroots.so.12` (new, with vulkan) → over the installed one.
- `libvulkan_panfrost.so` (reference) → into the device's ICD directory.
- The ICD JSON → points at libvulkan_panfrost.so.

### B2.2. phoc launch env (CONCRETELY):
```
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/panfrost_icd.json \
WLR_RENDERER=vulkan \
WLR_BACKEND=drm \
phoc -E
```
SUCCESS CONDITION B2.2: the `phoc` process is running (pid alive >5s), no
`wlr_vulkan`-failed in the log.

### B2.3. Success criterion of B (MEASURABLE):
IF `phosh` renders and the wlroots log has the line "Using vulkan renderer" OR
FPS≈120 → THEN BRANCH B SUCCEEDED. Done — the GL bug is worked around.

### B3. BRANCH B FAILURE CONDITION → FINAL STOP
IF B1.0 (no network) OR B1.2 (build fail) OR B2.3 (phosh doesn't render through
vulkan) → THEN: record the failure reason in doc-16 and STOP. The GL bug
diagnostics = POSTPONED (full context in doc-15 §1–§8 + this plan A for a future
run with pandecode).

---

# FINAL TRANSITION SCHEME (one line)

A0 (decoder?) → [none within 60min] → B1 → [no network/build fail] → STOP.
A0 → [present] → A1 → A2 → A3 → [diff gave a difference] → fix → "red≈2048" = DONE.
A0..A3 → [diff gave nothing / >90min] → B1 → B2 → [phosh vulkan 120Hz] = DONE (workaround).
Any branch on failure reaches an EXPLICIT endpoint (fix / workaround / STOP with a documented reason).

---

# Appendix: CONCRETE FIXED VALUES (the executor makes no decisions)

## Already known (captured earlier, do NOT re-capture):
- soname of the installed wlroots = **`libwlroots.so.12`** → compatible version **wlroots 0.17.x** (the one giving soname .so.12).
- phoc is built against `.so.12` (NEEDED libwlroots.so.12) → the source version to rebuild = **0.17.x strictly** (NOT 0.18+, otherwise the soname changes to .so.13 and phosh won't start).
- The reference ICD json (on the device) = **`/etc/vulkan/icd.d/panfrost_icd.aarch64.json`** (library_path = `/usr/local/lib/libvulkan_panfrost.so`).
- The reference panvk .so = **`/usr/local/lib/libvulkan_panfrost.so`** (30 MB, zenithblue, F-PASS).
- The offscreen Vulkan client (working, F-PASS): **`/root/gl/vktri`** (compiled from offscreen/triangle.c, takes the path to the ICD .so).
- The GL test: **`/root/gl/tri_pat`** (+ `tri1`), run env:
  `LD_LIBRARY_PATH=/root/gl MOGEN_KBASE_NODE=0 MESA_LOADER_DRIVER_OVERRIDE=panfrost`.

## Capture ONLY when SSH is restored (once, record here):
- `objdump -p /usr/bin/phoc | grep NEEDED | grep wlroots` → the exact soname (expected `.so.12`).
- `strings /usr/lib/aarch64-linux-gnu/libwlroots.so.12 | grep -i 'wlroots [0-9]\.[0-9]'` → the exact minor version (0.17.x).
- The host RNDIS interface name for the network: `ip link | grep -iE 'usb|enx'` → usb0/iphone… (for NAT).

## Fixed artifact names for branch A (do NOT change):
- GL trace: `/tmp/gl_tri.trace`
- panvk trace: `/tmp/vk_tri.trace`
- decodes: `/tmp/gl_dec.txt`, `/tmp/vk_dec.txt`
- panvk trace command: `VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json /root/gl/vktri /usr/local/lib/libvulkan_panfrost.so` → expected output `F-PASS`.

## Success criteria (numeric, not "by eye"):
- A1.1/1.2: the trace file is created AND `stat -c%s` > 0.
- A3: `diff` contains EXACTLY 1 meaningful block (tile-store/DCD), not address noise (address differences `0x…` = noise, ignore).
- A4: `red` in the tri1 output ≥ 2000 (not 5).
- B2.3: the "Using vulkan renderer" line in the wlroots log OR the phosh pid alive >30s with `WLR_RENDERER=vulkan`.
