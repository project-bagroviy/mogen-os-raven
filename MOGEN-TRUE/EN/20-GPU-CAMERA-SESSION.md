# Session 8-9 December 2026: GPU and cameras

## Result in one line

The `kbase` protocol was verified on the live device up to `JOB_SUBMIT`. The Mesa
driver was built with `kbase` support instead of a build without it. For the camera
it was found that the whole ISP pipeline already works, and the sensors are stalled
because of power references in the device tree.

---

## 1. GPU: node name and protocol verification

### The error that cost time

The check went against `/dev/mali0` and returned `ENOTTY` (errno 25) on the very
first ioctl. I tried to attribute it to the battery level. The cause was in the
name: the kernel in this run wrote

```
mali 1c500000.mali: Probed as mali1
```

i.e. the device is called `mali1`, major 10, minor 90. While `/dev/mali0` with
numbers `10:89` — a leftover dummy from the previous boot. `open()` on it succeeds,
so the "the device opens" check caught nothing.

The correct check is `ioctl VERSION_CHECK`: on the dummy it gives `ENOTTY`, on the
real node `kernel=11.0`.

### Result on the real node

```
[OK  ] P0 open                fd=3
[OK  ] P1 VERSION_CHECK       kernel=11.0
[OK  ] P2 GET_GPUPROPS        749 bytes, 749 written
[FAIL] P2b PRODUCT_ID         property not found in the catalog
[OK  ] P3 SET_FLAGS
[OK  ] P3b MEM_EXEC_INIT      256 EXEC_VA pages
[OK  ] P4 MEM_ALLOC           cookie=0x41000 | mapped @0x7f8f5f2000 (CPU VA == GPU VA)
[OK  ] P5 JOB_SUBMIT          atom accepted
```

Six steps on pure glibc, without a single line of Android. This disproves the claim
that bionic is mandatory for Mali on this board.

### Why P6 is not passed

In the probe source it is written directly: the atom is sent with `jc = 0`, i.e.
with a null pointer to the job chain. The kernel accepts the job, but there is
nothing to execute, so the completion event does not arrive.

Kernel-side confirmation:

```
$ cat /sys/kernel/debug/mali1/* | head -2
busy_time: 0 idle_time: 0
```

`busy_time: 0` — the GPU executed not a single cycle. This is not a protocol
refusal: the GPU simply was not given work.

To close `P6`, one must put a minimal `[JOB_TYPE_JUMP_TERMINATOR, 0]` chain into
memory and point `atom.jc` at its address. The address works for both CPU and GPU:
in `P4` it was proven that `CPU VA == GPU VA`.

### The PRODUCT_ID mismatch

