# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> ## STATUS: Phosh on screen, terminal as a mode (07.12.2026)
>
> By default the screen shows **Phosh**. The `term` mode (a text terminal on the
> screen) remains as a separate mode, switched by `mogen-display`.
>
> **Important:** the `raven-console` channel (entering commands from the laptop
> into the `bash` visible on the phone screen) **no longer works**. It existed in
> the era when the terminal was on the screen; with the arrival of Phosh it lost
> its meaning and is not supported. Control is now via SSH.
>
> | What | State |
> |---|---|
> | Display via DRM/KMS | 1440×3120, panel `s6e3hc3` |
> | Phosh on screen | default, **30–90 fps** via `mogen-blit` (was 1.7–2.1) |
> | `term` mode (terminal) | present, switchable, but not for work |
> | Control | SSH `root@192.168.7.2` |
> | Internet | Wi-Fi primary, `apt` works |
> | The phone's own Wi-Fi | `bcmdhd4389` from `vendor_dlkm`, WPA2 |
>
> **Needed:** a debug terminal available before Phosh starts (an analog of
> Alt+F2..F6 in Debian). Not implemented yet — in TODO.

---

# 1. What this is

The `term` mode puts a text terminal on the Pixel 6 Pro screen: a `bash` from
Debian 12 with a prompt, command history, Tab completion, and full-screen
programs. This is a **mode**, not the default state — by default Phosh runs (see
§2.13).

```
┌──────────────────────────────────────────────────────────┐
│ mogen# nano /etc/hosts                                   │
│                                                          │
│   GNU nano 7.2                        /etc/hosts         │
│ 127.0.0.1       localhost                                │
│                                                          │
│                          [ Read 3 lines ]                │
│ ^G Help    ^O Write Out   ^W Where Is   ^K Cut           │
│ ^X Exit    ^R Read File   ^\ Replace    ^U Paste         │
└──────────────────────────────────────────────────────────┘
```

Android does not participate in this chain: no SurfaceFlinger, no HWComposer, no
`adbd`. Our program turns the screen on via DRM/KMS directly.

**What is missing.** There is no keyboard on the phone, and the input channel from
the laptop into this terminal (`raven-console`) **also no longer exists** — it
only worked in the era when the terminal was the main screen. Control is now via
SSH.

**What is needed.** A debug terminal available **before** Phosh starts: an analog
of Alt+F2..F6 in Debian — switching to virtual consoles where the system can be
fixed if Phosh did not come up. In this kernel `CONFIG_VT=0`, so standard virtual
consoles are unavailable; our own mechanism is needed (see §11, TODO).

---

# 2. How it is built

## 2.1 Layers

```
kernel 6.1.134
  └─ MOG-1 (PID 1)
       ├─ /usr/local/bin/mogen-boot.sh   route, DNS, clock
       ├─ mogen-display boot → mode phosh or term
       │    ├─ phosh: phoc + grim → DRM   (default)
       │    └─ term:  term_final → DRM/KMS + bash on a PTY
       └─ /usr/sbin/sshd                 SSH (the main control channel)
```

`term_final` — one static binary (598 KB) in C. Inside it: DRM initialization, an
ANSI emulator, the Terminus16 font, and launching `bash` on a pseudo-terminal.

## 2.2 Display: DRM/KMS directly

```
/dev/dri/card0        dev 226:0
panel                 samsung s6e3hc3, DSI-1
mode                  1440x3120@60, clock 298620 kHz
backlight             panel0-backlight = 1023
```

Work order:

1. `open("/dev/dri/card0")` + `FD_CLOEXEC` (mandatory, see §6)
2. `GETRES` → 2 CRTC, 1 connector, 4 modes
3. `CREATE_DUMB` 1440×3120, bpp 32 → `pitch = 5760` bytes
4. `MAP_DUMB` + `mmap` → pointer to the framebuffer
5. `ADDFB` → `fb_id`
6. `SETCRTC` (connector, mode, fb) — **after** filling the buffer
7. a repeated `SETCRTC` after each redraw

## 2.3 Panel pixel format

The panel is **not** XRGB8888. The format was determined empirically: a byte
`0xFF` was written on its own and the resulting color was observed.

| Value | Bytes in memory | What is seen | Conclusion |
|---|---|---|---|
| `0x000000FF` | `FF 00 00 00` | nothing | byte 0 = **A** (alpha) |
| `0x0000FF00` | `00 FF 00 00` | red | byte 1 = **R** |
| `0x00FF0000` | `00 00 FF 00` | green | byte 2 = **G** |
| `0xFF000000` | `00 00 00 FF` | blue | byte 3 = **B** |

So the order is `[A, R, G, B]`, not `[B, G, R, X]`. Recalc:

```c
static inline uint32_t C(uint32_t rgb){
    uint32_t r=(rgb>>16)&0xFF, g=(rgb>>8)&0xFF, b=rgb&0xFF;
    return (b<<24)|(g<<16)|(r<<8);
}
```

## 2.4 Orientation

Physically the panel is portrait (1440×3120), but the terminal needs to be
landscape (3120×1440 logical). The coordinate mapping was verified by iterating
four variants **on hardware**; the third turned out working:

```c
px[lx * PITCH + (PW - 1 - ly)] = color;   /* PITCH = 1440, PW = 1440 */
```

where `lx, ly` are logical coordinates (lx — along the text line).

## 2.5 Terminal: PTY + ANSI emulator

> This section describes the mechanics of the `term` mode. Rendering works; there
> is no input into the system through it (see §1, §2.7).

`nano`, `htop`, `less` are ncurses programs. They need a pseudo-terminal,
otherwise they either refuse to work or write escape sequences that turn into
garbage on the screen without parsing. Therefore:

```
fork → setsid → open(pts) → TIOCSCTTY → TIOCSWINSZ(130×30) → execve("/usr/bin/bash","-i")
```

`TERM=linux`. The PTY output is read via `poll()` and goes through the emulator.

