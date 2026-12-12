# 13-DEVICES.md — MOGEN OS device inventory

> **Updated 07.12.2026.** Complete hardware list of the Pixel 6 Pro (GS101) with
> status in MOGEN OS. Each row is either verified on the device or explicitly
> marked "not verified".
>
> Legend: **works** · **partial** · **not working** · **not verified**
>
> [UPDATED 2026-12-10] Phosh and touch statuses clarified 2026-12-09, GPU — 9–10
> December: see rows 12, 14, 18 of the "Summary" and `09-GPU.md` §8.6.

---

## Summary

| Status | Devices |
|---|---|
| works | 12 |
| partial | 6 |
| not working | 10 |
| not verified | 2 |
| **Total** | **30** |

> [UPDATED 2026-12-12] The summary is aligned with the "Summary table "all
> hardware"" below — the 30-row source of truth. Every `Status` now uses the
> legend (`works` / `partial` / `not working` / `not verified`); the stray
> `yes`/`no`/`PARTIAL` cells are normalized. The previous 35-total count was
> inconsistent with the 30-device list and is superseded.

---

## 1. Screen and graphics

| Device | Status | What exactly |
|---|---|---|
| **Samsung S6E3HC3 panel** (1440×3120) | **works** | DRM/KMS `/dev/dri/card0`, modes `1440x3120x60` and `x120`, turn-on via `SETCRTC` |
| **Brightness / backlight** | **works** | `/sys/class/backlight/panel0-backlight`, scale `0..3152`, now 315 (10%) |
| **Phosh on screen** | **works** | draws, **30–90 fps** via `mogen-blit`; software pixman, no acceleration |
| **On-screen terminal (`term` mode)** | **partial** | draws, but no input: neither a keyboard, nor `raven-console` |
| **GPU Mali-G78 MP20** | **partial** | the driver works: `Probed as mali0`, `/dev/mali0` opens. [UPDATED 2026-12-10 15:55] instead of the proprietary `libGLES_mali.so`, a Mesa/panfrost (Gallium) stack was built: EGL context and draw exist; `0x58` was on the slot 1 job (vertex/tiler) and is gone after the ShaderEnv fix, the fragment job — `0x04 TERMINATED`, no frame (P9 = 190/65536). Still no acceleration in Phosh — `09-GPU.md` §8.6 |

**GPU state (07.12.2026):** the kernel side is up. The OPP table was added to the
DT, `pt_id` restored, the `mali-mgm` driver bound by a forced re-probe, `mali_kbase`
reached `Probed as mali0`, the `/dev/mali0` node opens. The blocker is now in
userspace: `libGLES_mali.so` is neither on the device nor on disk — the Android
partition was wiped. Details: `09-GPU.md`, `GPU-CHAIN.md`.

---

## 2. Input

| Device | Status | What exactly |
|---|---|---|
| **Buttons** (`gpio_keys`) | **works** | `/dev/input/event0`: `VOLUMEUP/DOWN` — brightness ±10%, `POWER` — off/wake (with a direct `DPMS=On`). `mogen-keys` |
| **Touchscreen** (`sec_touchscreen`) | **works** | `/dev/input/event2`, 10 touches, `ABS_X 0..1439`, `ABS_Y 0..3119`. Gestures: tap — switch screen, swipe — brightness. `mogen-touch` |
| **Touch inside Phosh** | **works** | `mogen-ctouch` (2026-12-09): `libinput_path_add_device()` doesn't require libseat/session → `zwlr_virtual_pointer_v1` (motion-absolute + BTN_LEFT). The Phosh frame changes after a tap |
| **Fingerprint scanner** (`goodix_fingerprint`) | **not working** | `/dev/input/event1` present, but no userspace stack (fprintd) |
| **On-screen keyboard** | **not working** | none native; `zwp_virtual_keyboard_v1` only for unlocking the lockscreen |

---

## 3. Power

