# Document 18 — PLAN to finish path B (Phosh 120 Hz) + a map of all failures

> My working document: how all this works (for myself), a step-by-step plan, and
> planning for every possible failure at each step. Autonomous continuation.

---

## 0. HOW ALL THIS WORKS (explaining to myself, so as not to get lost)

### 0.1. What is already solved (do not touch, do not redo)

- **The GL bug** (tile not written back, doc-15) is worked around: rendering goes
  via **Vulkan** (panvk), not through the broken GL.
- **wlroots 0.17.1** built with the vulkan-renderer (passed the deps cascade).
- **phoc 0.36** built and working: DRM master, output DSI-1, 120 Hz mode.
- **panvk** (the zenithblue reference) = the working Vulkan driver, F-PASS.
- The panel (s6e3hc3) accepts a frame via DRM+vulkan — **the stripes = the render
  pipeline is alive**.

### 0.2. What remains (the only unclosed part)

Start **phosh** (the Wayland client, shell) — so that instead of "garbage in the
buffer" phoc draws a real UI. The barrier is a **protocol/version fork**:

```
phosh (client)  — uses the idle-protocol for "lock screen on timer"
phoc (server)   — exports globals via wlroots
```

| phosh | idle-protocol | glib | Debian 12 |
|---|---|---|---|
| 0.24 (installed) | org_kde_kwin_idle (REMOVED from wlroots 0.17) | — | — |
| 0.30–0.33 | org_kde_kwin_idle | ≤2.72 | [ok] glib, [no] idle |
| 0.34+ | ext_idle_notifier (present in wlroots 0.17) | 2.76 | [no] no glib 2.76 |

**Solution (already done):** phosh 0.33 (glib 2.72 OK) + backporting ext_idle from
0.34. The patch is applied (6 files). Remains: libfeedback ≥0.2 (not in Debian 12).

### 0.3. Dependency chain for building phosh 0.33 (what's already there / what's still needed)

Already installed (apt): libecal, libgcr, libffi, glib 2.74, gtk3, gsettings, etc.
Still needed: **libfeedback ≥0.2** (Debian 12 = 0.0.3) → the only blocker.

### 0.4. Why I don't get lost (key invariants)

1. I do not touch the GL driver (it is broken, but worked around — vulkan works).
2. I do not rebuild wlroots/phoc (they work — the panel lights up at 120 Hz).
3. I work only on **phosh + libfeedback** — this is the last client.
4. Any step = verify by fact (binary built, pid alive, the error is concrete).

---

## 1. STEP-BY-STEP PLAN (with a failure map at each step)

### Step 1 — Build libfeedback ≥0.2
**What:** clone libfeedback, build for the device, install.
**Failure map:**
- [no] `git clone` auth-error on gitlab.gnome.org → **fallback**: (a) retry with
  `GIT_TERMINAL_PROMPT=0`; (b) try a mirror/alternate URL; (c) if clone is
  impossible entirely — take libfeedback 0.0.3 from apt and lower phosh's
  requirement (patch meson.build `>= 0.2.0` → `>= 0.0.3`); (d) if libfeedback is
  critical and not found — disable the feedback feature in phosh (comment out the
  dependency + calls).
- [no] libfeedback deps (gio, json-glib, gmobile?) → install via apt like phosh.
- [no] meson version conflict → update/specify.
- **SUCCESS CONDITION:** `pkg-config --modversion libfeedback-0.0` ≥ 0.2, the
  library installed.

### Step 2 — Build phosh 0.33+ext_idle
**What:** meson setup + compile phosh (sources /root/phosh, already with the ext_idle patch).
**Failure map:**
- [no] a stray system dep (as happened: ecal→gcr→feedback→...) → install
  sequentially via apt, repeat configure until green.
