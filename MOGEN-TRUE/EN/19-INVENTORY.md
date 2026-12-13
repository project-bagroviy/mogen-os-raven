# Document 19 — Inventory (bringing order): all working artifacts of path B

> A single map: WHAT is built/patched and WHERE it lives, on the device and on
> the host. Purpose: so nothing is lost, every "workaround" was documented as a
> DELIBERATE working solution (not "trash"), and any agent can restore the stack.

---

## 1. BUILT BINARIES/LIBRARIES (on the device, installed and working)

| Artifact | Version | Path | Role |
|---|---|---|---|
| phoc | 0.36.0 | `/usr/bin/phoc` | compositor (server) |
| phosh | 0.33 (+ext_idle) | `/usr/libexec/phosh` | shell (client) |
| libwlroots | 0.17.1 | `/usr/lib/aarch64-linux-gnu/libwlroots.so.12` | DRM+vulkan backend |
| libvulkan_panfrost | zenithblue | `/usr/local/lib/libvulkan_panfrost.so` (30 MB) | Vulkan ICD (panvk) |
| libfeedback | 0.2.0 | `/usr/lib/aarch64-linux-gnu/libfeedback-0.0.so.0` | haptic/feedback |

Built deps (in `/usr/local/wlr-deps/`): wayland 1.22, wayland-protocols 1.32,
libdisplay-info 0.2.0, libwayland-* (client/server/cursor/egl).

## 2. SOURCES (on the device, /root/)

`wlroots` (with MY patches), `phoc` (0.36, path B), `phosh` (0.33+ext_idle),
`feedbackd` (=libfeedback 0.2.0), `wayland` (1.22), `wayland-protocols` (1.32),
`libdisplay-info` (0.2.0).

## 3. SOURCES + tarballs (on the host, <local>/b-work/)

- Directories: wlroots, wlroots-018, wlroots-main, phoc, phosh, gmobile,
  libdisplay-info, libfeedback-src, wayland, wayland-protocols.
- Tarballs (ready to transfer): gmobile.tar.gz, gvc.tar.gz,
  libcall-ui015.tar.gz (GTK3, the CORRECT one), libcall-ui.tar.gz (0.2.1 GTK4 —
  the WRONG one), libfeedback-020.tar.gz, libhandy.tar.gz.

## 4. PATCHES (on the device, /root/patch_*.py — ALL applied and working)

| File | What it does | Status |
|---|---|---|
| patch_vulkan.py | fallback DRM-matching in render/vulkan/vulkan.c | [ok] |
| patch_seat.py/.2 | seat0 force in session.c | [ok] (final: patch_seat2) |
| patch_input.py | direct open of /dev/input in session.c (wlr_session_open_file) | [ok] |
| patch_forcekb.py | WLR_FORCE_KEYBOARD in libinput/events.c | [ok] (duplicated with keymap) |
| patch_keymap.py | force XKB-keymap in events.c | [ok] |
| patch_pathfb.py | path-fallback (CANCELLED — caused mismatching) | [!] replaced |
| patch_pathclean.py | path-backend instead of udev in backend.c | [ok] |
| patch_dispatch.py | unconditional libinput_dispatch | [ok] |
| patch_osk.py | OSK g_return_if_fail→return in phosh osk-manager.c | [ok] |
| patch_gdk.py/.init/.fixdisplay | GDK_BACKEND wayland in phosh main.c | [ok] (final: fixdisplay) |
| patch_kblog.py | diagnostic log seat_add_keyboard | [i] can be removed |
| patch_km/.km2 | diagnostic log keymap | [i] can be removed |
| patch_setkb.py | diagnostic log after set_keyboard | [i] can be removed |

## 5. MY UTILITY TOOLING (on the device, /root/*)

| File | Purpose |
|---|---|
| virtkbd | uinput virtual keyboard (keyboard for GDK) |
| wlglobals / wlseat / wlkb / wlkb2 | wayland test clients (seat/keymap diagnostics) |
| xkbtest | check xkb_keymap_new_from_names |

## 6. CONFIGS

- `/etc/vulkan/icd.d/panfrost_icd.aarch64.json` → `library_path: /usr/local/lib/libvulkan_panfrost.so`
- `/etc/ld.so.conf.d/wlrdeps.conf` → `/usr/local/wlr-deps/lib/aarch64-linux-gnu` + `/lib`
- seatd: `/usr/sbin/seatd`, started as `seatd -u root -g video`.

## 7. WORKING LAUNCH (current formula, gives live phosh at 120 Hz)

```bash
# 1. phoc (compositor):
XDG_RUNTIME_DIR=/run/user/0 WLR_BACKEND=drm WLR_RENDERER=vulkan \
WLR_DRM_DEVICES=/dev/dri/card0 LIBSEAT_BACKEND=noop \
VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json phoc

# 2. phosh (shell, -U bypasses the lockscreen):
GDK_BACKEND=wayland WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/0 \
XDG_SESSION_TYPE=wayland DISPLAY=:0 \
DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/0/bus phosh -U

# 3. 120 Hz:
wlr-randr --output DSI-1 --mode 1080x2340@120Hz
```

## 8. STATUS SUMMARY (what was actually achieved)

- [ok] GL bug worked around → rendering via Vulkan (panvk), 120 Hz (confirmed by kernel).
- [ok] phoc (compositor) fully works: DRM master, seat/keyboard/keymap valid.
- [!] phosh (client) BUILT, starts (`-U`), does NOT segfault, touch input gets
  through (cursor visible) — BUT the full UI is NOT drawn: the top panel
  (keyboard-label) and the lockscreen crash on
  `gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed`. The cause — the GDK3-wayland
  limit without a logind session (see 18-plan-*.md §6). This is NOT a bug in our
  phoc/phosh — the wire protocol is correct (verified with a test client).
- [i] Diagnostic `g_warning("MOGEN-B:...")` can be cleaned up (cosmetic).

## 9. RECOVERED TERMINAL SOURCE (closing the "lost term_v8.c" gap)

- `rootfs-overlay/usr/local/bin/term_final` (BuildID `27ecf869…`) = term_v8/term_v7 binary (banner `=== term_v7 pid=… ===`).
- `rootfs-overlay/usr/local/bin/term_v8_recovered.c` (702 lines, ~80% of the logic) — reconstruction from objdump.
- Reverse-engineering map and what was NOT recovered (font, palette, mode-select) — `08-CONSOLE.md`.
- Build requires `libdrm-dev`.
