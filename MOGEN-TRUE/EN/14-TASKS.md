# 14-TASKS.md - the long backlog of tasks

Updated: 2026-12-09; clarified: 2026-12-10 15:30 (T-03 — explicit items 6 and 7)
Maintained by: agent `lead`
Rule: no task from here starts without explicit agreement with the critic and the
user's supervision. First agreement, then action.

---

## T-01. Kernel rebuild with CONFIG_REGULATOR_SLG51000=y

**Status:** POSTPONED. The `kernel-reviewer` critic's verdict — IMPROVEMENTS ARE
NEEDED (4 blocking conditions). Details: `reports/kernel-review.md`.
[UPDATED 2026-12-10] The file `reports/kernel-review.md` is not in the current
copy of `FOR_GIT/reports/` — the critic's verdict is reproducible only from the
text of this section.
The user allowed the launch, but on the condition of:
(a) full agreement with the reviewer-critic on all nuances,
(b) user supervision,
(c) running at a convenient time, not now.

### Why

[CORRECTED 9 December] The task is needed **only for the camera sensors**, not
for the flashlight. The flashlight does not depend on `CONFIG_REGULATOR_SLG51000`
at all: `flash@0` is powered via `enable-gpios` (see T-04). The previous wording
"camera and flashlight" was wrong.

For the sensors — this is the only path. Five alternatives were checked and closed:

| Path | Why it doesn't work | Proven by |
|---|---|---|
| sysfs `/sys/class/leds` | `CONFIG_LEDS_LM3642 is not set` | camera-flash |
| module `lwis.ko` | **DISPROVEN**: with `CONFIG_MODVERSIONS=y` the version string is ignored, CRCs are compared. `kernel-reviewer`: 1398 entries, 0 mismatches. The module possibly loads even now | kernel-reviewer |
| V4L2 | no `/dev/media*`, no camera `/dev/video*` | camera-flash |
| external regulator module | `devm_regulator_register` crashes the system on this build (3 of 3 attempts) | camera-live |
| platform regulator without a DT node | `lwis` searches by phandle via `of_find_regulator_by_node()`, won't find it | camera-dt |

[FACT] `CONFIG_REGULATOR_SLG51000 is not set` confirmed in `/proc/config.gz`.
[FACT] The DT is correct. The hypothesis about "nonexistent phandles" is
disproven: the references point at existing `slg51000@75` nodes. The actual
values are `0x32c`/`0x355`/`0x356` (checked per `live.dts:17154-17156`), not
`0x32d`/`0x356`/`0x357`: the overlay offset is `0x2ee`, not `0x2ef`. The
regulators exist in the tree; there is no one to service them.

### Main risk: the device can be lost irreversibly

| Risk | Fact | Consequence |
|---|---|---|
| `fastboot fetch` blocked | for all partitions | **the backup is taken anyway**: `mknod` + `dd` from Debian; on 9 December both slots were dumped at 67 108 864 B each |
| Spare slot | `boot_b` **exists** (`/dev/sda21`, 67 108 864 B), the kernel is identical to slot A, but the ramdisk holds Android+KernelSU | do not count it as a backup of our system |
| Writing `boot`/`vendor_boot` is needed | otherwise there will be no own kernel | a mistake = a brick |
| `PANIC_ON_OOPS=y` | any oops = panic | no traces, no diagnostics |
| `CONFIG_BUG_ON_DATA_CORRUPTION=y` | `CHECK_DATA_CORRUPTION` does `BUG()`, not `WARN()` | the slightest memory corruption = instant panic |
| `CONFIG_DEBUG_LIST=y` | list_add/list_del checks | the common kernel structures under strict control |
| pstore empty | no traces of panic | the cause cannot be recovered after the fact |

### What MUST be checked before the launch (checklist for the critic)

1. [x] Take a full dump of all accessible partitions. Record the md5s.
       **DONE 9 December**: `boot_a` and `boot_b` dumped via `mknod` + `dd`.
       IMPORTANT: `raven/backup/boot_a.img` is, by content, slot B, not A —
       see the warning in `docs/current/12-BACKUPS.md`. Before flashing, re-dump
       the active slot A.
2. [ ] Verify the kernel version: `6.1.134-android14-11-g66e758f7d0c0-ab13748739`.
       The build source MUST give the same vermagic, otherwise `lwis.ko` and the
       other vendor modules drop, and the phone loses cameras, touch, display — everything.
3. [ ] Check that the kernel builds with `CONFIG_REGULATOR_SLG51000=y` without
       other changes (config diff).