Supported sequences:

| Group | What |
|---|---|
| Cursor | `CSI H/f`, `A`, `B`, `C`, `D`, `E`, `F`, `G`, `d` |
| Clearing | `CSI J` (0/1/2), `CSI K` (0/1/2), `CSI X` |
| Insert/delete | `CSI L`, `CSI M`, `CSI @`, `CSI P` |
| Scrolling | `CSI r` (DECSTBM), `CSI S`, `CSI T` |
| Color | `SGR 0/30–37/39/40–47/49/90–97/100–107`, `38;5;n`, `38;2;r;g;b` |
| Inverse | `SGR 7` / `SGR 27` — gives `nano` its **white bars** |
| Screens | `?1049`, `?1047`, `?47` — with the main screen preserved |
| Other | `ESC 7/8` (save/restore), `ESC M` (reverse index), deferred wrap |

Without `SGR 7` and the cell background, `nano` drew without the white bars: the
header and hints merged with the text.

## 2.6 Font

Terminus16 in PSF1 format, scale 3 → a 24×48 pixel cell, 130 columns × 30 rows.
An important detail: in PSF1 the Unicode table goes **after** the glyphs, the
glyphs start at offset 4. Reading them earlier gives a "mess" of wrong characters.

The font is ASCII-only: Cyrillic renders as `?`. This is why the terminal
interface and prompt are Latin.

## 2.7 Input (in the `term` mode)

> **Status: no channel.** `raven-console` and the FIFO `/dev/mogen-tty` have not
> worked since the transition to Phosh. This section describes how it was built —
> for history and in case it needs to be brought back.

Historical input scheme:

```
raven-console (laptop)  →  ssh  →  printf > /dev/mogen-tty  →  poll()  →  write(PTY)
```

FIFO `/dev/mogen-tty`, mode `0666`, opened by **one** descriptor `O_RDWR` and read
via `poll()`. Earlier there were two `open()` calls (`O_RDONLY` + `O_WRONLY`) and
polling with `usleep` — because of this commands were periodically lost: the first
went through, the next didn't.

Input went directly into the PTY, so `bash` did its own echo, history, `Ctrl-C`,
`Ctrl-Z`, job control. The pseudo-terminal held the 130×30 size.

**Now:** input into the system is only via SSH. In Phosh — a virtual keyboard
`zwp_virtual_keyboard_v1` (`mogen-inject`) for unlocking the lockscreen; there is
no full text input from the screen.

## 2.8 Colors

| Element | Color | How it's done |
|---|---|---|
| Prompt `mogen#` | green | `PS1='\[\e[32m\]mogen# \[\e[33m\]'` |
| The typed command | yellow | the prompt ends with `\e[33m` |
| Command output | white | `trap 'printf "\033[0m"' DEBUG` before launch |
| Background | black | buffer clear |

`.bashrc` starts with the standard guard, otherwise `scp` breaks:

```sh
case $- in
    *i*) ;;
      *) return ;;
esac
```

Without it, the `DEBUG`-trap and `alias` leak into non-interactive shells, and
`scp` gets extra bytes in the channel: `Received message too long`.

## 2.9 What is shown on screen by default

Since 28 November 2026 the default screen is **Phosh** (GNOME). Modes are switched
by `mogen-display`, the choice is stored in `/etc/mogen/display` (currently
`phosh`):

| Mode | What's on screen |
|---|---|
| `phosh` | the GNOME shell via headless `phoc` → grim → DRM, scale 4 |
| `term` | a text terminal (`term_final`): PTY + ANSI emulator |

Verified on the device 7 December 2026:
```
cat /etc/mogen/display   → phosh
pgrep -x phoc            → 553 /usr/bin/phoc -S
pgrep -x phosh           → 607 /usr/libexec/phosh
DRM enabled, 1440x3120, scale 4, 1.7 fps
```

### The clock — removed

The `HH:MM` clock with RGB shimmer was the default mode from 27 November, but on
**28 November it was removed from the system**: the `/usr/local/bin/clock` binary
is no longer installed, `mogen-supervisor` knows only `phosh` and `term`.

Full backup: `/root/mogen-clock-backup.tar.gz` (588 KB) — the binary, the
`clock_rgb.c` source, the old `mogen-display`, `etc/display`, a README with return
instructions. Copy in the repository: `display/legacy/clock.c`.

Parameters, if it needs to be brought back:

```
font                          console 8×16 (pixel, not anti-aliased)
scale                         SX=77, SY=87, BOLD=40 thickening → stroke 117 px
centering                     by the actual frame ink (digits have different bbox)
color shimmer                 60 steps = 6 transitions × 10 gradations per channel
step change                   1 second (the full cycle is exactly one minute)
```

The palette is discrete, without smooth transitions:

```
red → yellow → green → cyan → blue → magenta → red
v = i·255/9, i = 0..9  →  0, 28, 56, 85, 113, 141, 170, 198, 226, 255
```

### Panel brightness

```
scale                           0..3152 (not 0..1023!)
default at boot                 10% = 315  (mogen-boot.sh)
change                          raven-bright 20
```

Brightness is set at every boot from `mogen-boot.sh`; the limit is so a static
picture doesn't burn into the panel.

Centering is recomputed on every frame: `1`, `9`, `5` have different ink
boundaries, so fixed offsets give a "drift". Check — by the bbox of the drawn
frame: left/right margins `115/116`, top/bottom `265/265`.

### "phosh ↔ terminal" switching

```
/usr/local/bin/mogen-display [phosh|term|boot]   # on the phone
raven-display [phosh|term|status]                # from the laptop
```

The choice is stored in `/etc/mogen/display` (currently `phosh`). At boot MOG-1
calls `mogen-display boot` and brings up what is recorded. Switching happens on
the fly, without reboot.