| Device | Status | What exactly |
|---|---|---|
| **Battery** (maxfg) | **works** | charge %, status, health, voltage, current, °C, cycles (594), capacity 4.28 A·h |
| **Charging (read)** | **works** | 10 sources in `/sys/class/power_supply/*`: `battery`, `usb`, `dc`, `wireless`, `main-charger`, `pca9468-mains`, `gcpm`, `gcpm_pps`, `maxfg`, TCPC |
| **Charging (current)** | **partial** | `icl=500` mA — the limit is not raised. Writes `usb/current_max=100000` and `usb/input_current_limit=2000` are rejected with `Permission denied` even for root with an rw root. `gcpm/current_max` writes, but `icl=500` doesn't change. Result: with the shell running the phone discharges even connected |
| **Wireless charging** | **not verified** | the `wireless` source is visible in sysfs, no tests were run |
| **USB-PD / fast charging** | **not working** | a userspace PD stack is needed |

**Why charging is partial:** the `google_charger` and `google_battery` drivers are
loaded and count correctly — dmesg shows `icl=500`. This value is set not by the
kernel, but by an Android daemon. Without it the limit stays minimal.

### Measurements 8-9 December 2026

Live readings of all power sensors with a discharged battery. Numbers captured in
two states: with the shell running and after stopping it.

| Sensor | Field | With Phosh | After stopping |
|---|---|---|---|
| `battery` | `capacity` | 0-1% | 1% |
| `battery` | `voltage_now` | 3 030 000 µV | 3 478 437 µV |
| `battery` | `current_now` | **-1 314 062** µA (discharge) | **+443 437** µA (charge) |
| `main-charger` | `current_max` | 500 000 µA | 500 000 µA |
| `usb` | `current_now` | 486 500 µA | 486 500 µA |

[FACT] A 1.31 A discharge against a 0.1 A charge — the phone lost charge 13×
faster than it gained. At 3.03 V this is below the cutoff threshold.

[FACT] After stopping `phoc`, `phosh` and `mogen-phosh`, the discharge dropped to
0.11 A, then the sign flipped positive: `+443 mA`. So the pixman shell consumed
more than the charging can give at `icl=500` mA.

[FACT] 9 December measurement: with `mogen-phosh` running the current is negative —
**-711 mA with USB connected**. After `kill -STOP 738` the current became **+400
mA**, load average fell from 2.51 to 1.00. So it is precisely the shell processes
that outweigh the charging.

[FACT] `PID 1 = MOG-1 init`, not `systemd`. **`systemctl` does not work**; stop
processes only with `kill` by PID.

[CONTRADICTION] Two charge counters give different numbers. `battery` showed −955
mA, `maxfg` at the same moment −239 mA, and `maxfg.status=Discharging` against
`main-charger.status=Charging`. After 10 seconds both matched (+443 mA). Cause of
the discrepancy [HYPOTHESIS]: different current integrators, `maxfg` is more
inertial.

[FACT] `usb/input_current_limit` writes as 2000, but the actual
`main-charger/current_max` stays 500000. Writes to `usb/current_max` and
`usb/input_current_limit` are rejected with `Permission denied` even for root with
an rw root.

### Temperatures with the shell stopped, °C

| Zone | Value |
|---|---|
| BIG (big cores) | 56 |
| LITTLE | 45 |
| MID | 42 |
| TPU | 37 |
| **G3D (GPU)** | **36** |
| ISP | 36 |
| battery | 22 |
| USB | 23 |
| display | 24 |

GPU 36 °C confirms it was not loaded.

---

## 4. Network

| Device | Status | What exactly |
|---|---|---|
| **Wi-Fi Broadcom BCM4389** | **works** | `bcmdhd4389.ko` + `fw_bcmdhd.bin` from `super/vendor_dlkm`. WPA2, `wpa_state=COMPLETED`, 192.168.0.103. **Primary route** (`ip route get` → `wlan0`) |
| **USB network (ECM)** | **works** | gadget `18d1:4ee7`, `usb0` 192.168.7.2/24, laptop NAT. **Fallback** (metric 600) |
| **Bluetooth** | **not working** | the drivers (`bluetooth`, `btqca`, `hci_uart`, `btbcm`) and firmwares (`BCM.hcd`, `BTFW_*.hcd`) are loaded, but **the UART for BT is not described in the DT** → `/dev/ttySAC*` not created, `/sys/class/bluetooth` empty |
| **LTE modem** | **not working** | `cpif`/`rmnet` modules and the `g6.app` firmware present, a QMI stack needed |

---

## 5. Audio

