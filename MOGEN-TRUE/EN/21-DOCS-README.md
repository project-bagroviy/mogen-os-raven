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
| `21-DOCS-README.md` | this index |

## Session reports

Working session and worker reports are working material and do not enter the public copy.
The results relevant to the public documentation are carried into
`MOGEN-TRUE/`. The index of all reports (including the T-03 reports for
2026-12-10) is working material.

## Edit discipline (single-commit rule)

Any fact change touching documentation is made in **one commit**, so RU and EN
never diverge:

- `MOGEN-TRUE/RU/` and `MOGEN-TRUE/EN/` are edited in pairs (one fact, two languages);
- `BUILD-GUIDE.md` and `README.md`/`README_RU.md` (the "Known limitations" section)
  are updated in the same commit when the change touches build or the audit trail;
- `build/modules-load-README.md` and `BOOT-MAP.md` go into the same commit when
  boot/modules are involved.

The goal is to keep RU/EN from drifting apart again, which had to be repaired
over several iterations.

## The main warning for the documentation reader

`MOGEN-TRUE/` describes the state **at the moment of the document's last edit**,
not at the current second. The device changes. Before acting:

1. Read `14-TASKS.md` — the current backlog is there.
2. Re-measure the disputed thing on the device. A document is not proof.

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

**Where to look:** `09-GPU.md` §8.6; details are in the T-03 session reports.

> **Where the live journal is.** A historical snapshot up to 2026-12-07 is
> available locally; the working session journal is kept in
> `<local>/MOGEN-OS/PROJECT_STATUS.md` (appended daily).