The switcher was rewritten in C on 28 November after the rapid-tap bug: `flock`
(didn't take the lock — doesn't switch), idempotency (the needed mode is already
running — does nothing), `SIGTERM`→`SIGKILL` in 120 ms instead of `sleep 1`, launch
via `posix_spawn` with `POSIX_SPAWN_SETSID`. Verified: 12 parallel `toggle` → 2131
ms, exactly **1 process** at the end.

## 2.10 Hardware: what is actually available

Everything is read from sysfs; no drivers had to be written. A separate tool —
`mogen-hw` (C, 926 KB), prints nothing to the screen.

```bash
mogen-hw            # full report
mogen-hw bat        # battery in one line
mogen-hw temps      # temperatures
mogen-hw json       # JSON for scripts
mogen-hw disp       # screen state
mogen-hw screen off|on   # turn the panel off/on (bl_power)
```

From the laptop: `raven-hw`, `raven-hw bat|temps|json|log`, `raven-screen off|on`.

### Available

| What | From | Values |
|---|---|---|
| **Battery** | `/sys/class/power_supply/battery/` | charge %, status, health, voltage, current, °C, cycles (594), capacity, technology |
| **15 temperature sensors** | `/sys/class/thermal/thermal_zone*` | `BIG/MID/LITTLE/G3D/ISP/TPU`, `battery`, `maxfg`, `qi_therm`, `disp_therm`, `usb_pwr_therm*`, `gnss_tcxo_therm`, `quiet/neutral_therm` |
| **Power sources** | `/sys/class/power_supply/*` | `battery`, `usb`, `dc`, `wireless`, `main-charger`, `pca9468-mains`, `gcpm`, `gcpm_pps`, `maxfg`, TCPC |
| **Screen** | `/sys/class/backlight/panel0-backlight` | brightness `0..3152`, `bl_power` (on/off) |
| **DRM** | `/sys/class/drm/card0-DSI-1` | `enabled`, mode |
| **USB / network** | `/sys/class/net/usb0`, `/proc/net/route` | state, gateway, DNS |
| **System** | `/proc` | uptime, load average, memory, `phoc`/`phosh`/`term_final` processes |

Autolog: `mogen-boot.sh` runs `mogen-hw` every 5 minutes to `/run/mogen-hw.log` —
this is tmpfs, no flash wear.

### Wi-Fi and input — WORK (from the vendor_dlkm of the super partition)

`super` (`sda26`) contains logical partitions; `vendor_dlkm` (53 MB, 328 modules)
and `vendor` (580 MB, firmwares) are mounted via loop directly on the phone.

| What | Module / firmware | Status |
|---|---|---|
| **Wi-Fi BCM4389** | `bcmdhd4389.ko` + `fw_bcmdhd.bin`, `bcmdhd.cal`, `bcmdhd_clm.blob` | WPA2, DHCP, 192.168.0.103 (as of 07.12.2026) |
| **Touchscreen** | `sec_touch.ko` + `goog_touch_interface.ko` + `s6sy79x.bin` | `/dev/input/event2`, 10 touches |
| **Buttons** | — | `/dev/input/event0` (`gpio_keys`) |
| **Fingerprint scanner** | `goodixfp.ko` | `/dev/input/event1` |
| **Vibration** | `haptics-cs40l2x.ko` + `cs40l20.bin` | `/sys/class/leds/vibrator`, 11 waveforms |

Autostart: `/usr/local/bin/mogen-wifi` and `/usr/local/bin/mogen-input` are called
from `mogen-boot.sh`.

### Unavailable (and why)

| What | Reason |
|---|---|
| **Flashlight** | the `flash@0` node with compatible `google,lwis-i2c-device` — part of the LWIS camera stack; `lwis.ko` is present, but the whole camera pipeline is needed |
| **Cameras** | the system only has codecs (`s5p-mfc`, `exynos-jpeg`), no camera pipeline |
| **Audio** | `/dev/snd` is absent — no ALSA card registered, a codec driver is needed |
| **IMU / light / proximity** | IIO only exposes the PMIC power monitors (`s2mpg10/11-odpm`); the sensors are not brought up |
| **Vibration** | the `cs40l25a` driver is visible on i2c, but without a sysfs-class — needs our own ioctl |
| **NFC / ToF** | `st21nfc`, `stmvl53l1` are on i2c, no sysfs interfaces |
| **GPU Mali** | the driver is up (`Probed as mali0`, `mali-mgm` bound, `OPP table not found` resolved, `/dev/mali0` opens); no acceleration in Phosh — rendering on pixman. See `09-GPU.md` |
| **BT / LTE** | modules and firmware are present in `super`, but a userspace stack is needed (bluedroid / QMI) |

### Charging: read, but not accelerated

**Reading the state fully works.** `power_supply` gives charge, status, voltage,
current, temperature, and 10 power sources (see "Available"). `mogen-hw bat` and
`mogen-stats` already use this.

**The problem is elsewhere:** in Debian the phone doesn't draw more than ~500 mA,
so with Phosh on it **slowly discharges even connected to USB**. This is not a
driver failure — `google_charger` and `google_battery` are loaded and count
correctly; dmesg shows:

```
google_charger: usbchg=USB typec=null usbv=0 usbc=494 usbMv=5000 usbMc=100
google_battery: MSC_DIN chg_state=1f40d1a03010015 ... icl=500
```

`icl=500` — an input current limit of 500 mA. This value is raised not by the
kernel, but by an Android userspace daemon via GCPA/pm_qos; Debian has no such a
daemon.

| What | Status |
|---|---|
| Reading charge and status | works |
| 10 power sources in sysfs | visible |
| `google_charger` / `google_battery` | loaded, count |
| Current above 500 mA | NO, there is no daemon to raise `icl` |
| USB-PD / fast charging | NO, a PD stack is needed |
| Indicator in Phosh | UPower might pick up `power_supply` on its own — not checked |

**The first thing to capture at the next boot** (not checked yet):

