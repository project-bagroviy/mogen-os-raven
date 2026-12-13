# Document 17 — Working around the GL bug via Vulkan (Phosh 120 Hz on panvk)

> Full report: what/how/where/why/through what. State as of 2026-12-12.
> Goal of path B: launch Phosh at 120 Hz through the working panvk Vulkan driver,
> bypassing the broken GL tile-store (doc-15).

---

## 1. WHY (the reason for all of this)

The panfrost GL path is broken: the tile is not written back to the texture
(doc-15, ~25 rounds of diagnostics, the root localized down to
`Tiler State.Word2=0`, but the input was not found with a tool). The reference
**panvk** (Vulkan) on the same GPU/kbase **works** (F-PASS, draws red). Therefore
the decision was made to **go around** GL: make Phosh render via Vulkan (panvk),
not through the broken GL.

---

## 2. THROUGH WHAT (the stack)

```
phosh (shell, Wayland client, GTK3)
   ↓ Wayland protocol
phoc (compositor, server)  ← built 0.36
   ↓ libwlroots.so.12
wlroots 0.17.1  ← built with the vulkan-renderer
   ↓ libvulkan.so.1 → ICD
panvk (zenithblue libvulkan_panfrost.so)  ← reference, WORKS (not rebuilt)
   ↓ /dev/mali0 (kbase JM r51p0)
Mali-G78 (hardware)
```

---

## 3. WHAT was built (artifacts, all on the device)

| Artifact | Version | Path | Status |
|---|---|---|---|
| wlroots | 0.17.1 | `/usr/lib/aarch64-linux-gnu/libwlroots.so.12` | [ok] with vulkan |
| phoc | 0.36.0 | `/usr/bin/phoc` | [ok] works |
| panvk (reference) | zenithblue | `/usr/local/lib/libvulkan_panfrost.so` (30 MB) | [ok] F-PASS |
| wayland | 1.22.0 | `/usr/local/wlr-deps/lib/...` | [ok] built (Debian 12 = 1.21) |
| wayland-protocols | 1.32 | `/usr/local/wlr-deps/share/...` | [ok] built (Debian 12 = 1.31) |
| libdisplay-info | 0.2.0 | `/usr/local/wlr-deps/lib/...` | [ok] built (not in Debian 12) |
| phosh | 0.33 + ext_idle | `/root/phosh` (sources) | ⏳ build blocked on libfeedback 0.2 |

ICD-json (`/etc/vulkan/icd.d/panfrost_icd.aarch64.json`):
```json
{ "ICD": { "api_version": "1.4.363", "library_path": "/usr/local/lib/libvulkan_panfrost.so" } }
```
(this is the reference panvk; `VK_ICD_FILENAMES` points at this json).

Extra apt packages (dev): libegl/libgles/libvulkan/libgnome-desktop/gcr/ecal/
libinput/libxcb-* /glslang-tools/hwdata/gettext/libjson-glib — all installed.

`/etc/ld.so.conf.d/wlrdeps.conf` = `/usr/local/wlr-deps/lib/aarch64-linux-gnu`
(so the built wayland/display-info resolve).

---

## 4. HOW (the barriers passed, in order)

### Barrier 1 — wlroots 0.15 without vulkan
The installed wlroots = 0.15.1 (soname .so.10, without the Vulkan renderer). The
Vulkan renderer appeared in 0.17. → Built wlroots 0.17.1 (cascade deps: wayland
1.22 → protocols 1.32 → libdisplay-info 0.2 → the xcb set, egl/gbm/vulkan/glslang).

### Barrier 2 — phoc versions
phoc 0.24 (Debian) against wlroots 0.15. wlroots 0.17 needs phoc 0.36 (0.32–0.34
against 0.17, but uses `wlr_output_damage` which is gone; 0.36 — against 0.17,
`wlr_damage_ring`). → Built phoc 0.36.0.

### Barrier 3 — session active (kernel without CONFIG_VT)
The DRM backend waited for `session active`, but the kernel has no CONFIG_VT (no
/sys/class/tty/tty0), libseat could not open tty0.
→ **Patch wlroots `backend/session/session.c`**: after `libseat_dispatch`, if
`session->active` is false — force `active=true` + emit (the MOGEN-B comment).

### Barrier 4 — vulkan/DRM device matching
`vulkan_find_drm_phdev` could not match panvk to DRM: panvk-on-kbase returns
`hasPrimary=false, hasRender=false` (kbase is not a DRM driver, no /dev/dri binding).
→ **Patch wlroots `render/vulkan/vulkan.c`**: fallback — if there are no
DRM-props, take the first phdev; and in `vulkan_open_phdev_drm_fd` — open
`/dev/dri/renderD128` directly.

### Barrier 5 — libinput without devices
`WLR_LIBINPUT_NO_DEVICES=1` (no input devices in headless).

### Summary: the working phoc launch command:
```
XDG_RUNTIME_DIR=/run/user/0 WLR_BACKEND=drm WLR_RENDERER=vulkan \
WLR_DRM_DEVICES=/dev/dri/card0 LIBSEAT_BACKEND=noop \
WLR_LIBINPUT_NO_DEVICES=1 \
VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json phoc
```