| Device | Status | What exactly |
|---|---|---|
| **Speakers / codec** (CS35L41) | **not working** | the codec and machine `google-aoc-snd-card` load, but `/dev/snd` doesn't appear: `aoc_snd_card_probe: wait for aoc output ctrl` |
| **AOC (Audio Output Controller)** | **not working** | firmware loads (`aoc.bin` → «successfully loaded firmware 12567016-polygon»), but start is blocked by **GSA authentication via TrustZone**: `GSA authentication failed: -16`, `gsa: TZ: failed (-2)` |
| **Microphone** | **not working** | depends on AOC |
| **Vibration** (CS40L25A) | **works** | `haptics-cs40l2x.ko` + `cs40l20.bin`: `/sys/class/leds/vibrator`, rev B1, firmware 10.7.9, 11 waveforms. `mogen-vib` |

> **The audio wall is cryptography, not the driver.** The codec, machine and
> firmware are in place; the Secure World (GSA) refuses to accept the AOC signature.
> The workaround is to write our own client to `/dev/aoc` over the ST/Google
> protocol, or to bring up a TrustZone channel.

---

## 6. Communication and radio

| Device | Status | What exactly |
|---|---|---|
| **NFC** (ST21NFC) | **partial** | `nfc.ko` → «NFC Core ver 0.1», `st21nfc.ko` → driver 2.0.1A, node `/dev/st21nfc` (10:90). But `/sys/class/nfc` is empty — an ST/NCI stack is needed (was in the Android HAL) |

---

## 7. Sensors

| Device | Status | What exactly |
|---|---|---|
| **Temperatures** (15 sensors) | **works** | `BIG/MID/LITTLE/G3D/ISP/TPU`, `battery`, `maxfg`, `qi_therm`, `disp_therm`, `usb_pwr_therm*`, etc. G3D 39 °C |
| **ToF rangefinder** (stmvl53l1) | **not verified** | the `stmvl53l1.ko` module is in `vendor_dlkm`, visible on i2c; no interface |
| **IMU / accelerometer** | **not working** | IIO only gives PMIC power monitors (`s2mpg10/11-odpm`) |
| **Light / proximity sensor** | **not working** | same: IIO gives nothing besides PMIC monitors |
| **Magnetometer / gyroscope** | **not verified** | not researched |
| **Barometer** | **not verified** | not researched |

---

## 8. Cameras

| Device | Status | What exactly |
|---|---|---|
| **ISP pipeline** | **loads** | the whole pipeline is inside one `lwis.ko`: 16 devices come up with two `insmod` |
| **Sensors** (main, front, wide) | **not working** | no power: the regulator references in the DT hang in the air (see below) |
| **Flashlight** | **not working** | transport up (`flash@0` bound, `7-0063`, major 485, `/dev/lwis/lwis-flash-lm3644` opens), no standard interface; see 8a |

### What was established 8 December 2026

The previous wording "a full CSI/ISP pipeline and ISP firmware are needed" [ERROR].
The conclusion was drawn from the module list: `csis.ko` and `isp.ko` were searched
separately, without checking that everything is built into one module.

### Load order

`lwis.ko` crashes loading alone:

```
Unknown symbol is_shared_i2c_with_stmvl53l1
Unknown symbol shared_i2c_set_state
```

Cause: the ToF proximity sensor shares the I2C bus with the camera. The working
order:

```sh
insmod stmvl53l1
insmod lwis
```

After this 16 devices come up: `lwis-top`, `lwis-csi`, `lwis-pdp`, `lwis-ipp`,
`lwis-gtnr-align`, `lwis-gtnr-merge`, `lwis-g3aa`, `lwis-itp`, `lwis-mcsc`,
`lwis-scsc`, `lwis-gdc0`, `lwis-gdc1`, `lwis-votf`, `lwis-flash-lm3644`, `lwis-slc`,
`lwis-dpm`.

Major 485. The `/dev/lwis/*` nodes are created by hand: udev in Debian doesn't know
this device class.

### Why the sensors don't answer

The buses are alive: `i2c-1..4` are bound to `hsi2c@10900000..10930000`, the
`exynos5-hsi2c` driver is built in.

