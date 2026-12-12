# docs — MOGEN OS documentation

> Synced with MOGEN-TRUE 2026-12-10.

Two directories, and the difference between them is fundamental.

## `current/` — current

Documents describing the **current state**. Before publication each is re-verified
against the device.

| File | About |
|---|---|
| `01-MANIFEST.md` | what it is now: components, what exists, what doesn't, how it was achieved |
| `05-APPROACHES.md` | three approaches, what works and what doesn't |
| `06-PID1-PATH.md` | the path to PID 1: steps and barriers |
| `07-BREAKTHROUGH.md` | nine barriers and their solutions |
| `08-CONSOLE.md` | screen, terminal, PTY, ANSI, network, internet |
| `09-GPU.md` | **GPU Mali-G78**: what's up, why there was a refusal, what blocks acceleration |
| `10-REVERSE.md` | **libGLES_mali.so reverse**: ioctl protocol, Android boundaries, the native path |
| `11-BUILD.md` | **building Mesa for MOGEN**: dependencies, configuration, build progress, blockers |
| `12-BACKUPS.md` | backup md5s and rollback order (+ backups in `/root/gl` on the device, 10 December) |
| `13-DEVICES.md` | **the full device inventory**: screen, buttons, charging, Wi-Fi, BT, NFC, cameras, audio — with each status |
| `14-TASKS.md` | **the task backlog**: what is postponed, why, what to check before launch (T-03 updated, T-05 added) |
| `21-AUDIT-2026-12-10.md` | **independent audit 2026-12-10**: review of the `03`–`06` series (AVB, bootloader, PID 1), findings F-01…F-23, appendix A with quick checks |
| `22-DOCS-README.md` | a copy of this index inside `current/` (created 2026-12-10) |

## Reports: `reports/` (in `FOR_GIT`)

Working session and worker reports live in `FOR_GIT/reports/`, format
`YYYY-MM-DD-<worker>-<topic>.md`. Index and rules — `reports/README.md`.

| What | Where |
|---|---|
| The index of all reports, including **15 T-03 reports for 2026-12-10** (reading order) | `FOR_GIT/reports/README.md` |
| GPU/T-03, current state | `09-GPU.md` §8.6 "T-03 state on 2026-12-10" |
| Why the fragment fixes didn't arrive (thin archive) | `FOR_GIT/reports/2026-12-10-lead-T03-build-trap.md` |
| The `0x58` cause and its fix (ShaderEnv offsets) | `FOR_GIT/reports/2026-12-10-lead-T03-shaderenv-offsets.md` |

## `history/` — how it was

Historical documents. **Contain outdated material.** Read as decision history, not
as a guide to action.

| File | About |
|---|---|
| `02-CHRONOLOGY.md` | how the search went: 6–27 November, errors and turnarounds |
| `03-BYPASS.md` | reverse-engineering: EL3 SMC, PMU, watchdog (recovery branch) |
| `04-BOOTLOADER-BUG.md` | the Pixel bootloader behavior on `boot.img` change |
| `PROJECT_STATUS.md` | evidence journal, 178 KB |

## Known discrepancies

The section was re-verified 9 December 2026, amended 10 December 2026. Two entries
from the previous list are closed: `01-MANIFEST.md` itself explains both systemd and
the legacy-init with heartbeat/LED (see the "What it does" section and the inset
about `init/legacy/init.c`).