```bash
for s in /sys/class/power_supply/*/; do
  echo "=== $s"; cat "$s/type" 2>/dev/null; cat "$s/online" 2>/dev/null
  cat "$s/current_now" "$s/voltage_now" 2>/dev/null
done
cat /sys/class/power_supply/usb/input_current_limit 2>/dev/null
cat /sys/class/power_supply/*/constant_charge_current 2>/dev/null
dmesg | grep -iE "google_charger|icl|usbchg"
```

If `input_current_limit` is writable — the task reduces to a script. If not —
`google_charger` analysis is needed (a userspace daemon).

### GPU Mali-G78: the exact failure chain

Verified on the device 07.12.2026. Previously it was thought the power-domains
were at fault — **that is wrong**:

```
ls -la /sys/devices/platform/17461e00.pd-g3d/driver   → exynos-pd YES
cat /sys/class/devlink/*mali*/status                  → available YES
ls /sys/devices/platform/1c500000.mali/driver         → no file NO
cat /sys/kernel/debug/devices_deferred                → 1c500000.mali
```

Both power-domains (`pd-g3d`, `pd-embedded_g3d`) are bound to `exynos-pd`, devlink
in the `available` state. The chain breaks not on them.

**Two real blockers:**

1. **The OPP table is absent.** The DT has the vendor `gpu_dvfs_table_v2`, but not
   the standard `operating-points-v2`, which `_find_opp_table()` looks for. Hence
   `-ENODEV` → `-EPROBE_DEFER` → `devices_deferred`.
2. **`mali-mgm` is not registered.** In the DT it is present as phandle `0x3f`, but
   the platform device is not created → `platform_get_drvdata() == NULL` in
   `mali_kbase_mem.c:1471`.

Both are fixed by the `gpu_opp.ko` and `mali_devices.ko` modules. The sources were
in the project's `hw/`, but were **never built**. The build is solved (see
`research/gpu/GPU-CHAIN.md`); the load is not confirmed — the phone discharged.

Key detail for a rebuild: the symbol CRCs must be taken **from the stock `.ko` on
the device**, not from the kernel tree — the tree has `module_layout` `0xa26bedb1`,
the device has `0xea759d7f`. The table is saved: `research/gpu/Module.symvers.device`.

What is **not** a blocker (verified):

```
mali_pixel.ko        — loaded, ABI matches (DIFF 0/59)
gpu_cooling, google_bcl, bts — loaded
G3D 39 °C            — safe (threshold 45)
```

## 2.11 Buttons, NFC, backup

### Phone buttons — control

`/usr/local/bin/mogen-keys` (C) reads `/dev/input/event0` (`gpio_keys`):

| Button | Action |
|---|---|
| `KEY_VOLUMEUP` | brightness +10% |
| `KEY_VOLUMEDOWN` | brightness −10% |
| `KEY_POWER` | turn the panel off/on (`bl_power`) |

Each press — a 20–30 ms vibration via `/sys/class/leds/vibrator`. The brightness
percentage is stored in `/run/mogen-bright`, launch from `mogen-boot.sh`.

### NFC — the driver is alive

```bash
insmod nfc.ko      → «NFC Core ver 0.1», «Registered PF_NFC protocol family»
insmod st21nfc.ko  → «st21nfc driver version 2.0.1A»
mknod /dev/st21nfc c 10 90      # /proc/misc: 90 st21nfc
```

The node opens. To talk to the chip, an ST/NCI stack is needed (in Android this is
the HAL); the driver itself and the `st54j_fw.bin` firmware are in place.

### Gestures and autonomy

| Component | What it does |
|---|---|
| `mogen-touch` | tap → phosh↔terminal, swipe ↑/↓ → brightness ±10% |
| `mogen-keys` | buttons: volume → brightness, power → screen |
| `mogen-supervisor` | singleton (pid-file), every 15 s restarts what fell: display, Wi-Fi, input, buttons, touch, vibrator |
| `mogen-stats` | CSV into `/var/log/mogen-stats.csv` every 5 min, 512 KB rotation |

### Backup and cleanup

```bash
mogen-backup     # /root/mogen-backup-DATE.tar.gz: /usr/local/bin, /lib/firmware,
                 # /lib/modules/*/extra, wpa_supplicant.conf, /etc/mogen, .bashrc
```

Garbage cleaned: apt-cache 131 MB, `super` images compressed 633 → 295 MB
(`/root/vendor_*.img.gz`, unpack `gunzip -k`). Result: 1.2 GB → 734 MB. No
updates: `apt list --upgradable` → 0 packages, 167 installed.

## 2.12 Audio: the chain traced down to the secure world

The `cs35l41`, `cs40l2x_codec` codecs and the `google-aoc-snd-card` machine load.
The machine waits for AOC — a separate microcontroller that owns the audio traffic.

### What was passed

| Step | Command/fact | Result |
|---|---|---|
| 1. Firmware in place | `/lib/firmware/aoc.bin`, 15 158 976 bytes | |
| 2. Control found | `/sys/devices/platform/19000000.aoc/` : `firmware`, `force_reload`, `revision`, `services`, `sensor_power_enable`, `dmic_power_enable` | |
| 3. AOC power | `aoc-sensor_3v3` = 1, `aoc-sensor_1v8` = 1 | on |
| 4. Explicit load | `echo aoc.bin > .../aoc/firmware` | **firmware accepted**: «successfully loaded firmware version 12567016-polygon type release», «AoC Platform: r4» |
| 5. Signature | «Loading signed aoc image» → `gsa mbox cmd=0x5a returned err=3` | **GSA authentication failed: -16** |

### Why autoload did not work

The driver has the line **«DTS settings prevented AoC firmware from being loaded»**
— the device tree forbids autoload. So `aoc_autoload_firmware` (even `Y`) does
nothing, and the firmware must be fed explicitly via sysfs.

### The wall is cryptography, not the driver

```
aoc: Loading signed aoc image
gsa 17c90000.gsa-ns: mbox cmd=0x5a returned err=3
aoc: GSA authentication failed: -16
```