The sensors don't answer at addresses `0x3d`, `0x1a`, `0x0c`, `0x24`. The error is
`Remote I/O error` (`EREMOTEIO`), not `ENXIO`. The difference is fundamental: `ENXIO`
means there is no device at the address, `EREMOTEIO` — the address is in the tree,
but the bus got no acknowledgement.

### The root of the problem — power regulators

Exactly one node of fifteen bound to the `lwis-i2c` driver:

```
/sys/bus/i2c/drivers/lwis-i2c/  ->  bind  flash@0  module  uevent  unbind
```

Mapping:

| Node | Power references | Bound |
|---|---|---|
| `flash@0` | none | **yes** |
| `sensor@0` | `ldo1-supply=0x32d`, `ldo2=0x356`, `ldo3=0x357` | no |
| `actuator@0..1` | present | no |
| `eeprom@0..3` | present | no |
| `ois@0..1` | present | no |

[FACT] Phandles `0x32d`, `0x356`, `0x357` are entirely absent from the live tree.

Consequence: at probe the driver calls `devm_regulator_get()`, gets
`-EPROBE_DEFER`, the sensor is not registered, no power, the bus is silent.
`flash@0` is the only node without power references, so the only one that came up.

### What was already tried

| Action | Result |
|---|---|
| `pd-csis` from `suspended` to `active` | didn't help |
| `CIS_CLK3` (24.576 MHz) on | didn't help |
| `rmmod lwis` + `insmod lwis` | a clean 16 -> 0 -> 16 cycle, sensors didn't appear |
| LDO voltage via sysfs | can set, cannot turn on (**the `state` attribute is not writable**) |

[FACT] A regulator is only turned on via `regulator_enable()` from a driver that
needs a DT reference. Via sysfs it can't be done.

### Factory overlay

**Clarified 9 December 2026: the regulators ARE in the live DT.**

The previous edition of this section claimed the power references "hang in the
air" and a DTB edit is needed. This is wrong. Check of the live tree:

```
live.dts:8053  slg51000@75 { compatible = "dlg,slg51000"; reg = <0x75>; status = "ok"; }
               regulators { ldo1..ldo7, ldo_dummy }

live.dts:17154 ldo1-supply = <0x32c>;   -> ldo1 { phandle = <0x32c>; }
live.dts:17155 ldo2-supply = <0x355>;   -> ldo2 { phandle = <0x355>; }
live.dts:17156 ldo3-supply = <0x356>;   -> ldo3 { phandle = <0x356>; }
```

The references resolve to existing nodes. The DT is correct, no reflash is needed.

**The real barrier is the kernel configuration.** The camera power chip is the
SLG51000 (bus i2c-7, address 0x75), and there is no regulator driver in the kernel:

```
# CONFIG_REGULATOR_SLG51000 is not set
```

Without it `lwis` gets `-EPROBE_DEFER` on `ldo1/2/3-supply`, `sensor@0` is not
registered, no power to the sensor, the bus is silent (`EREMOTEIO`).

### Conclusion

There is no need to write an ISP driver — the vendor one works (`lwis.ko`). No DTB
edit is needed — the DT is correct. The SLG51000 regulator driver is needed in the
kernel, i.e. a rebuild with `CONFIG_REGULATOR_SLG51000=y`.

Loading such a driver as a module leads to panic and a fastboot fallback (verified
three times, including with a charged battery). The cause is not proven; a likely
factor — `CONFIG_DEBUG_LIST=y` with `CONFIG_BUG_ON_DATA_CORRUPTION=y` and
`PANIC_ON_OOPS=y` turn any corruption into a panic without pstore.

[WARNING] Fixing this by editing the DTB in `vendor_boot` and reflashing means a
bricking risk. `fastboot fetch` is blocked for all partitions (`Fetching restricted
partition`), a standard backup cannot be made. The safer path is to check whether
the overlay mechanism via `/sys/kernel/config/device-tree/overlays/` is available,
which allows applying a corrected overlay without reflashing.

---

## 8a. Flashlight (LM3644/LM3646): transport up, no light

[FACT] Verified 9 December 2026. The flashlight cannot be lit by any of the five
standard paths. Below — what exactly is up and what closes the paths.

### The transport works

[FACT] `stmvl53l1` and `lwis` are loaded as **stock** modules via `insmod` (not
`modprobe`: no `modules.dep`). Strict order — `stmvl53l1` first, then `lwis`: the
ToF proximity sensor shares the I2C bus with the camera.