4. [ ] Build `vendor_boot` (if needed) and `boot`, compare sizes with the original.
5. [ ] Check that we don't touch `dtbo` — it is correct.
6. [ ] Decide in advance how to roll back if it doesn't boot. Do not start without this.
7. [ ] Charge before flashing: at least 50%. NOT 11%.
8. [ ] Make sure reports are in Cyrillic/Russian, without emoji.

### What MUST NOT be done within this task

- touch `dtbo`, `vbmeta`, `super`, `persist` — only `boot` (and `vendor_boot`, if
  really required)
- change the slot (`--set-active`)
- load kernel modules before the rebuild — proven to crash the system
- run without an agreed rollback plan

### Expected result

`CONFIG_REGULATOR_SLG51000=y` -> `slg51000@75` binds -> LDOs appear in
`/sys/class/regulator` -> the camera nodes exit `-EPROBE_DEFER` -> `lwis` can bind
-> camera and flashlight become possible.

This is still NOT a guarantee that the SLG51000 will answer on I2C: [FACT] right
now `0x75` gives NO ACK, and `dlg,pu-gpios` (gpio 504) is not requested by anyone.
But it is a necessary condition, without which there is nowhere to move.

---

## T-02. Finish panvk for arch 9 + JM (Mali-G78)

**Status:** postponed, large volume.

[FACT] In Mesa 5a07217f, version 9 in panvk is incomplete:
- no `update_tls` for JM (only in `csf/`)
- no `state.gfx.tsd` (declared only at `PAN_ARCH >= 10`)
- no `flags_2` in `genxml/v9.xml`
- `mesa_class` does not build `panvk_v9_*`

Workaround: Gallium (OpenGL) for arch 9 is built and brought to context creation,
see `09-GPU.md` §8.5. No drawing yet.

## T-03. Gallium built, context creates, NO drawing

**Status:** in progress. Blocker — the job completion event does not arrive.
[UPDATED 2026-12-10] Outdated: the barrier changed to `0x58 DATA_INVALID_FAULT` —
see the "Update 2026-12-10" block below.

### Update 2026-12-10 (more current than the text below)

**Status as of 10 December:** in progress, the barrier changed. In the morning
`kbase_open` did not create the context; after a normal reboot it works
(`VERSION_CHECK` = 11.49), `gl_smoke` reaches draw. The blocker is now —
**the fragment job crashes with `0x58 DATA_INVALID_FAULT`, `Page fault AS0 VA 0`,
`source 0x2270/0x270 (Shader core, fsdc)`, the frame is empty (P9 = 135/65536)**.
MALLOC_VERTEX and TILER pass, POSITION is verified (`POSMAP equal=1`). Fixes to the
fragment were not reaching the binary because of the thin `libpanfrost-v9.a`
archive. Next step: rebuild the archive with `ar rcs` from `libpanfrost-v9.a.p/*.o`
and run `gl_smoke`. The text below ("the event does not arrive within 5000 ms")
belongs to 9 December. Details: `09-GPU.md` §8.6 and
`reports/2026-12-10-lead-T03-build-trap.md`.

### Current status on 2026-12-10 15:30 (explicit items)

Below — two key items that were not explicitly recorded in the task until the
evening. Both are [FACT], verified on the device; details in `09-GPU.md` §8.6.

**Item 6. The fragment job is assembled without a Draw.**
Our Fragment Job = `HEADER` (32 B) + `PAYLOAD` (32 B: Bound Min/Max, Framebuffer,
TileEnableMap) and **that's all**: there is no Draw section with `ShaderEnv` in
the job, so `fsdc` reads VA 0 and gets `0x58 DATA_INVALID_FAULT`. This is not "an
empty ShaderEnv" (the previous wording clarified), but the **absence of a Draw in
the job**. Three variants of appending a Draw (`FRAGDRAW`, `DRAWDRAW3`,
`FRAGSIMPLE`) were checked — `0x58` remains, but these runs were made on a build
where the fixes might not have made it into the library (see item 7), so the
conclusion "appending a Draw doesn't help" is **unreliable** for now. Next: rebuild
the archive, relink, and repeat the `FRAGDUMP` dump.

**Item 7. Build trap: the thin `libpanfrost-v9.a` archive + a working workaround.**
In the migrated configuration `/tmp/mesabuild`, `libpanfrost-v9.a` is a **thin
archive** (2286 bytes, references to objects). `ar rcs` turns it into a normal
archive from one object, but `ninja` regenerates the thin one → the built
`pan_jm.c.o` contains the fixes (`FRAGSIMPLE`/`DRAWDRAW3`), while `libgallium` gets
the old `jm_emit_fragment_job`. This is why three iterations of fragment fixes
"had no effect". The workaround that works (verified):