AOC startup goes through **GSA** (Google Security Assistant) and TrustZone/Trusty.
The drivers are present and loaded (`trusty-core/ipc/log/virtio`), but the channel
into the secure world does not open: `gsa: TZ: failed (-2) to create chan`. The
image signature is not accepted — this is a hardware-protected chain, not a missing
module.

### Result

Audio walked the path "no card" → "the machine waits for AOC" → **"AOC firmware
loaded, GSA authentication stops it"**. Further, either a working channel into
Trusty is needed, or the AOC signing keys — neither is reachable from Linux.

To reproduce the check: `/usr/local/bin/mogen-aoc` (prints the revision and the
last GSA lines), `/usr/local/bin/mogen-audio` (audio summary).

## 2.13 Phosh on the phone screen

A real Phosh 0.24 (the Wayland shell for Linux phones) is running. The clock was
removed from the system, its backup — `/root/mogen-clock-backup.tar.gz`.

### How it works without VT

In this kernel **VT is off** (`console=ttynull`, `/dev/tty0` → ENXIO), so
wlroots/Phosh cannot take DRM directly: libseat requires VT to activate the
session (`Timeout waiting session to become active`).

The workaround is a headless compositor + copying frames into DRM:

```
phoc -S with WLR_BACKENDS=headless, WLR_RENDERER=pixman   → wayland-0
wlr-randr --custom-mode 1440x3120                          → output for the panel
/usr/libexec/phosh                                         → shell
mogen-inject                                               → touch as a virtual pointer
mogen-phosh                                                → frames to the panel
```

Order matters: the mode is set **before** Phosh starts, otherwise phoc crashes.

### Frames to the panel

`mogen-phosh` (C): grim captures a frame → libpng parses → pixels written into the
DRM buffer with a 90° left rotation (the same rotation as the clock). Speed
**1.7–2.1 fps** (measured 07.12.2026). The limit — grim + PNG: ~115 ms/frame (grim
without encode 115–267 ms, a full frame with PNG — 259 ms).

**Replaced 2026-12-09** by `mogen-blit` (C): `wlr-screencopy` → an shm-ring of 3
buffers → precomputed lookup tables → `DRM_IOCTL_MODE_PAGE_FLIP`. Speed **30–90
fps** on the 1080×2340 panel (confirmed by the operator). Key lessons:
`GETRESOURCES`/`GETCONNECTOR` in exynos-drm require counts equal to the kernel's
number (otherwise `EINVAL`/`EFAULT`); `PAGE_FLIP` instead of `SETCRTC`; only one
process can hold `/dev/dri/card0`.

DPMS: after the DRM owner changes, the panel stays `Off`; we turn it on via the
connector's `DPMS` property (`DRM_IOCTL_MODE_SETPROPERTY`), then a **repeated**
`SETCRTC` — without it the frames are not shown.

### Input

`mogen-inject` (C, wayland-client): creates a virtual keyboard
(`zwp_virtual_keyboard_v1`, otherwise Phosh crashes on `gdk_seat_get_keyboard`)
and a virtual pointer (`zwlr_virtual_pointer_v1`), reads `/dev/input/event2`, and
feeds touches as clicks. There is a `--swipe-up` mode (unlock).

### Autostart and liveness