```
flash@0 bound to lwis-i2c
i2c-client 7-0063 created
major 485 registered
dmesg: "lwis-flash-lm3644: I2C Device Probe: Success"
/dev/lwis/lwis-flash-lm3644 opens (rc=0)
```

### Five reasons it can't be lit

1. `CONFIG_LEDS_LM3642` and `CONFIG_VIDEO_LM3646` are not set.
2. `lwis` has no «read register» ioctl: `0xC0104C64` only drives LWIS v4/v5/v6
   transactions, and `0x000100` — power-up.
3. `/sys/bus/i2c/devices/7-0063/name` has mode `-r--r--r--`.
4. `7-0063` has **no** `of_node` (`7-0075` slg51000 has one).
5. `driver_override` for i2c is not implemented in this kernel.

Plus a sixth: `delete_device` iterates only `adap->userspace_clients`, while the
`lwis` client is in `adap->clients`.

### There is no standard interface

```
find /sys -name brightness -o -name torch -o -name flash_strobe -o -name flash_timeout
-> empty (except vibrator)
/sys/devices/virtual/lwis/lwis-flash-lm3644 contains only dev/ uevent/ power/
```

### The lwis ABI, reverse-engineered by the disassembler

```
ioctl 0xC0104C64 = _IOWR('L', 0x64, 16 bytes)
request structure:  +0 u32 cmd, +4 u32 seq/status, +8 u64 user_ptr
struct lwis_io_entry = 40 bytes: +0 u32 type, +8 u64 reg, +16 u64 value
opcodes: 0=read, 1=poll, 2=write, 3=poll, 4=RMW
```

### The register map was found

[FACT] `<local>/toolchain/kernel-common/drivers/media/i2c/lm3646.c` and
`include/media/i2c/lm3646.h`.

```
LM3646_I2C_ADDR_REV0 = 0x63   /* EXACTLY matches our DT i2c-addr */
REG_ENABLE   = 0x01
MODE_SHDN    = 0x0
MODE_TORCH   = 0x2
MODE_FLASH   = 0x3
REG_FLAG     = 0x08
REG_TORCH_BR = 0x05
```

### Two errors avoided

[ERROR] `leds-lm3642.c` — this is **LM3642**, a different map (`REG_ENABLE = 0xA`).
Our chip is the LM3644/LM3646 family. The LM3642 map must not be used.

[ERROR] `research/camera/driver/lwisctl.c` and `lwis_min.c` — **hand-made**. The
magic `0x4c` and number `0x64` coincidentally match the vendor's, but the structure
differs. They must not be used against the vendor `lwis.ko`.

### External module

[FACT] `lm3646.ko` was built as an external module: 407 168 bytes, vermagic 1:1. No
regulators in it (verified with `nm -u` and `objdump`). Did not load: without
`rmmod lwis` the address `0x63` is taken.

### The lwis driver DEFECT to remember

[FACT] `unbind` does not call `device_destroy`, the `lwis-flash-lm3644` object
leaks, a repeated `bind` crashes with `-EEXIST` (probe error `-17`).

**Rule: do not `unbind` lwis devices on this kernel.**

[FACT] `/dev/lwis/*` cannot be judged by `mtime`: after loading `lwis` the `mtime`
didn't change, but the nodes became working. The correct criterion — `ENXIO` on
open plus the presence of the major in `/proc/devices`.

### The flashlight power is not from SLG51000

[FACT] `flash@0` is powered via `enable-gpios` (phandle `0x84` =
`pinctrl@10C40000/gpp23`, `0x1c4` = `gpp27`). **It has no `*-supply` at all.** So
`CONFIG_REGULATOR_SLG51000` has **no relation** to the flashlight: a kernel rebuild
with this regulator won't turn the flashlight on.

---

## 9. Storage and filesystem

| Device | Status | What exactly |
|---|---|---|
| **UFS** (`ufs-exynos-gs`) | **works** | after 4 `cbnz→NOP` patches; `sda26` (super, 8 GB), `sda27` (Debian, 109 GB) |
| **Debian 12 on sda27** | **works** | ext4, expanded 1.4 GiB -> 108 GiB, rw, ~734 MB used (after cleanup) |
| **Logging to misc** | **works** | `sda3`, used as the boot log channel |