```sh
rm -f libpanfrost-v9.a
ar rcs libpanfrost-v9.a libpanfrost-v9.a.p/*.o   # 8 objects, the archive becomes normal
sh /tmp/cc_link3.sh                               # linking ~100 s
strip --strip-debug .../libgallium-26.3.0-devel.so
```

`ninja` does not work in this tree (the `build.ninja` regeneration crashes; then
the `<local>/mesa-tools/mesa_clc` path from the host); individual objects are compiled
by hand (~3 s/object). Details — `11-BUILD.md` §7f.

[FACT] The rest is unchanged at 15:30: `kbase` is up after reboot (`VERSION_CHECK`
11.49, the context creates), `gl_smoke` reaches draw, P9 = 135/65536 (hash
`bc73f97d`), fault `0x58`/`fsdc` VA 0, POSITION verified (`POSMAP equal=1`).

[FACT 2026-12-10, captured by the lead] The cause of `0x58` is found and fixed: in
`pan_jm.c` ShaderEnv was written at offsets +64/+80/+96/+112, while in v9 the
`Shader Environment` structure is 64 bytes (`resources` @+32, `shader` @+40, `tls`
@+48, `fau` @+56); the real fields stayed zero → `fsdc` read VA 0. After the fix
`0x58` on the vertex/tiler job disappeared (was "error detected from slot 1, job
status 0x58", became only `0x04 TERMINATED` on the fragment). The fragment job
crash remains — analysis ongoing; the 15:30 build (26 206 720 B) contains the fix.

### Clarification 2026-12-10 15:55 — per the `-shaderenv-offsets.md` report

[FACT 2026-12-10, captured by the lead] The cause is confirmed per the generator
(`genxml/v9.xml:1497-1505`, `v9_pack.h`): the v9 `Shader Environment` structure is
64 B (`resources` @+32, `shader` @+40, `tls` @+48, `fau` @+56), while MOGEN wrote
at +64/+80/+96/+112 — 32 B further, into the next section. The previous `POSMAP`
diagnostics printed `w20..29`, exactly where the writes went, so it confirmed
itself.

Measurement: the slot 1 fault (vertex/tiler) disappeared; the fragment job —
`0x04 TERMINATED` (remains); P9 = **190/65536** (was 135/65536). The working build
— md5 `ab56350fb44037f339966782a203a446`, 26 206 720 B; the rollback — the `.bak`
with `9226f424…`. Device: battery 49%, no charging, current −0.07 A.

Checked on the fragment: the `fs`/`vs` descriptors are valid and non-zero
(`fs = 80000128 00003000 f6000100 0000005f`, `vs = 80000138 00003800 f6000000
0000005f`); `LOCAL_STORAGE` with `tls_size=0` (`MOGEN TLS-INIT: size=0 ptr=0`);
the `Draw` in the tail of the fragment job CPU-packs correctly, but the GPU does
not take it (`Fragment Job` v9 = only `Header + Payload`); `MOGEN_NO_FRAGJOB=1`
removes the fault and renders; the DCD write to `PAYLOAD+16` is removed — that is
the `Tile Enable Map`.

Next step: `TILER_JOB.DRAW` (`fs_required=true`) — verify the fragment ShaderEnv
at the new offsets; `FULLSCREEN_JOB.DCD` — look at `w10/w11`, not `w20/w21`; if
both are valid — zero TLS and/or the `PAYLOAD.Framebuffer` format.

[FACT] The context creates: `eglInitialize` OK, EGL 1.5, GLSL 3.10.
`GL_RENDERER = "Mali-G68 MC20 (Panfrost)"`, `GL_VERSION = "OpenGL ES 3.1 Mesa
26.3.0-devel"`. `G68` is the model label in Mesa's table, not a GPU detection
error (see `09-GPU.md` §8.5).

[FACT] Confirmed by the `dist/gpu/gl/logs/` logs: `eglfinal.log` (md5
`13eaac1a...`) — context created, `GL_RENDERER` printed; `eglq4-context.log` (md5
`60678ef0...`) — `chooseConfig`, `createContext`, `MakeCurrent` = 1;
`gl_smoke.log` (md5 `d57ff07b...`) — drawing did not pass: `no completion event
for atom 1 after 5000 ms`, `panfrost_batch_submit failed: 25`, `Segmentation fault`.

[FACT] `JOB_SUBMIT` passes, the atom is accepted by the kernel. The job chain is
formed correctly: the header in `word[4]` = `0x00010016` (type 11
`MALI_JOB_TYPE_MALLOC_VERTEX` << 1 | index 1 << 16).

[FACT] The completion event does not arrive within 5000 ms (`gl_smoke.log`),
`panfrost_batch_submit failed: 25`, then `Segmentation fault`. No frame.

Three remaining hypotheses, none verified:
1. wrong `core_req` for `MALI_JOB_TYPE_MALLOC_VERTEX`;
2. a KCPU-atom is needed for JM events;
3. `jc` should point at the job descriptor, not the start of the Malloc Vertex Job
   aggregate.

Wording for reports: **the context works, drawing does not**. Not "GL works".

## T-04. Flashlight

**Status:** blocked, but NOT by task T-01.

[FACT] The transport is up: `flash@0` is bound to `lwis-i2c`, i2c-client `7-0063`,
major 485, `/dev/lwis/lwis-flash-lm3644` opens.

[FACT] There is no standard interface: `find /sys` for `brightness/torch/flash_strobe`
is empty. Five reasons close all paths (`13-DEVICES.md` §8a).

[ERROR in the previous wording] "There is no path except a kernel rebuild" —
wrong precisely in the T-01 part: `flash@0` is powered via `enable-gpios` (phandle
`0x84`, `0x1c4`), **it has no `*-supply` at all**. So `CONFIG_REGULATOR_SLG51000`
has nothing to do with the flashlight, and a kernel rebuild won't enable it.

[FACT] The register map is found (`lm3646.c`/`lm3646.h`, address `0x63` matches the
DT). `lm3646.ko` is built (407 168 B), but did not load: without `rmmod lwis` the
address `0x63` is taken.

[ERROR that must not be repeated] `leds-lm3642.c` — the LM3642 chip with a
different map; the hand-made `lwisctl.c`/`lwis_min.c` in `research/camera/driver/`
have a different structure despite matching magic and number.

[FACT] An `lwis` DEFECT: `unbind` does not call `device_destroy`, the object
leaks, a repeated `bind` crashes with `-EEXIST`. Do not `unbind` lwis devices on
this kernel.

## T-05. Audit 2026-12-10: reliability and reproducibility

Source: the independent review `21-AUDIT-2026-12-10.md`. Below — only what we take
into work and what is verifiable without flashing.

### Do first (10 minutes each, flash nothing)

- [ ] S-01 AVB facts: `avbtool info_image` for our `vbm_*.img`, our `boot*.img`,
      and the stock `vbmeta_a.img` → is there a `Chain Partition: boot`, what
      `Flags`, what `Algorithm`.
      [FACT 2026-12-10, captured by the lead] Done partially: `avbtool` is not on
      the machine, the image was parsed with an AVB parser. `Algorithm = 0 (NONE)`,
      `Flags = 2` (`VERIFICATION_DISABLED`), no `boot` chain descriptors — neither
      in our `vbm_DEB.img` nor in the stock `vbmeta_a.img`. Result — `12-BACKUPS.md`.
- [ ] `getprop | grep -E "verifyerrorpart|verifiedbootstate|bootreason"` — what
      exactly the bootloader reports. This closes the F-01/F-02 dispute.
      [FACT 2026-12-10] On the Debian device — `getprop` is absent, checking
      Android properties is unavailable by design. Instead: `/proc/1/cmdline` =
      `/init`, `/proc/1/comm` = `init`.
- [ ] S-06 backup `misc` and `metadata` (`misc` is absent from the standard
      backups, while `fastboot erase misc` is a standard step; F-23).
- [ ] `grep -c '(typepermissive'` on the policy — no permissive left (F-11).

### In the coming days

- [ ] S-04 a machine boot criterion (`boot-verdict.sh` from the audit): the
      `BUILD_ID` marker + `/proc/1/cmdline` + port 22 + `uptime > 300`. Without it
      any "booted/didn't boot" conclusion is again guessing (F-03).
- [ ] S-03 rewrite the explanatory part of `03-BYPASS.md` Part 2 per the S-01
      fact: the claim "the Pixel bootloader does not accept its own `boot` with any
      flags" contradicts the working configuration from `05` (F-01).
- [ ] Verify the arithmetic of `04` (4096 + 32 423 742; F-13) and fix the heredoc
      script (F-20).

### We do not do without the operator's direct permission

- No `fastboot flash` within T-05. Everything requiring flashing (`boot_a`,
  `boot_b`, `vbmeta`) — only with a separate permission.