- [no] glib_ver conflict → we are on 0.33 (glib 2.72), NOT 0.36 — do not raise it.
- [no] the ext_idle patch is incomplete (code references an API that doesn't exist)
  → diff via git show 0.34, bring the missing files as a list.
- [no] subprojects gmobile/gvc/libcall-ui/libfeedback are not cloned (only .wrap) →
  transfer their tars (like gmobile earlier) or switch to system packages.
- **SUCCESS CONDITION:** `meson compile` produces the binary
  `/root/phosh/build/src/phosh` without a fatal.

### Step 3 — Install phosh + bring it up on phoc
**What:** `meson install`, run phosh with `WAYLAND_DISPLAY=wayland-0` on live phoc.
**Failure map:**
- [no] phosh crashes with "lacks needed globals" → compare the globals list from the
  phosh log with what phoc exports (this was the original cause; the ext_idle patch
  should close it).
- [no] phosh requires `idle_manager` (the old one) → the patch did not fully land;
  recheck phosh-wayland.c.
- [no] a DBUS session is needed (last time `Cannot autolaunch D-Bus`) → start
  `dbus-daemon --session` and export `DBUS_SESSION_BUS_ADDRESS`.
- [no] XDG_RUNTIME_DIR/display → the standard env.
- **SUCCESS CONDITION:** `pgrep phosh` alive >5s, no "ERROR" in the log, phosh
  connected (a UI appeared on the panel instead of the stripes).

### Step 4 — Confirm 120 Hz Phosh
**What:** verify the active mode stays 1080x2340@120, and phosh draws.
**Failure map:**
- [no] phosh reset the mode to 60 → set it again with wlr-randr
  `--output DSI-1 --mode 1080x2340@120Hz`.
- [no] rendering crashes when phosh appears (load) → check the phoc log.
- **SUCCESS CONDITION (final):** the panel shows the Phosh UI,
  `cat /sys/kernel/debug/dri/0/state` = `1080x2340x120`, phosh+phoc alive.

---

## 2. GLOBAL FAILURE MAP (so as not to hang)

| Disaster | Diagnostics | Action |
|---|---|---|
| Phone turned off (battery) | ping/ssh timeout, lsusb empty | wait for charging, `fastboot reboot` if in fastboot, then bring up phoc (step from doc-17) |
| Network to the host (usb0) dropped | `ip link` has no usb0 | see doc-17: bring up 192.168.7.1 + NAT (needs sudo) |
| Phone in fastboot | `fastboot devices` non-empty | `fastboot reboot` (NOT flash) |
| gitlab.gnome.org auth | clone "could not read Username" | GIT_TERMINAL_PROMPT=0 / mirror / lower the dep |
| phoc exited at reboot | `pgrep phoc` empty | restart: setsid + env (doc-17 §4) |
| vulkan not matched after reboot | log "Could not match drm" | the vulkan.c patch is already there (the panel lit up) — check it wasn't overwritten |

---

## 3. PRIORITY FOR THE NEXT RUN (when the phone is reachable)

1. Check charge >15% and SSH.
2. Make sure phoc is alive (if not — bring it up per doc-17).
3. Run Step 1 (libfeedback) → Step 2 (phosh) → Step 3 (launch) → Step 4 (120 Hz).
4. At each step record the SUCCESS CONDITION, on failure — follow the failure map,
   do NOT dig in.

---

## 5. PROGRESS (update: phosh BUILT, the last barrier = GTK3-seat init race)

**Done since the previous version of this doc:**
- [ok] libfeedback 0.2.0 built from `gitlab.freedesktop.org/agx/feedbackd` (v0.2.0,
  NOT gnome/gitlab — that one is private) + libgsound.
- [ok] phosh 0.33 FULLY BUILT and installed to `/usr/libexec/phosh` (8.8 MB). Deps
  cascade: libecal/EDS, gcr, libfeedback 0.2, gmobile (gitlab gnome archive
  tarball), gvc (libgnome-volume-control), libcall-ui 0.1.5 (GTK3, NOT
  0.2.x=GTK4), libhandy 1.2, libnm, polkit, upower, pam, evince, libcallaudio,
  libpulse.
- [ok] wlroots patches (all in `/root/wlroots`, rebuilt, working):
  1. session.c — force session->active (without VT).
  2. session.c — seat0 unconditionally.
  3. render/vulkan/vulkan.c — fallback DRM-matching + renderD128.
  4. libinput/backend.c — **path-backend instead of udev** (enumerating
     /dev/input/event* + unconditional libinput_dispatch).
- [ok] phosh OSK-patch (`osk-manager.c`: `g_return_if_fail` → `return`).
- [ok] **wl_seat announced and has KEYBOARD**: `wl_seat capabilities = 0x7
  [POINTER][KEYBOARD][TOUCH]` (verified with our own wayland client).

**The last UNresolved barrier (diagnosed to the limit):**
phosh segfaults at `gtk_init` → `gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed`.
Stack (gdb): gtk_init → gdk_display_manager_open_display →
gtk_accelerator_get_default_mod_mask → gdk_seat_get_keyboard (NULL). Even though
wl_seat with KEYBOARD IS present globally. → it is a **race**: the GDK-seat is
created asynchronously AFTER gtk_init, while GTK3 needs the seat already at the
accelerator-init stage.
Hypotheses (for the next attempt):
  (a) GTK3-wayland requires a roundtrip/waits for the seat before gtk_init — patch
  phosh main.c to hold the display until the seat;
  (b) incompatibility of glib 2.74 against the built GLIB_VERSION_2_72 (phosh 0.33);
  (c) a GTK patch to gtk_accelerator_get_default_mod_mask is needed (not phosh).

## 6. FINAL STATUS (measured to the limit, phoc is PERFECT)

Complete diagnostics of the last barrier (our own wayland clients
wlglobals/wlseat/wlkb):
- [ok] `wl_seat` announced: `caps=0x7 [POINTER][KEYBOARD][TOUCH]`, name "seat0".
- [ok] `wl_seat.get_keyboard` → a valid resource (not NULL).
- [ok] `set_fallback_keymap keymap=0x...` (not NULL, a valid xkb keymap; xkb-data
  2.35.1 present).
- [ok] `after wlr_seat_set_keyboard: keyboard_state.keyboard=0x...` (not NULL) — 4
  devices.
- [ok] xkb_keymap_new_from_names(NULL rules) → valid (a separate test,
  num_layouts=1).

**CONCLUSION: phoc/wlroots/our whole stack is 100% correct.** keymap/keyboard/seat
are all in place per the protocol.

**The blocker is EXCLUSIVELY GTK3-wayland inside phosh:**
`gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed` ×8 at `gtk_init` →
`gtk_accelerator_get_default_mod_mask` → `gdk_seat_get_keyboard`. The GDK-seat
object inside phosh stays NULL/inert, although wl_seat is valid.

Attempts (did NOT help): GDK_BACKEND=wayland env; gdk_display_sync after
gtk_init; gdk_init + gdk_display_open + roundtrip BEFORE gtk_init. All → the same
segfault.

Verdict hypothesis (awaiting the critic): a GTK3-wayland-seat-init quirk on
headless/noop-seat/without-VT. Possible outs: (a) rebuild phosh on GTK4 (needs
glib 2.76, not in Debian 12), (b) rebuild GTK3 with a
gtk_accelerator_get_default_mod_mask patch, (c) accept the phosh-UI as blocked
with the achieved vulkan 120Hz rendering.

## 4. KEY FIXED FACTS (to rely on, do not re-verify)

- phoc 0.36 + wlroots 0.17 vulkan — built, working, panel 1080x2340@120.
- wlroots patches (session.c force-active, vulkan.c fallback) — applied, in /root/wlroots.
- phosh 0.33 + ext_idle patch — applied in /root/phosh (idle.xml removed, ext_idle_notifier).
- libfeedback 0.0.3 in Debian 12, ≥0.2 needed — the only build blocker.
- Battery on mains charging (the phone is disconnected from the laptop while
  charging — SSH unavailable until it returns).