---

## 10. SoC power management

| Device | Status | What exactly |
|---|---|---|
| **APC Watchdog** | **defeated** | SMC `0x82000504` from EL3, `wdt_disable.ko` masks the reset. Without it — a reset after 60–247 s |
| **G3D power-domains** | **partial** | `pd-g3d` and `pd-embedded_g3d` are bound to `exynos-pd` (devlink `available`), but `suspended` — GPU not used |
| **FMP / FIPS** | **worked around** | 4 `cbnz→NOP` patches in `ufs-exynos-gs.ko`, the patched module `md5 4eff58ae…` |

---

## Summary table "all hardware"

| # | Device | Status | In one line |
|---|---|---|---|
| 1 | Screen (panel) | works | DRM/KMS, 1440×3120 |
| 2 | Backlight | works | scale 0..3152 |
| 3 | Touchscreen | works | event2, 10 touches, gestures |
| 4 | Buttons | works | brightness, power, vibration |
| 5 | Vibration | works | CS40L25A, 11 waves |
| 6 | Battery (read) | works | %, V, A, °C, cycles |
| 7 | Wi-Fi | works | BCM4389, primary route |
| 8 | USB network | works | ECM, 192.168.7.2 |
| 9 | UFS and partitions | works | Debian 109 GB, rw |
| 10 | Watchdog | works | defeated via SMC |
| 11 | Thermal sensors | works | 15 pieces |
| 12 | Phosh | partial | 30–90 fps (`mogen-blit`), no acceleration |
| 13 | On-screen terminal | partial | draws, no input |
| 14 | Touch in Phosh | works | `mogen-ctouch` (2026-12-09); `mogen-inject` — only a mouse pointer |
| 15 | Charging | partial | `icl=500`, slow |
| 16 | NFC | partial | driver present, no stack |
| 17 | G3D power-domains | partial | bound, suspended |
| 18 | GPU Mali-G78 | partial | [UPDATED 2026-12-10 15:55] GL context creates (ES 3.1, `EGL 1.5`), `JOB_SUBMIT` accepted, `gl_smoke` reaches draw; `0x58` was on slot 1 (vertex/tiler), gone after the ShaderEnv fix; the fragment job — `0x04 TERMINATED`, no frame (P9 = 190/65536). Details: `09-GPU.md` §8.6 |
| 19 | Audio / AOC | not working | GSA authentication |
| 20 | Microphone | not working | depends on AOC |
| 21 | Cameras | not working | ISP pipeline loads (16 devices, major 485); sensors without power: no `CONFIG_REGULATOR_SLG51000`, DT correct |
| 22 | Flashlight | not working | transport up; five paths closed, `CONFIG_LEDS_LM3642` not set; power via GPIO, not SLG51000 |
| 23 | Bluetooth | not working | no UART in DT |
| 24 | LTE modem | not working | no QMI stack |
| 25 | Fingerprint scanner | not working | no fprintd |
| 26 | On-screen keyboard | not working | none native |
| 27 | USB-PD | not working | no PD stack |
| 28 | IMU / light / proximity | not working | no IIO drivers |
| 29 | Wireless charging | not verified | not verified |
| 30 | ToF / magnetometer / barometer | not verified | not verified |

**Total: 12 works, 6 partial, 10 not working, 2 not verified (of 30).**

---

## What gives the most for minimal effort

1. **Charging** — raise `icl`. Everything is read, one daemon/script is needed.
2. **GPU** — the modules are built, `insmod` and check remain.
3. **Bluetooth** — a DT node for the UART is needed; drivers and firmwares are ready.
4. **NFC** — a userspace ST/NCI stack is needed.
5. **Debug terminal** — not hardware, but without it there's a risk of getting stuck.

---

*Composed 07.12.2026 from `docs/current/*`, `docs/history/PROJECT_STATUS.md`, live
device measurements and the module composition of `super`. Clarified 08.12.2026
during a full documentation review. [UPDATED 2026-12-10] Clarified Phosh (30–90
fps via `mogen-blit`), touch in Phosh (`mogen-ctouch`) and GPU (the Mesa/panfrost
stack, the `0x58` cause fixed, no frame) — see `09-GPU.md` §8.6.*
