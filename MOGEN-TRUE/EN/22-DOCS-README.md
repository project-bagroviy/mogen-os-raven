# MOGEN-TRUE/ — canonical MOGEN OS documentation

Two language directories, with identical content (one fact, two languages):

- `MOGEN-TRUE/RU/` — Russian
- `MOGEN-TRUE/EN/` — English

## Directory index

| File | About |
|---|---|
| `01-MANIFEST.md` | what it is now: components, what exists, what doesn't, how it was achieved |
| `02-CHRONOLOGY.md` | how the search went: 6–27 November, errors and turnarounds |
| `03-BYPASS.md` | reverse-engineering: EL3 SMC, PMU, watchdog (recovery branch) |
| `04-BOOTLOADER-BUG.md` | the Pixel bootloader behavior on `boot.img` change |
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
| `15-POLYGON-LIST-BUG.md` | the polygon-list bug (GPU) |
| `16-PLAN-AB-TRANSITION.md` | the A↔B transition plan |
| `17-VULKAN-PHOSH-OVERRIDE.md` | the Vulkan/Phosh override |
| `18-PHOSH-LAST-MILE-RISKS.md` | Phosh last-mile risks |
| `19-INVENTORY.md` | component inventory |
| `20-GPU-CAMERA-SESSION.md` | the GPU/camera session |
| `21-AUDIT-2026-12-10.md` | **independent audit 2026-12-10**: review of the `03`–`06` series (AVB, bootloader, PID 1), findings F-01…F-23, appendix A with quick checks |
| `22-DOCS-README.md` | this index |

## Reports (internal, not published)

Working session and worker reports are internal material and are not published.
The results relevant to the public documentation are carried into
`MOGEN-TRUE/`. The index of all reports (including the T-03 reports for
2026-12-10) is internal material.

## Known discrepancies

| Where | What the discrepancy is | Status |
|---|---|---|
| `04-BOOTLOADER-BUG.md` | a `rela.text`-patch described; `07-BREAKTHROUGH.md` §5 says "`.rela.text` to `R_AARCH64_NONE`" | open, being resolved by an md5 check of the result |
| (internal charter, not published) §2 and `12-BACKUPS.md` | the GO-criteria held the md5 of `raven/backup/boot_a.img`, which is actually slot B | **fixed 9 December**: `boot_a` marked as a missing backup, L3 for `boot_a` blocked |
| (internal charter, not published) §2 and `12-BACKUPS.md` | [UPDATED 2026-12-10] the active `boot_a` on the device = stock Google (`785e52a6…`), while the GO-criteria require `8b8890d6…`; `12-BACKUPS.md` claims "`boot_a` must not be changed (per `03-BYPASS`)", the audit F-01 considered this debatable | **F-01 closed 2026-12-10**: `algorithm = 0 (NONE)`, `flags = 2`, no `boot` chain descriptor → signature verification disabled. Still open: where exactly MOG-1 is placed, and L3 for `boot_a` stays forbidden (`12-BACKUPS.md`) |
| `10-REVERSE.md`, `11-BUILD.md`, `14-TASKS.md` | references to internal reports | **open on 2026-12-10**: these reports are internal and not published; references are marked `[CONTRADICTION]` in the documents themselves |

## The main warning for the documentation reader

`MOGEN-TRUE/` describes the state **at the moment of the document's last edit**,
not at the current second. The device changes. Before acting:

1. Read `14-TASKS.md` — the current backlog is there.
2. Read (internal charter, not published) §3 "Standard of evidence".
3. Re-measure the disputed thing on the device. A document is not proof.

Backups and md5s: `12-BACKUPS.md`.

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

**Where to look:** `09-GPU.md` §8.6; details are in the T-03 session reports (internal, not published).

## Independent audit 2026-12-10

`21-AUDIT-2026-12-10.md` — an external technical review of the `03`–`06` series
(AVB, bootloader, PID 1). Key conclusions we take into work:

- **F-01 (critical):** `03-BYPASS.md` declares replacing `boot` impossible, while
  `05-APPROACHES.md` describes a working system with our own `boot_a`.
  **[CLOSED 2026-12-10, lifted by the lead]** AVB analysis: `algorithm = 0 (NONE)`,
  `flags = 2` (`VERIFICATION_DISABLED`), no `boot` chain descriptors.
  The explanatory part of `03` is wrong (`12-BACKUPS.md`).
- **F-03 (critical):** "fallback" is used as a failure criterion, but is nowhere
  defined. A machine boot criterion is needed (S-04, the `boot-verdict.sh` template).
- **F-04 (critical):** the sources of `MOG-1`, `wdt_disable.c`, the `.ko` patcher,
  and the policy diff are not in the kit — the project is not reproducible.
  [outdated, now reproduced]
- **F-23:** `misc` is not part of the Step 0 backups, although `fastboot erase misc`
  is a standard step.
- **S-27:** Wayland on top of the ready DRM/KMS — the cheapest of the remaining steps
  (KMS and touchscreen already work).

One-minute checks — the audit's Appendix A (the chain descriptor in `vbmeta`,
`verifyerrorpart`, ramdisk sizes, `typepermissive` in the policy).

> **Where the live journal is.** A historical snapshot up to 2026-12-07 is
> available locally; the working session journal is kept in
> `<local>/MOGEN-OS/PROJECT_STATUS.md` (appended daily).
