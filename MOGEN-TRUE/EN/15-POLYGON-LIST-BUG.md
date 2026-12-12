# Document 15 — GPU bug tri1 (current state)

> Updated 2026-12-12 (reviewer agent-5's session). Contains EVERYTHING proven over
> ~20 rounds of diagnostics, plus the DO-NOT-replay list. The ORIGINAL hypothesis
> "a corrupted byte in the Polygon List address" — DISPROVEN (it was a false
> trail, see §5).
>
> Status: **localization is not complete. The "hypothesis → env-test → dump field
> by field" method is EXHAUSTED.** From here on — only an automated
> pandecode/trace diff.

---

## 0. Symptom (unchanging)

The `tri1` test: a red triangle in an FBO 256×256, then readPixels.
**The FBO texture after drawing = all zeros (red≈5, not 2048).**
The fullscreen read batch crashes with `fsdc IR VA 0`.

Pipeline: vertices → tiler → fragment → tile writeback. The first three stages
work. **Only the final "tile → memory/texture" writeback breaks.**

---

## 1. EXACTLY PROVEN FACTS (do NOT replay)

### 1.1 The shader PUTS red into the registers before BLEND (but it is NOT proven that BLEND consumed it correctly)
- The fragment binary (decoded per `valhall/ISA.xml`, 64-bit instructions = word[2i]|word[2i+1]<<32):
  `LD_VAR_IMM → F32_TO_S32 ×3 → CSEL.u32 → MKVEC.v2i8 ×2 → MOV.i32 ×2 → TEX_FETCH → ATEST → BLEND → IADD_IMM.i32 → BRANCHZI`
- In the staging registers before BLEND: `r0=0x3c00` (R=1.0 f16), `r1=0x3c000000` (A=1.0 f16).
  **BUT this is only "values in registers", NOT proof that BLEND actually read
  them as an f16 color** (regfmt was `auto`, and forcing f32 did not help — §2).
  The boundary "registers ≠ correct BLEND interpretation" remained unverified.
- FAU is correct: `u2.w0` = word 4 = `0x3c00`. **IMPORTANT about numbering:** the
  uniform index `uN` = 64-bit FAU entry N = 32-bit words [2N, 2N+1]. I.e. `u2` =
  word 4, NOT 2. (everywhere in the code a single `>>1`:
  `bi_fau(BIR_FAU_UNIFORM|(idx>>1))` → packer `(idx>>1)<<1` → disasm `value>>1`).

### 1.2 The descriptors are decoded per v9.xml and look correct — but FULL match with panvk is NOT verified
**LIMITATION:** a byte-for-byte comparison with working panvk was NOT done with a
tool (the dumps are incompatible in byte-order, see §3.1). Below is "decoded
correctly per v9.xml", NOT "proven to match panvk".
- **RT** (`RGB Render Target`, v9.xml:1225): `internal_format=R8G8B8A8(1)`, `writeback_format=R8G8B8A8(19)`,
  `writeback_block_format=AFBC Tiled(13)`, `write_enable=1`, `memory_format=0xED000` (RGBA8 TB, `Raw=0`).
- **blend** (`Blend`, v9.xml:591): `Mode=Opaque(1)`, `NumComps=4`, `rt=0`,
  `conversion.memory_format=0xED000` (correct RGBA8), `Raw=0`.
- `render_target_mask=1` (`pan_jm.c:1235-1236` — `outputs_written&fb_rt_mask` = `0x10 & 0x1` = 1).
- FBO BO: the store writes to `0x7ef7fb7000` = the same BO we read (GPU-VA = CPU-VA, verified).

### 1.3 Submit/dependencies are correct
- The DATA dependency fragment←tiler EXISTS (`pan_jm.c:228-234`, `dep_type=1=DATA`).
- Submit is synchronous: the tiler is awaited (`mog_kbase_jm_submit` waits for the event, `pan_jm.c:385`).
- v9 `top=2MiB` is already set (`pan_jm.c:1006-1009`, like zenithblue jm-v9-023).
  (Clarification: `top` is the upper bound of the **tiler heap region** for the
  polygon list, cap 2MiB per kbase GROW_ON_GPF. NOT "polygon list size" and NOT "a
  pointer to the tile data for BLEND". BLEND does not touch the tiler heap.)

### 1.4 FBO layout/malisize — NOT closed (the main open hole, see §7.2)
- Per the code: `kbase_kmod.c:317` → `afbc_features=0` → `pan_props.c:97`
  `pan_query_afbc=true` → `has_afbc=true` → `panfrost_best_modifier` =
  `DRM_FORMAT_MOD_ARM_AFBC` (Tiled, SC). The RT descriptor indirectly confirms
  this (`writeback_block_format=13=AFBC Tiled`).
- **LIMITATION (two, both lead to a candidate that was NOT tested):**
  1. The actual `rsrc->image.props.modifier` was NOT read by the dump (only
     inferred from the code).
  2. **The physical BO size was not checked against the AFBC expectation.** AFBC
     operates on 16×16 blocks with header+body; if the allocation is for plain
     `width*height*4`, while RT/blend declare AFBC Tiled, then BLEND writes in the
     AFBC layout over a buffer the reader doesn't see (or the write goes past the
     header/body). This is **NOT an eliminated fact** — the BO size was simply
     never measured against the modifier expectation.

### 1.5 The fragment really SHADES (3 patterns)
- A (normal triangle): `w0..1 = f81ff500 00ff007e` (filled), desc bottom=7ef8010400 top=7ef81ff480.
- B (empty viewport=0): w0..1 = 0.
- C (degenerate): w0..1 = 0, but the tiler worked (bottom 7ef8010000).
- The marker `w1[63:56]=0xff` = **a coverage sign** (255 = all cells), NOT address corruption.

---

## 2. FALLEN BY FACT (with result)

| Class | What | Result | red |
|---|---|---|---|
| Corrupted Polygon List byte | byte arithmetic | `0xff`=coverage marker, NOT corruption (§0) | — |
| FB Width/Height as the source of 0xff | analysis | speculation, coincidence of value 255 | — |
| One shared tiler_heap→overwrite | analysis | separate allocation (bottom shift), wrong | — |
| resolve/post_frame (MSAA) | vs panvk | not needed for non-MSAA | — |
| clean_tile_write_enable | `MOGEN_CLEAN_WRITE=1` (RT bit31 set 0x08→0x88) | not the root cause | 6 |
| CRC/Transaction Elimination | `MOGEN_NO_CRC` | already off on G78 (`pan_resource.c:799`) | 6 |
| render_target_mask | dump | =1 (correct) | — |
| blend w0 bit3 | `MOGEN_BLEND_BIT3` | not the root cause | 6 |
| L2-flush before the fragment | `MOGEN_L2FLUSH` (Cache Flush Job) | not the root cause (only treats the SP-fault) | 6 |
| L2-flush after the fragment | `L2FLUSH_AFTER` (frag→cf) | not the root cause | 5 |
| CPU-cache MSYNC/CSYNC | CPU invalidate framebuffer after | not the root cause (GPU really doesn't write) | 5 |
| regfmt of the binary auto→f32 | `MOGEN_BLEND_F32` (binary `b0…`→`b2…`, byte1 0x03→0x23) | not the root cause | 5 |

**Key conclusion from the L2-flushes + CSYNC:** this is NOT "the GPU writes but
the CPU doesn't see it" — **the GPU really does not write the tile to the
texture** (after a full CPU-cache invalidate it is still zeros).

---

## 3. Methodological ERRORS (do not repeat)

1. **Manual byte interpretation without a tool** — TWICE led down a false trail:
   - FAU index: `u2` was mistakenly read as "index 2" (actually word 4, a `>>1`
     multiplier from 64-bit addressing).
   - BLEND w0/w1: the panvk and our dumps were captured at DIFFERENT
     offsets/byte-order → "Mode=Shader vs Opaque" was a phantom.
   **Rule: only pandecode/disassembler, the SAME one for both sides.**

2. **"From hypothesis", not "from diff with the reference"** — 20 rounds of
   guessing by flags instead of a byte-for-byte comparison with working panvk.
   The diff was proposed as early as step B/C, but not done with a tool.

3. **Confusing "the value is in the register/descriptor" with "the hardware
   consumed it correctly".** We took "r0=0x3c00 = red is present" for "BLEND
   correctly wrote red", although these are different things (regfmt=auto
   precisely indicated that the "register→color" contract was unclear). The same
   with "the descriptor decodes correctly" ≠ "matches working panvk
   byte-for-byte" (the dumps are incompatible, §3.1).

---

## 4. The ONLY unexhausted fact

**The tile-store in the binary itself has NOT been verified by full tool-based
disassembly.** Only 2 of ~8 fields were decoded by hand: opcode (0x7F=BLEND) and
regfmt/vecsize. Remaining UNDECODED (completely unknown):
- staging registers (sr_count / sr_wcount) — what is REALLY in the staging
  registers at the moment of BLEND,
- the blend-descriptor source (the first 64-bit src) — which FAU/blend it points to,
- sample coverage (the second src) — the coverage mask.

Final instructions (raw bytes, for TOOL-based disassembly):
- OURS:    `b03c00f0 787f4008`
- PANVK: `323c0084 787f4008`

**Precision about the opcode (important not to confuse):** the opcode for BOTH =
`0x7F` = BLEND (in bits[48:56], mask 0x1FF). `0xf0` (ours) and `0x84` (panvk) are
the **low byte [7:0]**, i.e. a fragment of the staging-registers/coverage
encoding, NOT the opcode. Not "BLEND vs another opcode", but "BLEND vs BLEND with
different staging/coverage operands".

Of the 2 hand-decoded fields, the difference = `regfmt auto(0) vs f32(2)`
(vecsize v4 for both). BUT `MOGEN_BLEND_F32` really set f32 in the binary
(`b0…→b2…`) and did NOT help → so the cause is not regfmt, but one of the
UNDECODED fields (staging/coverage/blend-desc) or somewhere else. The exact
difference cannot be established without full tool-based disassembly — by hand
only the tip of the iceberg is visible.

---

## 5. Where old conclusions turned out FALSE (rescinded)

- **"Byte b6 (bits[55:48]) of the Polygon List address is corrupted = 0xff
  instead of 0x00"** — FALSE. This is `w1[63:56]` of the Polygon List field = a
  coverage marker (255), NOT a corrupted address bit. The address `0x7ef81ff500`
  is correct; the field is **output** (filled by the fragment), not input.
- **"The fragment gets an empty/shifted overlay"** — FALSE. The fragment finds
  the overlay and shades (§1.5).
- **"0xff from FB Width/Height"** — FALSE (coincidence of value).
- Everything from "§7 Where to fix" of the old version — not applicable.

---

## 6. Current status in one phrase (with an honest caveat)

**The descriptors/masks/submit/layout are decoded per v9.xml and look correct,
the shader puts red into the registers — but there is NO full byte-for-byte
match with working panvk (not verified with a tool), and none of the ~15 checked
classes explains the empty texture. The most likely unverified place is the
boundary "BLEND consumes the staging registers → writes the tile", which requires
full tool-based disassembly.**

---

## 7. NEXT STEPS (by priority)

1. **Automated pandecode/trace diff** (NOT by hand, NOT field by field):
   `PAN_MESA_DEBUG=trace` + `pandecode` on **both** (our GL + panvk), dump the
   full DCD + binary + blend, and diff with a tool (`diff`/`xxd`). Eliminates both
   methodological errors at once. Focus: **staging registers and BLEND coverage**.

2. **Check the BO size against the AFBC expectation** (the main unclosed
   candidate, see §1.4):
   - dump `rsrc->image.props.modifier` (one `fprintf` line),
   - dump the actual `bo->size` and compare with the `pan_afbc`/SLICE layout: if
     modifier=AFBC, but the BO size ≈ `width*height*4` (without header/body
     superblock padding) — **an allocation desync is found**: BLEND writes in the
     AFBC layout over a plain buffer. This explains the emptiness with all the
     descriptors valid.
   - Compare with panvk (which correctly allocates AFBC via panvk_image).

3. **In parallel (practical result):** bring Phosh up over panvk through the
   wlroots vk-renderer, bypassing our broken GL tile-store → gives 120Hz Phosh
   regardless of the GL bug solution.

4. (fallback) Build Gallium from ref-build and run triangle — distinguishes "our
   mogged patch" vs "fundamental kbase v9".

---

## 8. Our unconditional patches in mogged-mesa (only 2, both harmless)

1. `pan_resource.c:799` — `panfrost_should_checksum` → return false for G78 (CRC
   off). Matches panvk, does not break store.
2. `pan_jm.c:981` — `memset(t.cpu, 0, pan_size(TILER_CONTEXT))` before pack. Harmless.

Everything else is either `fprintf` (dumps) or under the `MOGEN_*` env (inactive
by default).

**IMPORTANT:** besides these two, `pan_jm.c:315-357` has a LARGE unconditional
MEM_SYNC block (`CPU_CACHE_FLUSH` over all BOs before submit) — this is a WORKING
kbase-coherency patch that does NOT touch the store logic, but it must be taken
into account when diffing "our patch vs upstream".