- `/etc/mogen/display` = `phosh`
- `mogen-boot.sh` calls `mogen-phosh-launch` at boot
- `mogen-supervisor` knows the `phosh` mode: if phoc fell — it brings up the whole
  stack, watches frames and the injector (verified: "phosh fell — bringing up the
  whole stack")

### Limitations

- ~~1.7–2.1 fps~~ **REMOVED 2026-12-09**: the fast path via direct `wlr-screencopy`
  was finished in `mogen-blit` → **30–90 fps**. Software rasterization in pixman
  remains; there is no hardware path — either Mali (the kbase path is built, but
  draw crashes with `0x58` — `09-GPU.md` §8.6; [UPDATED 2026-12-10]), or native DRM
  (requires VT, which is absent).
- Scale 4× (360×780 logical from 1440×3120). At 720×1560 + scale 2 it was 3.4 fps,
  but the interface was "ant-sized" — the operator chose 4×.
  [UPDATED 2026-12-10] With `mogen-blit` the working mode is the 1080×2340 panel at
  scale 2 (30–90 fps); the line about 4× belongs to the grim+PNG scheme before
  2026-12-09.
- Brightness: 10% (315 of 3152), set by `mogen-boot.sh` at boot, changed by
  `raven-bright` or buttons/swipes.

---

# 3. What works

Verified on the device (the check date in parentheses):

**Screen and graphics**

| Capability | Check |
|---|---|
| **Phosh on screen** | `phoc -S` + `phosh` alive, DRM enabled, 1440×3120, scale 4, 1.7 fps (07.12.2026) |
| Phosh survives reboot | `cat /etc/mogen/display` → `phosh` (07.12.2026) |
| `term` mode | `raven-display term` → switch to the terminal; works as a screen, but **without an input channel** |
| `bash` rendering | prompt and output drawn on the screen (verified in the terminal era) |
| `nano` — interface | the `GNU nano 7.2` header, white hint bars, `Ctrl-X` — all drew correctly |
| Colored output | `ls --color=auto` (alias in `.bashrc`) |
| Scrolling | multi-line output, the screen doesn't "stick" |

> Escaping and rendering in the `term` mode work. **There is no input:** nothing
> to type commands with (neither a keyboard on the phone, nor `raven-console`).

**Input from the phone**

| Capability | Check |
|---|---|
| Buttons | `VOLUMEUP/DOWN` — brightness ±10%, `POWER` — off/wake (07.12.2026) |
| Touch gestures | tap — switch screen, swipe — brightness ±10% |
| Touchscreen in Phosh | **works** via `mogen-ctouch`: `libinput_path_add_device` → `zwlr_virtual_pointer_v1` (2026-12-09); the wlroots `libinput` backend requires VT and is unavailable |
| Vibration | `/sys/class/leds/vibrator` present (07.12.2026) |

**Services and autonomy**

| Capability | Check |
|---|---|
| Supervisor | `mogen-supervisor` alive, log `/var/log/mogen-supervisor.log` (07.12.2026) |
| Stats to disk | `mogen-stats` → `/var/log/mogen-stats.csv` every 5 minutes |
| Wi-Fi at boot | `wpa_state=COMPLETED`, 192.168.0.103 (07.12.2026) |
| Network and internet | `ip route get 1.1.1.1` → `dev wlan0`; `curl` http=200 in 0.24 s (07.12.2026) |
| Several commands in a row | 5 quick separate SSH calls → 5/5 executed |

---

# 4. What's missing

- **Native touch in Phosh.** The kernel has no VT (`CONFIG_VT` = 0). Clarification
  2026-12-09: `libinput` sees the sensor and classifies it correctly
  (`INPUT_PROP_DIRECT` + `ID_SEAT`), but the `libinput` backend in wlroots waits for
  an active session (`backend.c:91`). Details in `PROJECT_STATUS.md`, the
  2026-12-09 21:45 entry. Hence libseat does not activate the session, and the
  wlroots DRM-backend is impossible. Phoc runs headless and does not open
  `/dev/input/event*` at all. The bridge is `mogen-inject` (virtual pointer and
  keyboard); the lockscreen requires a passcode that isn't on screen.
- **On-screen keyboard and input channel.** There is no native keyboard in Phosh;
  `raven-console` (typing from the laptop into the on-screen terminal) no longer
  works. There is only the virtual `zwp_virtual_keyboard_v1` for unlocking the
  lockscreen. Text is entered via SSH.
- **A debug terminal before Phosh.** No analog of Alt+F2..F6: the kernel has no VT,
  so if Phosh did not come up — nothing can be done on the screen, SSH is needed.
- **Cyrillic in the terminal.** The font is ASCII-only, Cyrillic → `?`. In Phosh
  Cyrillic is displayed (the shell's own font).
- **Hardware acceleration.** Software pixman; frames go to the panel via
  `mogen-blit` — **30–90 fps** (was 1.7–2.1 fps on grim+PNG). The Mali driver is up;
  [UPDATED 2026-12-10 15:55] the kbase path is built; `0x58` (the slot 1 job,
  vertex/tiler) is gone after the ShaderEnv fix, the fragment job — `0x04
  TERMINATED`, no frame (`09-GPU.md` §8.6); the other option — native DRM (requires
  VT, which is absent).
- **Audio.** The AOC firmware loads («successfully loaded firmware 12567016-
  polygon»), but start is blocked by GSA authentication via TrustZone:
  `GSA authentication failed: -16`, `gsa: TZ: failed (-2)`.
- **LTE modem.** The `cpif`/`rmnet` modules and the `g6.app` firmware are present,
  a QMI stack is needed.
- **Bluetooth.** The drivers (`bluetooth`, `btqca`, `hci_uart`, `btbcm`) and
  firmwares (`BCM.hcd`, `BTFW_*.hcd`) are loaded, but the UART for BT is not
  described in the DT — `/dev/ttySAC*` are not created, `/sys/class/bluetooth` is
  empty.
- **Cameras and flashlight.** `lwis.ko` is present, but a full CSI/ISP pipeline is
  needed.
- **GPU acceleration.** The `mali_kbase` driver is up (`Probed as mali0`, `OPP
  table not found` resolved 7 December; see `09-GPU.md`), but there is no
  application acceleration: Phosh renders via software pixman. [UPDATED 2026-12-10
  15:55] Clarification: `kbase` works after reboot (`VERSION_CHECK` 11.49), the GL
  context and draw exist; `0x58` was on the slot 1 job (vertex/tiler) and is gone
  after the ShaderEnv fix, the fragment job — `0x04 TERMINATED`; still no
  acceleration and no frame (`09-GPU.md` §8.6).

---

# 5. By what actions it was achieved

> **Historical section (the terminal era, 27 November).** Describes how the
> on-screen terminal was made. Now this is the `term` mode, not the main screen,
> and there is no input into it. Left as a reference: if a debug terminal before
> Phosh (§11) is needed, all of this has to be redone, and these steps are the
> map of the work.

| Step | Concretely |
|---|---|
| Open DRM | `mknod /dev/dri/card0 c 226 0`, `GETRES`, `CREATE_DUMB`, `MAP_DUMB`, `ADDFB`, `SETCRTC` |
| Determine the panel format | 3 fill-by-one-byte experiments → `[A,R,G,B]` |
| Determine orientation | 4 variants on hardware → `px[lx*PITCH + (PW-1-ly)]` |
| Find the right font unpack | PSF1: glyphs from offset 4 |
| Bring `bash` to life | `posix_openpt` + `TIOCSCTTY` + `TIOCSWINSZ` + `execve(bash -i)` |
| Write the ANSI emulator | ~250 lines (the whole `term_v8.c` — 562): cursor, clearing, IL/DL/DCH/ICH, SGR, DECSTBM, alt-screen |
| Fix command loss | one `open(O_RDWR)` + `poll()` instead of two `open()` and polling |
| Fix `SETCRTC fail 13` | `FD_CLOEXEC` on the DRM descriptor |
| Make the `nano` white bars | cell background + `SGR 7/27` |
| Don't break `scp` | the guard at the start of `.bashrc` |
| Remove garbage on `Ctrl-L` | `CSI J` + `CSI H` (verified with the `clear` command) |

Terminal iterations: `term` → `term_v2` (system instead of popen) → `term_v3`
(white output) → `term_v4` (poll) → `term_v5` (PTY) → `term_v6` (CLOEXEC) →
`term_v7` (IL/DL, deferred wrap, scroll-region) → `term_v8` (background, `SGR 7`).

The final version is `term_v8`, aka `term_final`. **The source is lost**, see §8.

---

# 6. Traps that are easy to step into again

**1. `pkill -f term_final` kills your own SSH shell.**
The command line of that shell also contains the word `term_final`. Correctly:
`pkill -x term_final`.

**2. An orphaned `bash` holds the DRM master.**
`bash` inherits the `/dev/dri/card0` descriptor from the terminal. If the terminal
is killed but `bash` left — a new process gets `SETCRTC fail 13` (EACCES). Fixed by
`FD_CLOEXEC` on the DRM descriptor, and leftovers are cleaned like this:

```bash
for p in $(pgrep -f "^bash -i$"); do kill -9 $p; done
```

**3. `/tmp` is tmpfs.**
Everything there disappears on reboot. `rb2`, logs, dumps — only temporary.
Permanent things — into `/usr/local/bin`.

**4. `/dev` after `chroot` — an empty Debian directory.**
If `devtmpfs` is not mounted, the first `> /dev/null` creates a **regular file**,
and then `apt-key` crashes with `cannot create /dev/null`.

**5. `setcrtc` before filling the buffer doesn't help.**
Order: fill the framebuffer → `SETCRTC`. Otherwise what was there stays on screen
(e.g. the Google logo).

---

# 7. Network and internet

## 7.1 Scheme

Two independent paths, **Wi-Fi primary**. The measurement below is for the "."
network (the era before 07.12.2026); on 07.12.2026 the phone gets 192.168.0.103 in
the `TP-LINK_4DE45E` network, check — the "Wi-Fi at boot" table above:

```
phone ──Wi-Fi── router (network ".", gateway 192.168.43.7) ──► internet  ← primary
   192.168.43.81

phone ──USB── laptop 192.168.7.1 ──► internet      ← fallback, metric 600
   192.168.7.2       dnsmasq + NAT
```

`ip route get 1.1.1.1` → `via 192.168.43.7 dev wlan0`.

Networks are taken from `/etc/wpa_supplicant/wpa_supplicant.conf` (several networks
with priorities), the gateway is read from the DHCP route, not assumed as `.1`.

Verified after a clean boot:

```
ping 1.1.1.1         → 0% loss, 15–49 ms
curl deb.debian.org  → http=200 in 0.6 s
apt-get update       → Hit:1 http://deb.debian.org/debian bookworm InRelease
```

## 7.2 What is needed for this

On the laptop:

```bash
nmcli connection modify mogged-usb ipv4.method shared ipv4.addresses 192.168.7.1/24
nmcli connection up mogged-usb
```

NetworkManager brings up `dnsmasq` (192.168.7.10–254) and NAT via `nftables`.

On the phone (this is what `/usr/local/bin/mogen-boot.sh` does at every boot):

```sh
ip route replace default via 192.168.7.1 dev usb0
printf 'nameserver 192.168.7.1\nnameserver 1.1.1.1\n' > /etc/resolv.conf
chmod 644 /etc/resolv.conf
/usr/sbin/chronyd -q 'pool pool.ntp.org iburst'     # chrony, pure C
```

## 7.3 Three reasons `apt` did not work

| Symptom | Cause | Solution |
|---|---|---|
| `Temporary failure resolving 'deb.debian.org'` | `/etc/resolv.conf` had mode `600`, while apt's HTTP method runs as user `_apt` | `chmod 644` |
| `apt-key: cannot create /dev/null: Permission denied` | `/dev` wasn't `devtmpfs`, `/dev/null` became a regular file | MOG-1 mounts `devtmpfs` on `/dev` |
| `Release file ... is not valid yet (invalid for another 2374d)` | no RTC, the clock started from 2020-01-10 | `chronyd -q` at boot and every 30 minutes |

## 7.4 How Wi-Fi was finally brought up

Everything needed is on the device itself — in the `super` logical partitions
(`/dev/block/sda26`, 8 GB):

```
liblp       geometry 0x616c4467 @4096 · header 0x414C5030 @12288 (slot 65536)
vendor_dlkm_a   53.1 MB @sector 11669504 → 328 modules, incl. bcmdhd4389.ko
vendor_a       580.7 MB @sector 10479616 → 44 firmwares, incl. fw_bcmdhd.bin
```

Mounting directly on the phone (loop is built into the kernel, nodes are created
by hand):

```bash
mknod /dev/loop-control c 10 237 ; mknod /dev/loop0 b 7 0
dd if=/dev/block/sda26 of=/root/vendor_dlkm.img bs=1M skip=5698 count=53
losetup /dev/loop0 /root/vendor_dlkm.img && mount -o ro /dev/loop0 /mnt/vdlkm
```

The module load order matters — exactly this:

```
rfkill.ko → cfg80211.ko → bcmdhd4389.ko
```

Firmwares: `fw_bcmdhd.bin`, `bcmdhd.cal`, `bcmdhd_clm.blob` → `/lib/firmware/`.

Result: `wlan0`/`wlan1`, `dhd_open: EXIT`, PCIe L1ss in the log, WPA2
`TP-LINK_4DE45E`, DHCP 192.168.0.102 at the time of the measurement, 130 Mbit/s,
ping 8/8 without loss (the address has changed since: see 07.12.2026 -> .103).
Autostart — `/usr/local/bin/mogen-wifi` from `mogen-boot.sh`.

---

# 8. Files on the phone

Everything is on the `sda27` partition (ext4), survives reboot:

```
/usr/local/bin/term_final      terminal: DRM + ANSI + PTY + font
/usr/local/bin/mogen-boot.sh   route, DNS, clock sync
/usr/local/bin/rb2             reboot into fastboot (RESTART2 syscall)
/root/.bashrc                  colors, scp/ssh guard, aliases
/etc/apt/apt.conf.d/99force-ipv4
```

On the laptop:

```
host-tools/raven-bright        screen brightness
host-tools/raven-display       switch phosh/term mode
host-tools/raven-hw            hardware report
host-tools/raven-screen        turn the screen off/on
host-tools/raven-vib           vibration
host-tools/mogen-status.sh     status dashboard over SSH
```

`raven-console` remains in `host-tools/`, but is **not used** — the terminal input
channel does not work (see §1 and §2.7).

> **The terminal source is lost.** `term_v8.c` was located in `/tmp/drmtest/`, and `/tmp`
> is tmpfs: after reboot nothing remained of it. Only the built `term_final` binary
> survived (598 KB, on the phone in `/usr/local/bin/`). It cannot be recovered
> verbatim; the logic is described in §5 and §2.5–2.9 of this document, which is
> enough for a re-implementation. See `(см. (удалён) — удалён из публикации)`.
>
> **[WORK 2026-12-12] Recovery from the binary.** TWO binaries survived in
> `rootfs-overlay/usr/local/bin/`: `term_final` (BuildID `27ecf869…`, this is
> term_v8) and `term_v2` (BuildID `8f4dbb84…`). Both — static aarch64, stripped
> (`.text` = 0x5d548 ≈ 382 KB, statically linked libc inside).
>
> **[DONE]** An equivalent source was recovered:
> `rootfs-overlay/usr/local/bin/term_v8_recovered.c` (702 lines, ~80% of the logic).
> Key reverse finding: the binary prints the banner `=== term_v7 pid=%d ... ===` —
> the version number in the source simply was not bumped; the file was historically
> called `term_v8.c`. Binary→code map: main 0x400500, drm_setup 0x4005a0, render
> 0x401f2c, ansi_feed/csi_dispatch 0x400f88–0x401a70, spawn_bash (fork+exec via
> /dev/ptmx) 0x4025d0, put_pixel 0x401ee4, scroll_up/down 0x402224/0x402450. NOT
> recovered (~20%): the byte-for-byte 8×16 font table (@0x45d9c2, 4096 B), the
> 256-color ARGB palette (@0x45d870/…), the exact connector/crtc/mode selection, the
> LED-node path, the full termios flags. These are data/trivia, not affecting the
> skeleton. The build requires `libdrm-dev` (kernel-uapi `drm/drm.h` +
> `linux/fb.h`).

---

# 9. How to use

The main control channel is **SSH**:

```bash
ssh -i $SSH_KEY root@192.168.7.2
```

From the laptop — the utilities from `host-tools/`:

```bash
raven-bright 10                  # brightness in percent
raven-bright                     # show current
raven-display phosh|term|status  # switch screen mode
raven-hw                         # hardware report
raven-screen off|on              # turn the panel off/on
raven-vib 50                     # vibration
mogen-status.sh                  # dashboard: PID 1, uptime, DRM, sshd, disk
```

**Obsolete channel.** `raven-console` (typing commands into the on-screen terminal)
no longer works. Commands like `raven-console --cmd "df -h /"` are not to be used —
ordinary SSH instead.

**Debugging without SSH.** If the network did not come up and Phosh did not start —
there is no access right now. This is a known hole; a debug terminal before Phosh
is needed (§11).

---

# 10. Observability

Without it, blind debugging is impossible — everything below appeared for exactly
this reason.

```bash
kill -USR1 $(pgrep -x term_final)     # dump what is actually drawn
cat /tmp/screen.txt                    # the screen text
cat /tmp/screen_bg.txt                 # the background map: '#' = a filled cell
cat /tmp/term_dbg.log                  # read/kbd/dump
cat /sys/class/drm/card0-DSI-1/enabled # enabled / disabled
```

`screen_bg.txt` is the only way to check `nano`'s white bars without eyes near the
phone: the header and hints are visible as lines of `#`.

---

# 11. Debugging without a screen: what exists and what doesn't

## How to debug now

The only channel is **SSH**. If the network came up, everything is available:

```bash
ssh root@192.168.7.2
cat /proc/1/comm                 # init — our MOG-1
cat /etc/mogen/display           # phosh / term
pgrep -a -x phoc; pgrep -a -x phosh
tail -20 /var/log/mogen-supervisor.log
tail -20 /var/log/mogen-phosh.log
kill -USR1 $(pgrep -x term_final); cat /tmp/screen.txt   # dump the term screen
```

## What's missing: a terminal before Phosh

In Debian this is solved by virtual consoles — **Alt+F2…F6** switch to other VTs,
where the system can be fixed even if the graphical session did not come up.

**In our kernel VT is off** (`CONFIG_VT` = 0, `console=ttynull`). Therefore:

| Way | Available |
|---|---|
| Alt+F2..F6 (virtual consoles) | NO, no VT |
| Serial console | `acm` exists, but breaks USB (see history, KT11d) |
| SSH | only if the network came up |
| On-screen terminal (`term_final`) | draws, but there is nothing to type with |

**Consequence:** if the network did not come up and Phosh did not start — only
`fastboot` and analysis via the `misc` log remain. This is a serious debugging hole.

## What needs to be done (TODO)

A debug terminal available before Phosh starts. Options:

1. **An on-screen terminal + input from buttons/touch.** `term_final` already
   draws; input is needed. Buttons (`event0`) give 3 keys — few, but enough for an
   emergency menu. Touch (`event2`) — an on-screen keyboard can be made.
2. **Mode switching by a button.** POWER+VolumeUp at boot → `mogen-display term`
   instead of `phosh`. Simple and fast.
3. **Our own "virtual console".** A userspace VT analog: several PTYs, switching by
   a button, output via DRM. More complex, but closer to the Debian experience.

Option 2 is minimal and solves the main problem: "Phosh didn't come up, need to get
into the system".

---

*The document was updated 7 December 2026, GPU status clarified 8, 9, and 10
December 2026 ([UPDATED 2026-12-10]: `mogen-blit` 30–90 fps, `mogen-ctouch`, `0x58`
on the fragment job). The state of the terminal era (27 November) is preserved in
§2.5-2.9, §5, §6 as historical material.*