---

## 5. RESULT (partial; an honest formulation)

- phoc 0.36 is alive, `wayland-0` socket, DRM master, output `DSI-1` (s6e3hc3).
- **The panel lights up** (blue = the vulkan-renderer's initialization/empty frame).
- **120 Hz active**: kernel `current mode: 1080x2340x120 te@120`.
- Available panel modes: 1440x3120@60/120, 1080x2340@60/120.

**Honest status: the Vulkan render pipeline is up and puts a frame on the panel
in the 120 Hz mode — this proves that the vulkan workaround for the broken GL
WORKS. But the Phosh client (shell) is NOT connected yet** (the error "panel
lights up" ≠ "Phosh works"). The technical goal "go around GL via Vulkan" is
achieved at the render level; full Phosh on the panel — one barrier remains
(libfeedback).

---

## 6. WHAT REMAINS (the phosh client, blocked)

phosh (the shell) does not connect — a version fork:

| phosh | idle-protocol | glib | Debian 12 |
|---|---|---|---|
| 0.24 (installed) | org_kde_kwin_idle (removed from wlroots 0.17) | — | old |
| 0.30–0.33 | org_kde_kwin_idle | ≤2.72 | [ok] glib |
| 0.34+ | ext_idle_notifier (present in wlroots 0.17) | 2.76 | [no] no glib 2.76 |

Solution: phosh 0.33 (glib 2.72, Debian OK) + **backporting ext_idle from 0.34**.
Done: git patch from 0.34 → 0.33, applied. The exact list of changed files:
- `src/idle-manager.c` (129 lines: org_kde_kwin_idle → ext_idle_notifier_v1),
- `src/idle-manager.h`,
- `src/phosh-wayland.c` (4 places: struct field, registry bind, check, dispose),
- `src/phosh-wayland.h` (getter `phosh_wayland_get_ext_idle_notifier_v1`,
  include `ext-idle-notify-v1-client-protocol.h`),
- `protocol/idle.xml` — removed (this is phosh's org_kde_kwin_idle XML template),
- `protocol/meson.build` — idle.xml removed from the build.

**Current blocker:** phosh 0.33 requires `libfeedback >= 0.2.0`, Debian 12 =
0.0.3. libfeedback 0.2 must be built. **The correct URL:**
`https://gitlab.gnome.org/World/Phosh/libfeedback.git`
(the auth-error on clone — temporary network/redirect, NOT a wrong URL; retry
with `GIT_TERMINAL_PROMPT=0` or a trailing `.git`; mirror — if there is a
guidog-fork).

---

## 7. WHY it took so long (honestly)

Path B turned out to be not a "point workaround" but a **full update of the
graphics stack** (wlroots→phoc→phosh), because the Vulkan renderer is only
available from wlroots 0.17+, while the whole Debian 12 stack (phosh 0.24/phoc
0.24/wlroots 0.15) is older than that. Plus two fundamental device specifics:
- a kernel **without CONFIG_VT** (session/Direct-DRM requires a patch),
- panvk on **kbase** (not a DRM stack, no VK_EXT_physical_device_drm → matching patch).

---

## 8. NEXT STEP (agreed with the critic)

1. Build libfeedback 0.2 (git clone, if the network recovers).
2. Build phosh 0.33+ext_idle.
3. Bring phosh up on the working phoc → full Phosh 120 Hz.

---

## Appendix: exact wlroots patches (keep)

### session.c (force active, after libseat_dispatch)
```
/* MOGEN-B: kernel without CONFIG_VT — force session->active=true so that DRM
 * takes master directly (drmSetMaster). */
if (!session->active) {
	session->active = true;
	wl_signal_emit_mutable(&session->events.active, NULL);
	wlr_log(WLR_INFO, "MOGEN-B: forced session active (no VT)");
}
```

**Note:** a separate `drmSetMaster` patch in `handle_session_active` was NOT
added — force-active + libseat (via card0 primary, phoc became DRM master) turned
out to be enough (the panel really lights up via the primary node, not the
render-node).

### render/vulkan/vulkan.c (fallback DRM-matching)
```
// vulkan_find_drm_phdev: if no DRM props — return the first phdev:
if (!has_drm_props || (drm_props.hasPrimary==false && drm_props.hasRender==false))
	return phdev;

// vulkan_open_phdev_drm_fd: open renderD128 directly:
const char *path = "/dev/dri/renderD128";
int fd = open(path, O_RDWR | O_CLOEXEC); // ...
```

---

## Environment (do not lose)

- Device: Pixel 6 Pro (Raven), Mali-G78 v9, kbase r51p0 JM, custom Debian-root.
- Panel s6e3hc3: 1440x3120@60/120, 1080x2340@60/120.
- seatd: `/usr/sbin/seatd`, start as `seatd -u root -g video` (socket /run/seatd.sock).
- phoc launch via `setsid sh -c "exec ... phoc" </dev/null >/tmp/phoc.log 2>&1 &`.
- wlroots sources: `/root/wlroots` (with MOGEN-B patches), phoc: `/root/phoc`,
  phosh: `/root/phosh` (0.33+ext_idle).