> **[CORRECTED 9 December, later.]** The text below was written before the
> `GET_GPUPROPS` catalog was fully parsed. `0x090200` is a `REGISTER_LUT` record
> from `dmesg`, NOT `PRODUCT_ID` in Mesa's sense. The real value: `RAW_GPU_ID =
> 0x92020010`, from it `PAN_PROD_ID(9,2,2) = 0x090202`. The current analysis —
> `09-GPU.md` §8.3. The section is preserved as the history of the reasoning.

The kernel reports `0x090200`:

```
Register LUT 00090200 initialized for GPU arch 0x00090200
GPU identified as 0x2 arch 9.2.0 r0p1 status 0
```

Mesa for G78 expects `0x090204` (`VALHALL_MODEL(PAN_PROD_ID(9, 2, 4), ...)`). The
`prod_major` field differs: 2 vs 4. The 9.2 architecture matches.

This must be accounted for before the first driver run, otherwise the device won't
be recognized.

---

## 2. GPU: building the Mesa driver

### The main error — `kbase` was not enabled

The driver was built with default parameters. In Mesa the `panfrost-kmds` option
defaults to `['panfrost', 'panthor']` — these are mainline kernels. The vendor
`kbase` is not in the list.

Sign in the built library: there were 6 `kbase` strings, all service ones. No
`/dev/mali*` strings. Such a driver would not find the GPU under any conditions.

Fix: `-Dpanfrost-kmds=kbase`. After the rebuild there were 116 `kbase` strings, and
`/dev/mali%d` appeared.

### The second error — glibc 2.38 vs 2.36

The first build required `GLIBC_2.38` via the symbols `__isoc23_sscanf`,
`__isoc23_strtoll` and four more. The phone has Debian 12 with glibc 2.36, so the
driver would not load.

Cause: the headers were taken from a Debian 13 (trixie) sysroot, built against
glibc 2.41. The version tags in the headers are already set, so transferring headers
between releases gives false requirements.

The correct solution: one clean Debian 12 sysroot, built in one pass via
`apt-get download` for `arch=arm64`. After that the configuration passed on the
first try, the build — 1085 files without errors.

### Result

| Parameter | Value |
|---|---|
| File | `dist/gpu/libvulkan_panfrost.so` |
| Size | 18 595 936 bytes |
| md5 | `9b8228f2911f39f2880c78f38c785c74` |
| Max glibc | GLIBC_2.36 |
| `__isoc23` symbols | 0 |
| kbase | enabled |

Check under qemu: `dlopen OK`, ICD v5, `vkCreateInstance -> 0`, `physical devices: 0`
(no `/dev/mali*` under qemu).

---

## 3. Energy: why the phone kept turning off

First measurement with the shell running:

| Indicator | Value |
|---|---|
| Battery voltage | 3.03 V |
| Current | -1.31 A (discharge) |
| Charging current | 100 mA |
| CPU load | phoc 50%, phosh 38%, mogen-phosh 15% |

The discharge was 13× the charging. The 3.03 V voltage is below the cutoff
threshold.

After stopping `phoc`, `phosh` and `mogen-phosh` the discharge dropped to 0.11 A,
then the sign flipped positive: +443 mA. So the pixman shell consumed more than the
charging gives at `icl=500` mA.

`usb/input_current_limit` writes as 2000, but the actual `main-charger/current_max`
stays 500000. Writes to `usb/current_max` and `usb/input_current_limit` are rejected
with `Permission denied` even for root with an rw root.

### The screenshotter

There is no separate process. Screenshots are made by `mogen-phosh-launch` itself:
via `libpng16` it writes `/dev/shm/phosh.png`, working with `/dev/dri/card0`
directly. After stopping the shell the file stopped updating.

### The supervisor

`mogen-supervisor` checks and restarts what fell every 15 seconds, i.e. it can
restore the shell. By the operator's decision it must be stopped entirely. The
command was not run: the phone turned off before it was given.

---

## 4. Cameras

The previous conclusion "there is no ISP pipeline, a months-long custom driver is
needed" — an error. The conclusion was drawn from the module list: `csis.ko` and
`isp.ko` were searched separately, without checking that the whole pipeline is built
into one `lwis.ko`.

### Loading

`lwis.ko` alone crashes: it lacks `is_shared_i2c_with_stmvl53l1` and
`shared_i2c_set_state`. Cause: the ToF proximity sensor shares the I2C bus with the
camera. The working order — `insmod stmvl53l1`, then `insmod lwis`.

16 devices come up: `lwis-top`, `lwis-csi`, `lwis-pdp`, `lwis-ipp`, `lwis-gtnr-align`,
`lwis-gtnr-merge`, `lwis-g3aa`, `lwis-itp`, `lwis-mcsc`, `lwis-scsc`, `lwis-gdc0`,
`lwis-gdc1`, `lwis-votf`, `lwis-flash-lm3644`, `lwis-slc`, `lwis-dpm`. Major 485.

### The root of the problem

One node of fifteen bound to the `lwis-i2c` driver — `flash@0`.

| Node | Power references | Bound |
|---|---|---|
| `flash@0` | none | yes |
| `sensor@0` | `ldo1=0x32d`, `ldo2=0x356`, `ldo3=0x357` | no |
| `actuator@0..1`, `eeprom@0..3`, `ois@0..1` | present | no |

**Correction from 9 December 2026 (revision).** This claim is disproven by a live
tree check. The phandle values are off by one.

Fact from `research/gpu/stage0/gpu-recon/live.dts`:

```
ldo1 { phandle = <0x32c>; }   ldo1-supply = <0x32c>;   (line 17154)
ldo2 { phandle = <0x355>; }   ldo2-supply = <0x355>;   (line 17155)
ldo3 { phandle = <0x356>; }   ldo3-supply = <0x356>;   (line 17156)
```

The references resolve to **existing nodes** `slg51000@75` (`live.dts:8053`,
`compatible = "dlg,slg51000"`, `status = "ok"`, inside 8 regulators `ldo1..ldo7`
and `ldo_dummy`). The live tree is correct, no DTB edit is needed.

The wording "overlay offset `0x2ef`" is also wrong: the recount `0x3e + 0x2ee =
0x32c` gives a fact, while `0x2ef` gives `0x32d`.

The real reason the sensor gets no power is the absence of the regulator driver in
the kernel (`# CONFIG_REGULATOR_SLG51000 is not set`), not a broken tree. The driver
gets `-EPROBE_DEFER` precisely because there is no one to service the regulator. The
bus error is `EREMOTEIO`.

Checked and didn't help: putting `pd-csis` into `active`, turning on `CIS_CLK3`
(24.576 MHz), the `rmmod`/`insmod` cycle. The LDO voltage can be set via sysfs, but
not turned on — the `state` attribute is not writable.

In the factory `dtbo.img` the lines `ldo1..ldo7-supply`, `vddd`, `vddi`,
`max77826-regulator`, `regulator-always-on` are present. So the regulators are
described in the overlay, but were lost on application.

### Conclusion

There is no need to write an ISP driver. The task is to fix the device tree.

Risk: editing the DTB in `vendor_boot` and reflashing may brick the phone.
`fastboot fetch` is blocked for all partitions, a standard backup is impossible. The
safer path is to check the overlay via `/sys/kernel/config/device-tree/overlays/`.

---

## 5. What was not done

| Task | Reason |
|---|---|
| Run the Mesa driver on the phone | the phone discharged |
| Add the identifier to Mesa's model table | **done**: `PAN_PROD_ID(9,2,2)` = `0x090202` from `RAW_GPU_ID 0x92020010`; in the report `0x090200` from register LUT figures — these are different sources |
| Close `P6` with a real job chain | not started |
| Stop `mogen-supervisor` | the phone turned off before the command |
| Parse the `GET_GPUPROPS` catalog | the PRODUCT_ID property was not found |
| Fix the regulators in the DT | a hardware risk, a plan is needed |

---

## 6. Related documents

- `MOGEN-TRUE/EN/09-GPU.md` — sections 8.1-8.4 (new)
- `MOGEN-TRUE/EN/13-DEVICES.md` — sections 3 and 8 (updated)
- `<local>/MOGEN-OS/research/gpu/native/kbase_native_probe.c`
- `<local>/MOGEN-OS/dist/gpu/` — the driver, the ICD manifest, the probe