| Where | What the discrepancy is | Status |
|---|---|---|
| `04-BOOTLOADER-BUG.md` (history) | a `rela.text`-patch described; `07-BREAKTHROUGH.md` §5 says "`.rela.text` to `R_AARCH64_NONE`" | open, being resolved by an md5 check of the result |
| `AGENTS.md` §2 and `12-BACKUPS.md` | the GO-criteria held the md5 of `raven/backup/boot_a.img`, which is actually slot B | **fixed 9 December**: `boot_a` marked as a missing backup, L3 for `boot_a` blocked |
| `AGENTS.md` §2 and `12-BACKUPS.md` | [UPDATED 2026-12-10] The active `boot_a` on the device = stock Google (`785e52a6…`), while the GO-criteria require `8b8890d6…`; `12-BACKUPS.md` claims "`boot_a` must not be changed (per `03-BYPASS`)", the audit F-01 considered this debatable | **F-01 closed 2026-12-10**: `algorithm = 0 (NONE)`, `flags = 2`, no `boot` chain descriptor → signature verification disabled, the explanatory part of `03` is not confirmed. Open is another thing: where exactly MOG-1 is placed (these checks don't establish it), and L3 for `boot_a` stays forbidden (`12-BACKUPS.md`) |
| `10-REVERSE.md`, `11-BUILD.md`, `14-TASKS.md` | references to `reports/audit-2026-12-08.md`, `mali-gles-*.md`, `mali-native-path.md`, `kernel-review.md`, `2026-12-09-T03-gpu-18-defects.md` | **open on 2026-12-10**: in `FOR_GIT/reports/` these files don't exist; the references are marked `[CONTRADICTION]` in the documents themselves |

## The main warning for the documentation reader

`docs/current/` describes the state **at the moment of the document's last edit**,
not at the current second. The device changes. Before acting:

1. Read `14-TASKS.md` — the current backlog is there.
2. Read `AGENTS.md` §3 "Standard of evidence".
3. Re-measure the disputed thing on the device. A document is not proof.

Backups and md5s: `current/12-BACKUPS.md`.

## Project state on 2026-12-10 (summary)

**What works:** our own PID 1 (`MOG-1`) on stock GKI 6.1.134, Debian 12 root, SSH
and USB network `192.168.7.2`, Phosh (phoc + `mogen-blit` via DRM/KMS) on screen,
photo/camera session, `mali_kbase` up after reboot (`VERSION_CHECK=11.49`,
`GET_GPUPROPS=749`).

**What doesn't work:** GL/EGL rendering via panfrost. `gl_smoke` passes
`eglInitialize` → context → shaders → FBO, but on `draw` the fragment job gets
`GPU fault 0x58 (DATA_INVALID_FAULT)` and `Page fault AS0 VA 0` (`fsdc`). 135 of
65536 pixels. The vertex and tiler passes pass.

[UPDATED 2026-12-10 15:55] The classification is refined: `0x58` belonged to the
slot 1 job (vertex/tiler), not the fragment; the fragment job — `0x04 TERMINATED`.
After the ShaderEnv fix `0x58` disappeared, P9 = 190/65536, still no frame; the
working build — md5 `ab56350f…` (26 206 720 B), the rollback — `9226f424…`. See
`09-GPU.md` §8.6.

**Where we got stuck:** [UPDATED 2026-12-10 15:45, lifted by the lead] the `0x58`
cause is found and fixed: in `pan_jm.c` ShaderEnv was written at offsets
+64/+80/+96/+112, while in v9 the `Shader Environment` structure is 64 bytes
(`resources` @+32, `shader` @+40, `tls` @+48, `fau` @+56); the real fields stayed
zero → `fsdc` read VA 0. After the fix `0x58` on the vertex/tiler job disappeared
(was `error detected from slot 1, job status 0x58`), `0x04 TERMINATED` remains on
the fragment job — analysis ongoing. The 15:30 build (26 206 720 B) contains the
fix. The earlier-found thin-archive `libpanfrost-v9.a` trap is also resolved
(`ar rcs` from `*.o`).

**Where to look:** `09-GPU.md` §8.6, reports `reports/2026-12-10-lead-T03-*.md`
(index — `reports/README.md`); the `0x58` cause — `reports/2026-12-10-lead-T03-shaderenv-offsets.md`.

## Independent audit 2026-12-10

`current/21-AUDIT-2026-12-10.md` — an external technical review of the `03`–`06` series
(AVB, bootloader, PID 1). Full text — `current/21-AUDIT-2026-12-10.md`; the `current/`
index — `current/22-DOCS-README.md`. Key conclusions we take into work:

- **F-01 (critical):** `03-BYPASS.md` declares replacing `boot` impossible, while
  `05-APPROACHES.md` describes a working system with our own `boot_a`. One of the
  two is wrong; by the aggregate of data the explanatory part of `03` is wrong.
  **[CLOSED 2026-12-10, lifted by the lead]** AVB analysis: `algorithm = 0 (NONE)`,
  `flags = 2` (`VERIFICATION_DISABLED`), no `boot` chain descriptors — neither in
  our `vbm_DEB.img` nor in the stock `vbmeta_a.img`. So the signature check of the
  `boot`-embedded `vbmeta` is not confirmed; the explanatory part of `03` is wrong.
  This is a fact about our image, not a complete AVB theory (`12-BACKUPS.md`).
- **F-03 (critical):** "fallback" is used as a failure criterion, but is nowhere
  defined. A machine boot criterion is needed (S-04, the `boot-verdict.sh` template).
- **F-04 (critical):** the sources of `MOG-1`, `wdt_disable.c`, the `.ko` patcher,
  and the policy diff are not in the kit — the project is not reproducible.
- **F-23:** `misc` is not part of the Step 0 backups, although `fastboot erase misc`
  is a standard step.
- **S-27:** Wayland on top of the ready DRM/KMS — the cheapest of the remaining steps
  (KMS and touchscreen already work).

One-minute checks — the audit's Appendix A (the chain descriptor in `vbmeta`,
`verifyerrorpart`, ramdisk sizes, `typepermissive` in the policy).

[FACT 2026-12-10, lifted by the lead] The audit item with `getprop verifyerrorpart /
verifiedbootstate` cannot be done: on the Debian device `getprop` is absent by
design. Replacement: `/proc/1/cmdline` = `/init`, `/proc/1/comm` = `init`; the AVB
facts were captured by image analysis (`flags = 2`, no `boot` chain descriptor) —
see `12-BACKUPS.md`.

> **Where the live journal is.** `history/PROJECT_STATUS.md` — a historical snapshot
> up to 2026-12-07. The working session journal is kept in
> `<local>/MOGEN-OS/PROJECT_STATUS.md` (appended daily); a milestone block for 2026-12-10
> with links was added at the end of the historical file.
