# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> **Disclaimer.** The documents were prepared with the help of agent AI systems
> (DeepSeek Harness; models `deepseek-v4-pro` and `deepseek-flash`). The AI
> performed log analysis, code generation, image builds, and flashing under the
> operator's supervision. Technical claims were verified on the live device and
> confirmed with command excerpts. This document is not an independently
> peer-reviewed publication; AI authorship affects the style and structure of
> the writing. Architectural and flashing decisions were made by the operator.

---

> ### STATUS: PROBE PROTOCOL PASSED UP TO P5, MESA DRIVER BUILT WITH KBASE (9 December 2026)
>
> Two breakthroughs in the 8-9 December session. First: the `kbase` protocol was
> verified on the live device up to and including step `P5 JOB_SUBMIT`. Second:
> the `libvulkan_panfrost.so` driver was built for ARM with `kbase` support,
> whereas the previous build went without it and would not have seen the GPU at all.
>
> | Level | State |
> |---|---|
> | Module `mali_kbase` | loads |
> | Module `mali_pixel` | loads |
> | Driver `mali-mgm` bound | yes, via `drivers_probe` in `gpu-init` |
> | Probe `mali_kbase` | done; the dmesg name (`mali0`/`mali1`) changes between boots (see 8.1) |
> | `/dev/maliN` | the name and minor number are UNSTABLE between boots (see 8.1) |
> | The correct check | only `ioctl VERSION_CHECK`; `open()` doesn't distinguish the real node from a dummy |
> | Protocol `open`..`JOB_SUBMIT` | passes: `kernel=11.0`, 749 bytes of props |
> | `P6 wait event` | not confirmed: an empty `jc=0` atom was sent |
> | `libGLES_mali.so` | requires the Android runtime, the path is closed |
> | Mesa + Gallium with `kbase` | **verified on hardware**: the GL context creates, `GL_RENDERER=Mali-G68 MC20`, ES 3.1; no drawing (see 8.5) |
> | `PRODUCT_ID` | `RAW_GPU_ID=0x92020010` -> `PAN_PROD_ID(9,2,2)=0x090202`; the entry added, the GPU recognized (see 8.3) |
> | Phosh on GPU | no, works via pixman |
>
> Power: battery 1%, voltage falling to 3.03 V, discharge current 1.31 A. After
> stopping the shell the discharge dropped to 0.11 A, then +443 mA charging began.

> ### CLARIFICATION 10 December 2026
>
> The "STATUS" block above describes the 9 December state. On 10 December
> `kbase_open`, after a normal reboot, **works** again (`VERSION_CHECK` `11.49`),
> `gl_smoke` **reaches draw**, but the fragment job crashes with `0x58
> DATA_INVALID_FAULT` (`Page fault AS0 VA 0`, `source 0x2270/0x270, Shader core,
> fsdc`); no frame (P9 = 135/65536). Details and the next step — §8.6 "T-03 state
> on 2026-12-10". [UPDATED 2026-12-10 15:55] The `0x58` cause is found and fixed
> (ShaderEnv offsets); `0x58` belonged to the slot 1 job (vertex/tiler), the
> fragment job — `0x04 TERMINATED`, no frame, P9 = 190/65536. See §8.6, "Clarification 15:55".

---

# Document 09: GPU (Mali-G78 MP20) — working state

**Revision 07.12.2026.** The document describes the current working state of the
GPU subsystem. The previous 27.11.2026 version contained false claims and was
replaced; its analysis is preserved in `research/gpu/09-GPU-REVIEW.md`.

## Device and versions

| Parameter | Value |
|---|---|
| Model | Pixel 6 Pro (`raven`), Tensor GS101 |
| GPU | Mali-G78 MP20, architecture 9.2.0 r0p1 |
| Kernel | `6.1.134-android14-11-g66e758f7d0c0-ab13748739` |
| Root | Debian 12, aarch64 |
| DDK | `r51p0-00eac0` |
| Drivers | `mali_kbase.ko` + `mali_pixel.ko` from `vendor_dlkm` |
| Image | `out/vb_GPU5.img`, md5 `edccce583b7d54a38343aca184228ff4` |

---

## 1. What was wrong

The GPU refused to start for three independent reasons, which surfaced
sequentially. The first two masked the third.

### 1.1 Module load order

`modules.load` loaded `mali_pixel.ko` late and `pixel_stat_sysfs.ko` early. As a
result `mali_pixel_init_pixel_stats()` crashed on a kobject conflict:

```
sysfs: cannot create duplicate filename '/kernel/pixel_stat/gpu'
```

The module did not load fully, and the `mali-mgm` driver did not register at all.

### 1.2 The OPP table was absent

The DT has the vendor `gpu_dvfs_table_v2` table in a non-standard format. There
was no standard `operating-points-v2` node, so the probe reported:

```
mali 1c500000.mali: OPP table not found (-19)
```

### 1.3 The `pt_id` property was lost

A separate problem found when comparing with the original image. The
`physical-memory-group-manager` node in the earlier-built `vendor_boot` contained
`status = "okay"` instead of the original `pt_id = "gpu_write_alloc"`. The
property was replaced, not added.

---

## 2. The working path: step by step

### Step 1. Module order

The working order in `modules.load`:

```
 61: slc_pt.ko
 62: mali_pixel.ko
 63: mali_kbase.ko
 64: slc_dummy.ko
 65: slc_acpm.ko
 66: slc_pmon.ko
 76: pixel_stat_sysfs.ko
 77: pixel_stat_mm.ko
```

Rule: `mali_pixel.ko` before `mali_kbase.ko`, `pixel_stat_sysfs.ko` after
`mali_pixel.ko`. Backup: `modules.load.bak`.

### Step 2. The OPP table in the DT

The vendor `gpu_dvfs_table_v2` contains 12 rows (frequency kHz / voltage µV):

| Frequency | Voltage |
|---|---|
| 996000 | 848000 |
| 996000 | 762000 |
| 885000 | 701000 |
| 750000 | 572000 |
| 750000 | 510000 |
| 603000 | 471000 |
| 603000 | 400000 |
| 603000 | 351000 |
| 434000 | 302000 |
| 434000 | 251000 |
| 302000 | 202000 |
| 302000 | 151000 |

Rows with the same frequency are collapsed into one, taking the maximum voltage
(stability margin). Result: 6 OPPs at 302, 434, 603, 750, 885 and 996 MHz.

The inserted node:

```dts
gpu_opp_table: opp-table {
    compatible = "operating-points-v2";
    opp-302000000 { opp-hz = /bits/ 64 <302000000>; opp-microvolt = <202000>; };
    opp-434000000 { opp-hz = /bits/ 64 <434000000>; opp-microvolt = <302000>; };
    opp-603000000 { opp-hz = /bits/ 64 <603000000>; opp-microvolt = <471000>; };
    opp-750000000 { opp-hz = /bits/ 64 <750000000>; opp-microvolt = <572000>; };
    opp-885000000 { opp-hz = /bits/ 64 <885000000>; opp-microvolt = <701000>; };
    opp-996000000 { opp-hz = /bits/ 64 <996000000>; opp-microvolt = <848000>; };
};
```

The reference from the `mali@1C500000` node:

```dts
operating-points-v2 = <&gpu_opp_table>;
```

After this the `OPP table not found` message disappeared from dmesg.

### Step 3. Restoring `pt_id`

The original node:

```dts
physical-memory-group-manager {
    compatible = "arm,physical-memory-group-manager";
    pt_id = "gpu_write_alloc";
    phandle = <0x3f>;
};
```

The property is critical. In `memory_group_manager_probe()` `mgm_initialize_data()`
is called, where:

```c
const int ngroups = of_property_count_strings(dev->of_node, "groups") + 1;
mgm_data->npartitions = of_property_count_strings(dev->of_node, "pt_id");
mgm_data->pt_stats = kzalloc(mgm_data->npartitions * sizeof(struct partition_stats), ...);
```

Without `pt_id` the call returns `-EINVAL` (`-22`), `kzalloc` gets a negative size
and returns `NULL`, the probe exits with `-ENOMEM` **without a single log line**.
Hence the silent refusal.

The allowed value must match the `slc-acpm` child node. For the GPU this is
`gpu_write_alloc` (`id=0x28`, `size=0xffffffff`, `priority=0`).

Device check:

```
# ls /sys/firmware/devicetree/base/physical-memory-group-manager/
compatible  name  phandle  pt_id
```

### Step 4. Forced re-probe

The most important part. After steps 1-3 the `mali-mgm` driver still did not bind,
although the `compatible`, `phandle`, `modalias` and module order matched.

The cause is in the initialization order. `mali_pixel_init()` registers the
drivers like this:

```c
platform_driver_register(&memory_group_manager_driver);     /* mali-mgm, first */
platform_driver_register(&priority_control_manager_driver); /* mali-pcm, second */
```

The platform bus tries to match the driver to the device once, at registration.
By that moment the `physical-memory-group-manager` platform device is not ready
for the probe. The refusal is fixed; the bus does not retry. The `mali-pcm` driver
succeeds because it registers second.

Then `mali_kbase`, at its probe, looks for the memory group manager:

```c
pdev = of_find_device_by_node(mgm_node);
kbdev->mgm_dev = platform_get_drvdata(pdev);
if (!kbdev->mgm_dev) {
    dev_info(kbdev->dev, "Memory group manager is not ready\n");
    err = -EPROBE_DEFER;
}
```

The driver isn't bound, `platform_get_drvdata()` returns `NULL`, kbase goes into
`-EPROBE_DEFER` and repeats the probe indefinitely.

The solution is to make the bus retry:

```sh
echo physical-memory-group-manager > /sys/bus/platform/drivers_probe
```

Result in dmesg:

```
mali-mgm physical-memory-group-manager: Memory group manager probed successfully
```

Then kbase must be re-bound, because the previous deferred cycle already ran:

```sh
echo 1c500000.mali > /sys/bus/platform/drivers/mali/unbind
echo 1c500000.mali > /sys/bus/platform/drivers/mali/bind
```

Result:

```
mali 1c500000.mali: Memory group manager successfully loaded
mali 1c500000.mali: Probed as mali0
```

### Step 5. The `/dev/mali0` node

`devtmpfs` is not mounted in the system, the device does not appear automatically.

```sh
cat /sys/class/misc/mali0/dev        # 10 89
mknod /dev/mali0 c 10 89
chmod 666 /dev/mali0
```

Open check:

```
# python3 -c "import os; fd=os.open('/dev/mali0', os.O_RDWR); print('OK', fd)"
OK 3
```

### Step 6. Boot automation

The `/usr/local/bin/gpu-init` script runs steps 4-5. Hooked into
`/usr/local/bin/mogen-boot.sh` **before** the compositor starts:

```sh
if [ -x /usr/local/bin/gpu-init ]; then
    /usr/local/bin/gpu-init
fi
```

Order matters: if Phoc starts earlier, it picks the software renderer and stays on
it until a restart. Work log: `/run/mogen-gpu.log`.

---

## 3. Verification commands

```sh
# the driver is bound
ls /sys/bus/platform/drivers/mali-mgm/

# the probe passed
dmesg | grep -E 'Probed as mali|Memory group manager successfully'

# the device exists and opens
ls -la /dev/mali0

# frequencies
cat /sys/class/devfreq/*mali*/cur_freq
cat /sys/class/devfreq/*mali*/available_frequencies
```

---

## 4. What works

| Element | Confirmation |
|---|---|
| `mali_pixel.ko` loads | `lsmod` |
| `mali_kbase.ko` loads | `lsmod` |
| `pt_id` is read from the DT | `/sys/firmware/devicetree/base/physical-memory-group-manager/pt_id` |
| The OPP table in the DT | 6 points, no `OPP table not found` in dmesg |
| The frequency initializes | `GPU max frequency initialized to 848000 KHz` |
| The `mali-mgm` driver registers | `/sys/bus/platform/drivers/mali-mgm/` |
| `mali-mgm` binds via `drivers_probe` | `Memory group manager probed successfully` |
| `mali_pcm` binds automatically | `Priority control manager successfully loaded` |
| Probe `mali_kbase` finished | `Probed as mali0` |
| `/dev/mali0` opens | `os.open` returns a descriptor |
| Forced kbase re-bind | `unbind` / `bind` work |
| Autostart at boot | `/usr/local/bin/gpu-init` |
| Autostart verified on a clean reboot | `mgm bound OK`, `mali0 ready (10 89)` |
| DDK library found in the factory image | `r51p0-00eac0`, matches the kernel |
| Symbol shim | **statically** 488/488 closed (report `reports/mali-gles-reverse.md`); no working load — see `reports/mali-gles-evidence.md`, the blob rejected |

---

## 5. What doesn't work and why

### 5.1 `libGLES_mali.so` under Android requires the Android runtime

**Background.** First the library wasn't on disk at all: the Android partition
(`sda26`) was wiped, mounting impossible. Then it was found in the factory image
`raven-bp3a.250905.014`, extracted from `vendor.img`: 52 400 608 bytes, DDK
`r51p0-00eac0` — matches the kernel.

**Verified on the device.** The library was copied to `/opt/mali`, all 32
dependencies were collected by a recursive NEEDED walk, a 488-symbol shim was
deployed. Loading hits an architectural limitation.

**Cause.** The library is built for bionic libc. bionic at initialization calls
`__libc_preinit_impl`, which references `rtld_db_dlactivity` — a point serviced
only by the bionic linker. Under the glibc linker a SIGTRAP occurs. Backtrace:

```
#0  rtld_db_dlactivity () from bionic/ld-android.so
#1  __libc_preinit_impl () from bionic/libc.so
#2  call_init ()
```

All symbols resolve; the failure happens before user code is called.

**Second obstacle.** The bionic linker runs on Debian, but requires an
`ld.config.txt` configuration. In Android 14 (API 36) it was moved to protobuf
`linker.config.pb` and is generated on-device via `linkerconfig`, which needs a
full APEX environment. The bionic generator crashes with SIGABRT.

**Consequence.** To use the library, a full Android runtime must be deployed: the
bionic linker, bionic libc, programs built against bionic, and the generated
config. This is not a minimal shim, but a container. Estimate: no less than a full
working day without a guaranteed result. Details: `reports/mali-gles-reverse.md`,
`reports/mali-gles-evidence.md`.

### 5.2 Mesa Panfrost doesn't fit

**Cause.** `panfrost_dri.so` is present in Debian 12, but works via the DRM render
node (`DRM_IOCTL_PANFROST_*`). Our GPU is serviced by the `mali_kbase` interface
via `/dev/mali0`, not via DRM. The only DRM device `renderD128` belongs to
`exynos-drm` (display), not Mali.

**Consequence.** `eglinfo` finds EGL, but the renderer is `kms_swrast`, software.

### 5.3 Panfrost as a DRM driver

**Cause.** Requires binding Mali to the DRM subsystem (`panfrost_drm`), not to
kbase. Panfrost is absent from the phone kernel: in `Image_mod2.lz4` zero matches
for the `panfrost` string. G78 is absent from the model table: in
`panfrost_gpu.c` the last entry is `GPU_MODEL(g57, 0x9001)`.

**What is needed.** A kernel rebuild with `CONFIG_DRM_PANFROST=y`, adding
`GPU_MODEL(g78, 0x9000)`, `hw_features_g78` and `hw_issues_g78` to
`panfrost_features.h` / `panfrost_issues.h`, then rebuilding all vendor modules
against the new kernel and reflashing `boot.img`.

**Consequence.** Hours of work at risk. Valhall support in mainline 6.1 is incomplete.

### 5.4 The Phosh compositor on the GPU

**Cause.** A consequence of the missing GLES. Phoc starts with `WLR_RENDERER=pixman`.

**Consequence (updated 2026-12-09).** The previous grim+PNG scheme gave 1.7-2.1
fps. Replaced with `mogen-blit` (direct screencopy → PAGE_FLIP) → **30-90 fps**.
Rendering is still software, but the "capture-and-copy-frame" bottleneck is removed.

### 5.5 Vulkan

**Cause.** No `vulkan.mali.so` and no ICD.

**Consequence.** `vulkaninfo` doesn't work.

---

## 6. Discarded hypotheses

Checked and not confirmed. Left to avoid re-checking.

| Hypothesis | Check result |
|---|---|
| Failure due to power-domains | Wrong. `pd-g3d` and `pd-embedded_g3d` are bound to `exynos-pd`, devlink `available` |
| Missing OPP symbol exports | Wrong. All symbols exported, the error is from the probe |
| `gpu_opp.ko` / `mali_devices.ko` are needed | Wrong. No such files on disk; OPP is set in the DT |
| The device waits for a supplier | Wrong. `waiting_for_supplier` equals 0 |
| The `pixel_stat/gpu` duplicate blocks | Wrong. With the right module order there is no conflict |
| `driver_override` stuck on `(null)` | Wrong. `(null)` — the kernel prints a NULL pointer, same for all devices |
| Unconfigured `debugfs` blocks | Wrong. Mounts, doesn't affect the result |
| A `mali_pixel.ko` rebuild is needed | Wrong. ABI matches, `__versions` agrees, `DIFF 0 of 59` |
| A kernel rebuild is mandatory | Not required. The task is solved at the DT and module-order level |

---

## 7. Building the modules, if needed

The modules are built and work. If a rebuild is needed, mandatory conditions:

| Condition | What happens without it |
|---|---|
| `-DMODULE` | `.modinfo` gets the `<mod>.vermagic` prefix instead of `vermagic` |
| `-DCONFIG_MODVERSIONS=1` | no `modversions` in the vermagic |
| CRC from the device's `Module.symvers.device` | `disagrees about version of symbol module_layout` |

The device reference `module_layout`: `0xea759d7f`. The host tree has a different
value and must not be used.

```sh
KDIR=<local>/toolchain/kernel-common
make -C $KDIR M=$PWD ARCH=arm64 CC=clang LLVM=1 modules
$KDIR/scripts/mod/modpost -m -a -o Module.symvers -e \
    -i $KDIR/Module.symvers.device <mod>.o
clang --target=aarch64-linux-gnu ... -D__KERNEL__ -DMODULE \
    -DKBUILD_MODNAME='"<mod>"' -DCONFIG_MODVERSIONS=1
ld.lld -r -m aarch64elf -z norelro -T $KDIR/scripts/module.lds --build-id=sha1
```

---

## 8.0. Why drawing couldn't be reached on 10 December (briefly, for the next session)

**Symptom:** in the 9 Dec 14:46 build, `eglInitialize` on the device crashes right
away: `MOGEN: no usable kbase node in /dev/mali0..7`, `eglInitialize failed
(0x3001)`. It doesn't reach the GPU. `kbase_open` **succeeds**, but the context is
not created: `VERSION_CHECK` → `ENOTTY`, `mmap(tracking)` → `ENODEV`. The device is
in `/sys/class/misc/mali1`, the driver bound, kbase writes no dmesg logs on open.

**What was checked and resolved in this session:**
- the EGL/gallium fix (`--whole-archive` for the panfrost object): the `MOGEN: no
  usable kbase node` message is now visible — without the fix it was silently lost;
- `dynamic_debug` has no kbase records, ftrace writes not a single event (checked
  system-wide and on kprobe), `regs_history` syncs with `regs_history_enabled` (the
  earlier "hashes addresses" conclusion is outdated);
- the theoretical path — a rebuilt `mali_kbase` as a **separate module** (a
  third-party `g3d_power_on.ko` already lies in `/root`, so modules load on this
  kernel in principle);
- a direct LKM replacement of the built-in `kbase` on 6.1 doesn't work: `__ksymtab`
  after relinking contains relocations, and some `kbase_*` symbols in `__versions`
  and `kbase.mod.o` are not generated (details: `reports/2026-12-10-lead-T03-kbase-open.md`).

**What to do next session:**
1. Before any module intervention — check the charge and current (with the shell
   running, discharge down to −0.4 A, USB gives only 0.1 A), capture the user-space
   backup (`/root/hostess_backup_*.tar` already exists, 237 MB).
2. A **reboot** step into the same Debian (not a flash): read the early `kbase` log
   from `/proc/1/fd/3` (init holds `/dev/kmsg`) — this is the only unclosed
   question: at which `kbase_device_init`/first-context step the refusal happens.
3. Build the modular `kbase` not from a modified copy of the built-in, but as a
   standalone module from the same sources (`CONFIG_OF`, `KBUILD_EXTMOD`), otherwise
   `__ksymtab`/`__crc` hits the KMI again.

---

## 8.1. Node name: `mali0` vs `mali1` — CONTRADICTION

The 8 December session found a discrepancy that must be recorded separately.

In the docs and scripts (`build/mogen-gpu-install.sh`, line 29) the device is
called `/dev/mali0` with numbers `10 89`. In this boot the kernel said otherwise:

```
[    6.668769] mali 1c500000.mali: Probed as mali1
```

What was on the device:

| Check | Result |
|---|---|
| `/dev/mali0` | exists, major 10, minor **89**, date Jan 1 2020 |
| `/sys/class/misc/mali1/dev` | `10:90` |
| `/sys/class/misc/mali0/dev` | no node |
| `ioctl VERSION_CHECK` on `mali0` | **ENOTTY** (errno 25) — on 8 December |
| `ioctl VERSION_CHECK` on `mali1` | **ok**, `kernel=11.0` |

Conclusion [FACT] on 8 December 2026: `/dev/mali0` with numbers `10 89` was not
bound to Mali — it is a node left from the previous boot or created by hand with
wrong numbers.

**Clarification on 9 December 2026.** In the next boot the situation is the
reverse, and this refutes the "`mali0` is always a dummy" conclusion. The
`eglfinal.log` log:

```
MOGEN: gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)
```

The driver successfully connected exactly to `/dev/mali0` and read `gpu_id =
0x92020010`. So **the `mali0`/`mali1` number is unstable between boots**: any of
them can turn out a dummy. Check not by number and not by `open()` success, but by
`ioctl VERSION_CHECK`. `open()` succeeds on it, which is why the first "the device
opens" check did not reveal the problem. The real node was `mali1`, `10:90`.

Practical consequence: the `open()` check is not a functionality check. The correct
check is `ioctl VERSION_CHECK`, which distinguishes the real node from a dummy
(`ENOTTY`). The node number changes between boots: on 8 December `mali1` was
working and `mali0` gave `ENOTTY`; on 9 December the driver normally connected to
`mali0`.

Recovery procedure:

```sh
cat /sys/class/misc/mali1/dev       # 10:90  (name may be mali0 or mali1)
mknod /dev/mali1 c 10 90
chmod 666 /dev/mali1
/root/kbase_native_probe /dev/mali1
```

The number is taken from `dmesg`, the `Probed as maliN` line, not from a document.
The reason the number changed is not documented [HYPOTHESIS]: the number is
affected by the misc-device registration order at boot, and it can change from
boot to boot.

---

## 8.2. Protocol verification result on the live device (8 December 2026)

The `research/gpu/native/kbase_native_probe` probe was run on `mali1`.

```
=== kbase_native_probe: pure glibc, no Android ===
device: /dev/mali1

[OK  ] P0 open                fd=3
[OK  ] P1 VERSION_CHECK       kernel=11.0
[OK  ] P2 GET_GPUPROPS        749 bytes, 749 written
[FAIL] P2b PRODUCT_ID         property not found in the catalog
[OK  ] P3 SET_FLAGS           
[OK  ] P3b MEM_EXEC_INIT      256 EXEC_VA pages
[OK  ] P4 MEM_ALLOC           cookie=0x41000 flags=0x200f | mapped @0x7f8f5f2000 (CPU VA == GPU VA)
       memory filled 0xAA, first byte = 0xaa
       sizeof(base_jd_atom) = 64 (expected 64)
       sizeof(base_jd_event_v2) = 24 (expected 24)
[OK  ] P5 JOB_SUBMIT          atom accepted
       event 1: code=0x1 atom=0 udata=0x0 (service, skip)
       attempt 2: timeout 500ms
       ...
```

### What this proves

Six protocol steps pass on the real device with pure glibc, without a single line
of Android. This refutes the claim that bionic is mandatory to work with Mali on
this board.

| Step | What is proven |
|---|---|
| `P1` | the kbase ioctl numbering matched, DDK 11.0 |
| `P2` | the kernel gives a property catalog, 749 bytes |
| `P3` | the context flags were accepted |
| `P4` | the buffer allocated, `CPU VA == GPU VA` matched |
| `P5` | the atom accepted by the kernel |

### Why `P6` isn't passed — the reason is in the probe itself

In the source (`kbase_native_probe.c`, the `step_job_submit` step) it is written
directly:

```c
/*
 * Send one atom with jc=0 (empty chain).
 * The goal — verify that the JOB_SUBMIT protocol is accepted by the kernel.
 * There will be no drawing: it needs a real job chain in memory.
 */
atom.jc = 0;
```

`jc=0` — a null pointer to the job chain. The kernel accepts the atom, but there is
nothing to execute, so the completion event does not arrive. This is not a kernel
refusal and not a protocol error: the GPU simply was not given work.

Kernel-side confirmation:

```
$ cat /sys/kernel/debug/mali1/* | head -2
busy_time: 0 idle_time: 0
```

`busy_time: 0` — the GPU executed not a single cycle in the whole time.

### What is needed to close `P6`

Put a real chain into memory, the minimal correct form:

```
[32-bit: JOB_TYPE_JUMP_TERMINATOR, 32-bit: 0]
```

and point `atom.jc` at its address. The address is taken from the `mmap` done at
`P4` (where it was also proven that CPU VA matches GPU VA, so the address works for
both sides).

---

## 8.3. `PRODUCT_ID`: how to read `REGISTER_LUT` and what is really in `gpu_id`

The section was rewritten 9 December 2026. There was an error here: two different
sources (`REGISTER_LUT` in `dmesg` and the `GET_GPUPROPS` catalog) were mixed into
one number.

### What the kernel prints at boot

```
[    1.165434] mali 1c500000.mali: Register LUT 00090200 initialized for GPU arch 0x00090200
[    1.165458] mali 1c500000.mali: GPU identified as 0x2 arch 9.2.0 r0p1 status 0
```

`00090200` — this is the `REGISTER_LUT` register record, **not** `PRODUCT_ID` in
Mesa's sense. `arch 9.2.0 r0p1` — the architecture and revision. `0x2` in `GPU
identified as` stands in the product field, but its bit width and position in this
message differ from the `PRODUCT_MAJOR` bits in `gpu_id`.

### What is really in `gpu_id` (measured, `GET_GPUPROPS`)

`research/gpu/native/kbase_native_probe` parses the `GET_GPUPROPS` property catalog
(83 records, 749 bytes; format: a 32-bit header, `key = hdr >> 2`, `size = 1 <<
(hdr & 3)`) and prints the raw value:

```
[FAIL] P2b gpu_id             product=0x9202 major=0 minor=1 status=0 -> gpu_id=0x92020010
[OK  ] P2c RAW_GPU_ID         RAW_GPU_ID=0x92020010
```

`P2b` is marked `FAIL` historically (an old property-search criterion), but the
value was read correctly — and `P2c` confirms it independently.

The `pan_arch()` / `pan_prod_id()` layout of `0x92020010`:

| Field | Bits | Value |
|---|---|---|
| `ARCH_MAJOR` | 31:28 | **9** |
| `ARCH_MINOR` | 27:24 | **2** |
| `PRODUCT_MAJOR` | 19:16 | **2** |

Therefore `pan_prod_id() = PAN_PROD_ID(9, 2, 2) = (9<<16) | (2<<8) | 2 =` **`0x090202`**.

### What was done

An entry was added to `src/panfrost/model/pan_model.c`:

```c
VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G68", "G78", MODEL_ANISO(ALL), MODEL_TB_SIZES(16384, 8192),
              MODEL_RATES_X(2, 4, 8, 32, 32, 8))
```

The parameters were copied from the existing G78 entry (`PAN_PROD_ID(9, 2, 4)`):
for products 2 and 4 the aniso/tile buffer/rates values are assumed equal. There is
no separate measurement — this is a `[HYPOTHESIS]`.

[FACT] After adding the entry, the driver recognized the device: `gallium attached
to kbase node /dev/mali0 (gpu_id=0x92020010)`, see 8.5.

### Lesson

`REGISTER_LUT` from `dmesg` and `gpu_id` from `GET_GPUPROPS` are **different
quantities with different bit widths**. They must not be mixed. The only reliable
`PRODUCT_ID` source for Mesa — the raw `RAW_GPU_ID` from `P2c`, decomposed by bits
31:28 / 27:24 / 19:16.

---

## 8.4. Building the Mesa driver for ARM with `kbase`

The `libvulkan_panfrost.so` driver was built from Mesa `5a07217f` for `aarch64`.

### The main error of the previous build

The first build went with default parameters, where

```
option('panfrost-kmds', value : ['panfrost', 'panthor'], choices : [..., 'kbase'])
```

i.e. only the mainline `panfrost` and `panthor` kernels are enabled. The vendor
`kbase` was not in the list. Such a driver would not find the device in principle.

Sign in the built library: 6 `kbase` strings, all service ones (`kbase_diag`,
`panvk_vN_kbase_mark_progress`). No `/dev/mali*` paths.

The fix — explicitly specify the kernel:

```sh
-Dpanfrost-kmds=kbase
```

After the rebuild there were 116 `kbase` strings and the `/dev/mali%d` string
appeared.

### Build result

| Parameter | Value |
|---|---|
| File | `dist/gpu/libvulkan_panfrost.so` |
| Size | 18 435 352 bytes |
| md5 | `65ae1f8ef0611c780e53a9553ac61bde` |
| Architecture | `ELF 64-bit LSB, ARM aarch64` |
| Max glibc | **GLIBC_2.34** (`objdump -T`, the highest tag) |
| `__isoc23_*` symbols | 0 |
| Dependencies | `libdrm.so.2`, `libz.so.1`, `libzstd.so.1`, `libstdc++.so.6`, `libc.so.6` |

[FACT] The size and md5 above were re-measured on disk 9 December 2026. The session
report named 18 595 936 bytes and md5 `9b8228f2...` — the file was rebuilt after the
report. The required glibc version turned out **2.34**, i.e. below the target 2.36.

Check under `qemu-aarch64` with a Debian 12 sysroot:

```
dlopen OK
vk_icdGetInstanceProcAddr: 0x7f7061e4ca7c
NegotiateICDInterfaceVersion: 0x7f706210439c
ICD interface version: 5
vkCreateInstance -> 0 inst=0x7f3314c43ea0
physical devices: 0
```

`physical devices: 0` — expected: no `/dev/mali*` under qemu. The driver loads,
exports ICD functions, creates an instance.

### Why the previous build would not run on the phone

Two independent reasons:

1. No `kbase` — the device isn't found.
2. The `GLIBC_2.38` requirement against `2.36` on the phone — the `__isoc23_sscanf`,
   `__isoc23_strtoll` and other symbols. Cause: the headers were taken from a
   Debian 13 (trixie) sysroot, built against glibc 2.41.

The solution to the second problem: one clean Debian 12 sysroot, built in one pass
via `apt-get download` for `arch=arm64`. Headers must not be transferred between
sysroots of different releases — the glibc version tags are already set in them.

---

## 8.5. Gallium (OpenGL) with `kbase`: context creates, NO drawing

> [UPDATED 2026-12-10] The section describes the 9 December state. After a normal
> reboot on 10 December `kbase` works, `gl_smoke` reaches draw; the current barrier
> — `0x58 DATA_INVALID_FAULT` (`fsdc` VA 0), no frame. See §8.6.

[FACT] 9 December 2026 the Gallium build passed, and the GL context creates on the
live device. **This does not mean drawing works.** Below — what exactly works and
where it stopped.

### Why Gallium, not Vulkan

[FACT] `panvk` (Vulkan) for arch 9 in Mesa `5a07217f` is incomplete:

- no `update_tls` for JM (only in `csf/`);
- `state.gfx.tsd` declared only at `PAN_ARCH >= 10`;
- no `flags_2` in `genxml/v9.xml`;
- `mesa_class` doesn't build `panvk_v9_*`.

[FACT] Gallium for arch 9 is ready: `src/gallium/drivers/panfrost/meson.build`
contains `'9'` in `panfrost_versions` and takes `pan_jm.c` for arch 9. So the
OpenGL/Gallium path was chosen as the only available one.

### Build configuration

```sh
meson setup build-gl2 \
  -Dgallium-drivers=panfrost -Dvulkan-drivers= \
  -Dpanfrost-kmds=kbase \
  -Degl=enabled -Dgles2=enabled -Dgles1=disabled -Dglx=disabled \
  -Dplatforms= -Degl-native-platform=surfaceless \
  -Dllvm=disabled
```

[FACT] Read from `build-gl2/meson-info/intro-buildoptions.json`:
`gallium-drivers=['panfrost']`, `vulkan-drivers=[]`, `panfrost-kmds=['kbase']`,
`platforms=[]`, `egl-native-platform='surfaceless'`, `llvm='disabled'`.

**`-Dplatforms=` empty, and `-Degl-native-platform=surfaceless`** — different
things: the first disables window platforms (X11, Wayland), the second chooses
surfaceless as the native EGL platform.

[ERROR this prevents] Without `-Dllvm=disabled` an x86_64 `libLLVM` gets linked and
the ARM build crashes.

### Three patches without which nothing starts

[FACT] All three are present in the Mesa tree and verified against the source.

**1. `src/gallium/drivers/panfrost/pan_device.c`** — the `mog_km_dev_create_kbase()`
function. With `MOGEN_KBASE_NODE` set, it replaces the DRM-fd with `/dev/maliN` and
calls `pan_kmod_dev_create_with_driver(fd, flags, "kbase", NULL, NULL)`. The value
`"0"` is the node index (iterating `/dev/mali0..7`), `/dev/mali0` is the exact path.

*Reason:* `kbase` does not implement `DRM_IOCTL_VERSION`, `drmGetVersion()` returns
NULL, and `pan_kmod_dev_create()` crashes before the driver choice.

**2. `src/panfrost/lib/kmod/pan_kmod.c` and `.h`** — added
`bool pan_kmod_dev_is_kbase(const struct pan_kmod_dev *dev)`.

**3. `src/gallium/drivers/panfrost/pan_context.c`** — in
`panfrost_create_context()`: if `drmSyncobjCreate()` returned an error and
`pan_kmod_dev_is_kbase()`, then `ctx->syncobj = 0` and work continues.

*Reason:* `kbase` does not implement the syncobj-ioctl at all; without the bypass
the GL context did not create.

### The JM-submit bridge: a new file

[FACT] `src/panfrost/lib/kmod/kbase_jm.h` (147 lines) and `kbase_jm.c` (227 lines)
— a bridge for feeding work into the kbase JM queue was written.

```c
struct mog_kbase_ioctl_job_submit { u64 addr; u32 nr_atoms; u32 stride; }  /* 16 b */
_IOW(MOG_KBASE_IOCTL_TYPE, 2, ...)   /* 0x40108002 */

_Static_assert(sizeof(struct mog_base_jd_atom) == 64, "...");
_Static_assert(sizeof(struct mog_base_jd_udata) == 16, "...");
_Static_assert(sizeof(struct mog_base_jd_event_v2) == 24, "...");
```

`mog_kbase_jm_submit(fd, jc, core_req, slot)` sends the atom and waits for the event
via `poll()` + `read()` on the same fd. Events with `atom_number == 0` are service,
skipped.

In `pan_jm.c`, `jm_submit_jc()` with `pan_kmod_dev_is_kbase()` calls
`mog_kbase_jm_submit()` instead of `DRM_IOCTL_PANFROST_SUBMIT`. `core_req` is
converted: fragment -> `MOG_KBASE_JD_REQ_FS` (`1<<6`), vertex/tiler ->
`MOG_KBASE_JD_REQ_T` (`1<<2`).

### Found and fixed error: the dma-buf address

[FACT] In `kbase_kmod.c`, the `kbase_kmod_import_dmabuf` function had:

```c
kbase_bo->gpu_va = (uintptr_t)kbase_bo->gpu_mapping;   /* THE CPU-MAPPING ADDRESS */
```

For `NEED_MMAP` regions the real GPU VA is in `req.out.gpu_va`. Fixed (verified in
the source, lines 1557-1560):

```c
if (kbase_bo->same_va)
    kbase_bo->gpu_va = (uintptr_t)kbase_bo->gpu_mapping;
else
    kbase_bo->gpu_va = req.out.gpu_va;
```

This was a real error: for dma-buf imports all GPU addresses were wrong.

### What works and what doesn't

**Works (verified on the device):**

```
eglInitialize           OK, EGL 1.5
GL_RENDERER             "Mali-G68 MC20 (Panfrost)"
GL_VERSION              "OpenGL ES 3.1 Mesa 26.3.0-devel"
GLSL                    3.10
GL-context              creates
```

**Doesn't work:** drawing. `panfrost_batch_submit` returns an error, no frame.

```
JOB_SUBMIT              accepted by the kernel
job chain               formed correctly
completion event        does NOT arrive within 5 s
frame                   none
```

The wording to stick to: **the context works, drawing does not**. Writing "GL
works" is wrong.

### Why `GL_RENDERER` shows G68, not G78

[FACT] This is **not a GPU detection error**. In the `src/panfrost/model/pan_model.c`
table, Mali-G78 has two entries:

```c
VALHALL_MODEL(PAN_PROD_ID(9, 2, 4), 0, "G68",    "G78", ...)   /* line 91 */
VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G68",    "G78", ...)   /* added for MOGEN */
```

both have `"G68"` as the first label. The renderer string format is `"%s MC%u
(Panfrost)"`, found in the binary. Therefore `Mali-G68 MC20` is printed: `G68` is
the model label in the table, and `MC20` is the core count from `GET_GPUPROPS`, and
it is **correct** (G78 MP20).

The confusion arises right here: the reader sees G68 and thinks the driver did not
recognize G78. One must know about the two-field table format.

### Remaining hypotheses about the missing event

Three, none verified:

1. Wrong `core_req` for `MALI_JOB_TYPE_MALLOC_VERTEX`.
2. A KCPU-atom is needed for JM events.
3. `jc` should point at the job descriptor, not the start of the Malloc Vertex Job
   aggregate.

### A diagnostics ERROR worth remembering

[ERROR] Several hours went into searching "why the packer doesn't write", while
`word[0]` and `word[1]` were read at the `jc` address.

In valhall, the `Job Header` fields `word[0..1]` are **Exception Status** and
**First Incomplete Task**, and they **should be zeros**. The real header is in
`word[4]`.

When diagnosing the job chain, look at:

```
word[4]       job type and index:  type << 1 | index << 16
word[6..7]    the pointer to the next job (next)
```

Actually observed `word[4] = 0x00010016` = `type 11 (MALI_JOB_TYPE_MALLOC_VERTEX)
<< 1 | index 1 << 16`.

[FACT] The build files on disk 9 December:

| Artifact | Size | glibc |
|---|---|---|
| `dist/gpu/gl/libEGL.so.1` | 317 312 b | GLIBC_2.34 |
| `dist/gpu/gl/libGLESv2.so.2` | 68 576 b | — |
| `dist/gpu/gl/libgallium-26.3.0-devel.so` | 24 234 576 b | GLIBC_2.36 |
| `dist/gpu/gl/libgbm.so.1` | 198 880 b | GLIBC_2.36 |

The glibc on the phone is 2.36; the requirements do not exceed it.

[FACT] The lines above are confirmed by logs. The artifacts lie in two copies with
identical md5s:

```
docs/current/logs/                    — the logs themselves are here (in the repository)
MOGEN-OS/dist/gpu/gl/logs/       — the working copy
MOGEN-OS/research/gpu/native/logs/ — the second working copy
```

| File | md5 | What it proves |
|---|---|---|
| `eglfinal.log` | `13eaac1a3cdefe2bfe2ec9b57271c1d7` | the context created, the GPU recognized |
| `eglq4-context.log` | `60678ef0dd30c29c99c381b0b5039183` | `chooseConfig`/`MakeCurrent` work |
| `gl_smoke.log` | `d57ff07be1ebaf404cda061836652f61` | **drawing did NOT pass** |
| `README.md` | `6802cc3d475bb5a32caff73dcc7c0c75` | the origin of each log |

Verbatim from `eglfinal.log`:

```
MESA: info: MOGEN: gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)
MESA: info: MOGEN: kbase has no syncobj support; creating context without it (errno=25)
GL_RENDERER = Mali-G68 MC20 (Panfrost)
GL_VENDOR   = Mesa
GL_VERSION  = OpenGL ES 3.1 Mesa 26.3.0-devel
GLSL        = OpenGL ES GLSL ES 3.10
exit=0
```

### The logs separate two different facts

This is important, because mixing the two conclusions has already led to errors.

| Log | What it proves | What it does NOT prove |
|---|---|---|
| `eglfinal.log` | the context creates, the driver recognizes the GPU, `exit=0` | nothing about GPU work |
| `eglq4-context.log` | `eglChooseConfig` -> config, `eglCreateContext` -> a valid pointer, `eglMakeCurrent` -> 1 | nothing about GPU work |
| `gl_smoke.log` | where exactly it stopped | nothing about success |

Verbatim from `gl_smoke.log`:

```
MESA: error: MOGEN kbase-jm: no completion event for atom 1 after 5000 ms
MESA: error: panfrost_batch_submit failed: 25
MESA: error: export failed
Segmentation fault
```

[FACT] `JOB_SUBMIT` passes, the atom is accepted by the kernel, but the completion
event does not arrive within 5000 ms. After which the process crashes with
`Segmentation fault` (code 139). So "the context is there, no frame" is confirmed
by the log.

Run environment: `LD_LIBRARY_PATH=/root/gl`, `MOGEN_KBASE_NODE=0`,
`MESA_LOADER_DRIVER_OVERRIDE=panfrost`, `timeout 60`.

---

## 8.6. T-03 state on 2026-12-10

**Section revision: 10 December 2026.** The section was completed after the T-03
session (15 reports `FOR_GIT/reports/2026-12-10-lead-T03-*.md`). §8.0 (the 10
December morning state) described the previous state and is left as history: the
"kbase does not create a context" conclusion was **lifted by a reboot** by evening.

### Result in one line

**The context is there, jobs reach the GPU and crash:** the fragment job ends with
`0x58 DATA_INVALID_FAULT`, the GPU reads zero at `VA 0`. No frame. The cause of the
last series of errors was found — a build trap (the thin `libpanfrost-v9.a`
archive), due to which the fragment fixes did not reach the library.

> [UPDATED 2026-12-10 15:55] The text above — the state before the ShaderEnv fix.
> Classification clarification: `0x58` in the `-after-reboot` / `-fragment-null`
> reports belonged to the **slot 1** job (the vertex/tiler pass), while the fragment
> job ends with `0x04 TERMINATED`. See "Clarification 2026-12-10 15:55" below and
> `reports/2026-12-10-lead-T03-shaderenv-offsets.md`.

### Clarification 2026-12-10 15:45: the `0x58` cause is found and fixed

[FACT 2026-12-10, captured by the lead] The `0x58` cause is not only the thin
archive. In `pan_jm.c` ShaderEnv was written by hand at offsets +64/+80/+96/+112,
while in v9 the `Shader Environment` structure occupies **64 bytes** with the fields
`resources` @+32, `shader` @+40, `tls` @+48, `fau` @+56. The writes went into the
next section, the real fields stayed zero → `fsdc` read VA 0. After fixing the
offsets, the `0x58` fault on the **vertex/tiler** job disappeared: was `error
detected from slot 1, job status 0x58` — became only `0x04 TERMINATED` on the
fragment job. The fragment job crash remains, analysis ongoing. The 15:30 build
(26 206 720 B) contains the fix.

### Clarification 2026-12-10 15:55: fix results (the `-shaderenv-offsets.md` report)

[FACT 2026-12-10, captured by the lead] The root cause is confirmed by the generator
(`genxml/v9.xml`, lines 1497–1505; `v9_pack.h`): the v9 `Shader Environment`
structure is **64 bytes**, `resources` @+32 (w8..9), `shader` @+40 (w10..11),
`thread_storage` @+48 (w12..13), `fau` @+56 (w14..15). The MOGEN code wrote at
+64/+80/+96/+112, i.e. 32 B further — into the **next** section. The previous
`POSMAP` diagnostics printed `w20..29`, exactly where MOGEN wrote "shader": the
check confirmed itself.

| What | Before the fix | After the fix |
|---|---|---|
| slot 1 job fault (vertex/tiler) | `0x58 DATA_INVALID_FAULT` + `fsdc VA 0` | **gone** |
| fragment job fault (slot 0) | `0x04 TERMINATED` | `0x04 TERMINATED` (remains) |
| P9 nonzero pixels | 135 / 65536 | **190 / 65536** |

The working library with the fix: md5 `ab56350fb44037f339966782a203a446`, 26 206 720
B; the `libgallium-good-1328.bak` rollback reference — md5
`9226f42463a607ce91d6ddc319e3ddbc`.

**What was checked on the fragment:** the descriptors are valid and read from memory
(`fs = 80000128 00003000 f6000100 0000005f` — stage 2 Fragment; `vs = 80000138
00003800 f6000000 0000005f` — stage 3 Vertex); `LOCAL_STORAGE` is created with zero
(`MOGEN TLS-INIT: size=0 ptr=0`); the `Draw` inserted into the fragment job tail
(HEADER 32 + PAYLOAD 32 + DRAW 1024) CPU-packs correctly (`packed_w26=f7ffe060`),
but the GPU does not take it — the `Fragment Job` in v9 is only `Header + Payload`;
`MOGEN_NO_FRAGJOB=1` removes the fault, but also removes the render; the DCD pointer
write into `PAYLOAD+16` (offset 48) was removed — that is the `Tile Enable Map` field.

**Next step on the fragment:** 1) `TILER_JOB.DRAW` (slot 1) — there
`jm_emit_tiler_draw(..., fs_required=true, ...)` puts the fragment ShaderEnv, verify
against the new offsets (the same ±32 error); 2) `FULLSCREEN_JOB.DCD` — look at
`w10/w11` (shader), not `w20/w21`; 3) if both are valid — zero TLS in
`LOCAL_STORAGE` and/or the `PAYLOAD.Framebuffer` format (a tagged pointer).

### What is confirmed [FACT]

| What | Value | Report |
|---|---|---|
| `kbase_open` after reboot | works: `VERSION_CHECK` = **11.49**, `SET_FLAGS` = 0, `GET_GPUPROPS` = 749, the context creates | `-after-reboot`, `-session-summary` |
| Driver binding | `mali 1c500000.mali: Probed as mali1`; MGM: `Memory group manager probed successfully` | `-session-summary` |
| `gl_smoke` | `RENDERER Mali-G68 MC20 (Panfrost)`, ES 3.1, shaders and FBO OK, **reaches draw** | `-after-reboot` |
| Frame | **P9 = 135 / 65536** nonzero pixels — an empty frame | `-after-reboot`, `-position-ok` |
| Submit order | atom 1 `slot=1` `core_req=0x20006` (MALLOC_VERTEX) — ok; atom 2 `slot=1` `core_req=0x20006` (TILER) — ok; atom 3 `slot=0` `core_req=0x20001` (FRAGMENT) — refusal | `-fragment-null` |
| Fault | `job status 0x00000058 (DATA_INVALID_FAULT)`, `Unhandled Page fault in AS0 at VA 0x0`, `exception 0xC1 TRANSLATION_FAULT, access READ`, `source 0x2270: Shader core 17, fsdc`; then `slot 0 status 0x04 (TERMINATED)`. In a later run — `source 0x270: Shader core 1, fsdc`, `pid 10919` | `-fragment-null`, `-fragment-draw` |
| `MALLOC_VERTEX` / `TILER` | pass (the error is only on the fragment job) | `-fragment-null` |
| POSITION | verified: `POSMAP` = **`equal=1`** on all MALLOC_VERTEX; the "Position shift by 64/128 B" lifted | `-position-ok`, `-fragdraw` |
| Fragment job | assembled as `HEADER + PAYLOAD` **without Draw** (after the 32 B header only Payload: Bound Min/Max, Framebuffer, TileEnableMap) | `-fragdraw` |
| Draw in the fragment job | **did not reach the binary** because of the thin `libpanfrost-v9.a` archive: the built `pan_jm.c.o` contained the fix markers, while `libgallium` got the old `jm_emit_fragment_job` | `-build-trap` |

### Clarifications to the table (appended 2026-12-10 15:30)

- **The empty-frame hash:** P9 = 135/65536, hash `bc73f97d`. This is the "no frame"
  reference: any run with a different hash must be analyzed separately, a run with
  this hash — a repeat of the known refusal. [UPDATED 2026-12-10 15:55] The
  reference belongs to the pre-ShaderEnv-fix build; on the fixed build
  (`ab56350f…`) P9 = **190/65536**, the hash is not given in `-shaderenv-offsets.md`
  — recount at the next run.
- **The shader core number in the fault is not a clue.** The `raw fault status`
  contains `0x2270` (Shader core 17), `0x270` (core 1) and `0x70` (core 0). The
  field contains the core number the scheduler put the job on; **the fault type is
  always the same** — `0xC1 TRANSLATION_FAULT`, access `0x2 READ`, source `fsdc`, VA
  `0` (see `-after-reboot.md`, the header clarification). The fact of reading the
  zero address matters for diagnostics, not the core number.
- **`kbase_open` did not work before the reboot not due to a driver defect.** It was
  the "module unloaded / not bound" state: after a normal reboot `mali_kbase` came
  up on its own (`Probed as mali1`) and the context creates. The morning reports
  `-kbase-open`, `-kbase-session`, `-where-stuck` ("the barrier is `kbase_open`")
  belong to the pre-reboot state and are **invalid** by evening.

### What was checked and excluded by measurement (not hypotheses)

| What was checked | Result |
|---|---|
| Shader A — no uniform/varying | the same fault (`0x58`, `fsdc` VA 0) |
| Shader B — with uniform | the same fault |
| Shader D — with VBO | the same fault |
| `MOG_SKIP_FULLSCREEN=1` (fragment only) | the fault is there |
| Stopped `phoc` compositor | the fault is there — not the compositor's fault |
| System Mesa 22.3.6 from Debian bookworm | **panfrost is absent** (`/usr/lib/aarch64-linux-gnu/dri/`), unusable for tests |
| kbase memory mapping (`MEM_ALLOC` / `SAME_VA`) | works: CPU and GPU addresses match |

Source: `-after-reboot.md` §2/§3, `-session-summary.md` §"Excluded by measurement",
`-fragment-null.md`.

### Building Mesa on the device itself and the thin-archive trap (appended 15:30)

Briefly: **the on-device build was brought to working state** (object and linking),
but a "full rebuild via ninja" is unavailable on the device. Detailed analysis —
`11-BUILD.md` §7f; here only the facts important for T-03.

1. **Packages on the device:** `gcc`, `meson`, `ninja`, `libdrm-dev`, `libzstd-dev`,
   `libexpat1-dev` (the last two are needed by the linker: `-lzstd`, `libexpat.a`).
2. **The compile command** is taken from `build.ninja` and run by the native `gcc
   12`; clang-specific tokens are dropped from ARGS: `--target`, `--sysroot`,
   `-Qunused-arguments`, `-B…clang`, the `-Werror=…` leftovers and clang warnings
   (`-W*-declaration`, `-W*-prototypes`, etc. — they remain separate tokens after
   removing `-Werror=`, only individual `sed`s help). The `pan_jm.c` object
   (`PAN_ARCH=9`) compiles in **~3 s**.
3. **For linking you need:** the real `dri_target.c.o` from the host build (in it
   `kmsro_driver_descriptor` is defined); `g++` instead of `gcc` — for the
   pipe-loader's C++ symbols; removing the `pipe_loader_drm.c.o` duplicate (a
   `sw_helper` duplicate); `libzstd-dev` / `libexpat1-dev`. Linking by `LINK_ARGS`
   from `build.ninja` (`/tmp/cc_link3.sh`) — **~100 s**, then `strip --strip-debug`
   and the substitution in `/root/gl`.
4. **The trap (the main find of the day):** in the migrated `/tmp/mesabuild`
   configuration, the `libpanfrost-v9.a` file is a **thin archive**, 2286 bytes, no
   content, only references to objects. An `ar rcs` edit turns it into a normal
   archive **from one object**, while `ninja` regenerates the thin one on build. Due
   to this, the `jm_emit_fragment_job` fixes (the `FRAGSIMPLE` / `DRAWDRAW3`
   diagnostics) made it into the built `pan_jm.c.o`, but **not** into `libgallium`:
   the old function stayed there, and the fragment job kept assembling as
   `HEADER+PAYLOAD`. This is the reason three fix iterations "had no effect" on the
   dump. See `-build-trap.md`.
5. **The working workaround:** `rm -f libpanfrost-v9.a && ar rcs libpanfrost-v9.a
   libpanfrost-v9.a.p/*.o` (**8 objects**) → linking `/tmp/cc_link3.sh` (~100 s) →
   `strip --strip-debug` → substitution in `/root/gl`. The thin archive becomes
   normal and the fixes really reach the library.
6. **`ninja` does not work in this tree:** the `build.ninja` regeneration (`meson
   --internal regenerate`) crashes, and after disabling it the build hits the
   `<local>/mesa-tools/mesa_clc` path (a host tool). So on the device individual objects
   are compiled by hand, not via `ninja`.
7. **Size and result:** after `strip --strip-debug` the working library —
   **26 172 048 bytes (≈26.2 MB)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`
   (verified on the device 2026-12-10 15:35; all four `.bak`s identical). The 20.9
   MB (20 929 704) figure in `-device-build.md` belongs to the first build variant
   (md5 `c3ae539b`, crashed with `Segmentation fault`), not part of the working
   chain. The on-device library with `POSMAP` diagnostics was run: `gl_smoke` spun
   up, P9 135/65536, `0x58` — as in the working build, i.e. **the build tools work**,
   and the defect is in the fragment-path logic. [UPDATED 2026-12-10 15:55] After
   the ShaderEnv fix `0x58` no longer occurs, P9 = 190/65536; the working build —
   md5 `ab56350fb44037f339966782a203a446` (26 206 720 B). Details —
   `reports/2026-12-10-lead-T03-shaderenv-offsets.md`.

### Power consumption (important for long builds)

[FACT] With the stack running (`phoc` + `mogen-blit`) the drain is **−0.32…−0.38
A**; after stopping the stack — only **−0.05…−0.07 A**. For any long build or
experiment series the stack must be stopped (`mogen-phosh-launch` brings it back).
Source: `-session-summary.md`, the 12:30–12:40 entry.

### What was lifted or fixed

- **[FIXED 2026-12-10] `shader=0x5ff8000000` in the Varying section — not a "128 KiB
  shift", but garbage.** The `VAR` line in the `kbase_jm.c` dump was read at offset
  96 words (384 B) instead of 320 B (80 words), i.e. past the section. The real
  Varying position is 320 B from `jc`. The value is unusable as a clue (see
  `-fragment-null.md`, `-session-summary.md`).
- **[FIXED 2026-12-10] "The culprit is an empty fragment ShaderEnv" — an incomplete
  wording.** Correctly: the fragment job assembled **without a Draw**, and the fixes
  did not reach the binary due to the thin archive (see `-position-ok.md`,
  `-build-trap.md`).
- [FACT] The barrier is **not** kbase and not the hardware: `kbase_open` works after
  the reboot, the memory (MEM_ALLOC/SAME_VA) maps, the vertex and tiler pass.
- [HYPOTHESIS] Remains open: whether the Draw is passed into the fragment job on v9
  via a separate pointer in `Payload.Framebuffer` (`fbd`, `panfrost_emit_fbd`) — the
  comparison of our `jm_emit_fragment_job` with the upstream Mesa `5a07217f` on the
  correct build has not been done yet.

### About fps: what is in the reports and what isn't

| Number | Source | How to read |
|---|---|---|
| **3918.53 fps** | `reports/2026-12-09-T03-gpu-18-defects.md`, P10 (100 frames 256×256) | **not a GPU indicator**: the measurement runs without `glFinish`, and submit that day returned an error — the number is invalid |
| **686 fps** | `reports/mali-gles-deep-reverse.md:615` — the open `panvk-kbase-android` on a **Poco X6 Pro** (D3D11 cube) | an **external reference** from another device, not our measurement |
| 2 fps / 30–90 fps | Phosh (pixman) / `mogen-blit` | software rendering, not GPU |

[FACT] **The "88k fps" number is not in the reports.** Checked with `grep` over the
whole documentation tree: no matches, except mentions of "88k is not in the
reports". If it appears somewhere — it's an error or a paraphrase, not a
measurement; `-shortest-path.md` says this directly.

### Backups and the working library (at 15:30)

- the working `libgallium-26.3.0-devel.so` — md5 `9226f42463a607ce91d6ddc319e3ddbc`
  (98 MB → 20.9–26.2 MB after `strip --strip-debug`; the exact size diverges in the
  reports, see "Open contradictions"), lies in `/root/gl`;
- four `.bak`s alongside: `libgallium-good-1328.bak`, `libgallium-full-1309.so.bak`
  (a verified rollback source), `libgallium-orig-1318.so.bak`, `libgallium-cur.bak`;
- the whole user layer — `/root/hostess_backup_0933.tar` (237 MB). The full list and
  the rollback rule — `12-BACKUPS.md`.

### Open contradictions (unresolved at 15:30)

> [UPDATED 2026-12-10 15:55] The header is left historical: some items below are
> already marked `[RESOLVED 2026-12-10 15:35]`.

- [CONTRADICTION] Both source files from the fps table
  (`2026-12-09-T03-gpu-18-defects.md`, `mali-gles-deep-reverse.md`) are quoted from
  the `-shortest-path.md` report, but in the current `FOR_GIT/reports/` copy they
  are **absent**. The numbers themselves are not re-verified here from the primary
  source; the check is to find these files in the full reports repository or
  re-measure fps on the device with `glFinish`.
- [RESOLVED 2026-12-10 15:35] The on-device `libgallium` size after `strip`: **20.9
  MB** in `-device-build.md` vs **26.2 MB** in `-position-ok.md`. Both reports are
  about the same "object → linking → strip" chain. Requires an `ls -l
  /tmp/mesabuild/...` check and an md5 of the resulting file on the device.
  **Verdict: 26.2 MB is correct** (26 172 048 bytes, md5 `9226f424…`, all four
  `.bak`s identical); 20.9 MB (20 929 704) — the first build variant (md5
  `c3ae539b`), which crashed with `Segmentation fault`.
- [RESOLVED 2026-12-10 15:35] The reboot time: `-after-reboot.md` — a reboot at
  10:05–10:20, while `-kbase-open.md` at 10:40 writes "boot 09:17, uptime 15 min",
  i.e. still without a reboot. The reports were likely written in different session
  branches (host/device) and there was more than one reboot on the device. This does
  not affect the "after reboot kbase came up" fact, but the day's chronology must be
  checked against the device `uptime`.
  **Verdict:** there were **two starts** that day — ~09:17 (before the reboot, the
  `-kbase-open.md` data) and **10:06**, after which `mali_kbase` came up (verified:
  `uptime` 3:14 at 13:20:48 → start 10:06). No contradiction: the reports describe
  different boots of one day.

### Next step

> [UPDATED 2026-12-10 15:45] Items 1–2 below are **done** in the 15:30 build
> (26 206 720 B): the archive rebuilt, `libgallium` linked and lying in `/root/gl`
> with the ShaderEnv fix. The current next step — analyzing the fragment job crash
> (`0x04 TERMINATED`), see "Clarification 15:45" above. Item 3 (the
> `gl_smoke`/`FRAGDUMP` run) remains in force.

1. Rebuild the panfrost archive **from all objects**: delete `libpanfrost-v9.a` and
   recreate `ar rcs libpanfrost-v9.a libpanfrost-v9.a.p/*.o` (8 objects; see
   `-build-trap.md`, §"Workaround", item 2). The thin archive becomes normal.
2. Link `libgallium` and substitute it in `/root/gl` (**after** copying the working
   one — md5 `9226f42463a607ce91d6ddc319e3ddbc`, see `12-BACKUPS.md`).
3. Run `gl_smoke` and capture `FRAGDUMP`: did Draw/ShaderEnv appear in the fragment
   job and did the fault change. **Only after this** the conclusions about Draw and
   `fbd` (see `-fragment-draw.md`, `-build-trap.md`) become reliable.

> [FACT 2026-12-10 15:55] Items 1–2 are already done and checked: `/root/gl` holds
> the ShaderEnv-fixed build — md5 `ab56350fb44037f339966782a203a446`, 26 206 720 B;
> the rollback reference — `libgallium-good-1328.bak` (md5 `9226f424…`, 26 172 048
> B). `0x58` on slot 1 is gone, the fragment job is still `0x04 TERMINATED`. The
> current steps — "Next step on the fragment" above and
> `reports/2026-12-10-lead-T03-shaderenv-offsets.md` §5.

---

## 9. The standard path: commands for the next launch

Further paths, in decreasing realism.

1. **Deploy a full bionic environment.** The bionic linker, bionic libc, programs
   built against bionic, `linker.config.pb` via `linkerconfig` with an APEX
   environment. Volume: no less than a full working day. Meaning: to get GLES. A
   verified obstacle: `__libc_preinit` and the config format.
2. **A kernel rebuild for Panfrost.** `CONFIG_DRM_PANFROST=y`, G78 into the model
   table, rebuilding the vendor modules, flashing `boot.img`. Volume: hours, brick
   risk. Valhall support in 6.1 is incomplete.
3. **Leave as is.** The driver works, `/dev/mali0` is accessible. The compositor on
   pixman, frames via `mogen-blit` — 30-90 fps (since 2026-12-09).

---

## 10. Related documents

| File | Contents |
|---|---|
| `reports/mali-gles-reverse.md` | full library reverse: the 488-symbol map, the pbuffer-path analysis, wrapper variants, 697 lines |
| `reports/mali-gles-evidence.md` | practical device verification: SIGTRAP backtrace, bionic linker check, `linkerconfig` refusal |
| `research/gpu/mali-shim/` | shim artifacts: `android_shim.c` (64 stubs), version scripts, `verify.sh`, `mali_probe.c`, built `.so` |
| `research/gpu/09-GPU-REVIEW.md` | analysis of the false claims of the 27.11.2026 version |
| `research/gpu/GPU-CHAIN.md` | the GPU dependency scheme, verification commands |
| `research/gpu/mali-chain-ru.png` | the chain scheme in Russian |
| `research/gpu/Module.symvers.device` | the reference symbol list from the device |
| `research/gpu/mods/gpu_opp.c` | the OPP module source |
| `reports/2026-12-10-lead-T03-build-trap.md` | **10 December: why the fragment fixes didn't arrive** (the thin `libpanfrost-v9.a`, 2286 bytes, the `ar rcs` workaround from 8 objects) |
| `reports/2026-12-10-lead-T03-shaderenv-offsets.md` | **10 December 15:30–15:55: the `0x58` cause — ShaderEnv offsets** (+64/+80/+96/+112 instead of +32/+40/+48/+56), the v9 structure per `genxml/v9.xml`, the before/after measurement, what remains on the fragment |
| `reports/2026-12-10-lead-T03-device-build.md` | 10 December: building Mesa on the phone — packages, clang flags, linking (`dri_target.c.o`, `g++`, `libzstd-dev`, `libexpat1-dev`) |
| `reports/2026-12-10-lead-T03-position-ok.md` | 10 December: `POSMAP equal=1`, POSITION in place |
| `reports/2026-12-10-lead-T03-fragment-draw.md` | 10 December: three fragment Draw variants, still `0x58` |
| `reports/2026-12-10-lead-T03-fragment-null.md` | 10 December: the failure site (fragment job → `fsdc` VA 0) |
| `reports/2026-12-10-lead-T03-session-summary.md` | 10 December: a summary with raw facts and the `VAR` diagnostics fix |
| `reports/2026-12-10-lead-T03-shortest-path.md` | 10 December: what is and isn't true about fps (`3918.53`, `686`) |
| `reports/README.md` | the index of all reports, including the full list of 15 T-03 reports for 10 December |
| `08-CONSOLE.md` | device control, SSH |
| `13-DEVICES.md` | full hardware inventory |

---

*The document was created 7 December 2026, clarified 8 December 2026 (the wording
about the symbol shim: static closure does not equal a working load).*
*10 December 2026: §8.6 "T-03 state on 2026-12-10" and the header clarification
added; §8.0 left as the history of the morning state.*
*10 December 2026, 15:30: §8.6 amended — the `bc73f97d` hash, the shader-core number
variability in the fault (`0x2270`/`0x270`/`0x70`), the list of measurement-excluded
hypotheses, the on-device build details and the thin-archive trap, the stack power
consumption, the `/root/gl` backups, the open contradictions. Nothing was deleted;
the previous text left in place.*
*10 December 2026, 15:55: §8.6 amended per the `-shaderenv-offsets.md` report — the
`0x58` root cause (ShaderEnv offsets) fixed, the slot 1 fault gone, P9 = 190/65536,
the working build md5 `ab56350f…`; what remains on the fragment.*
*Sources: the `mali_pixel` sources from
`<local>/toolchain/google-gpu/gpu-bluejay-a14/mali_pixel/`, the device dmesg, sysfs,
`/sys/firmware/devicetree/base/`.*

> **[RESOLVED 2026-12-10 15:35, verified on the device]** The size discrepancy was
> resolved by direct measurement: the working `libgallium-26.3.0-devel.so` —
> **26 172 048 bytes (≈26.2 MB)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`; all four
> copies (`libgallium-full-1309.so.bak`, `libgallium-good-1320.so.bak`,
> `libgallium-good-1328.bak`, `libgallium-orig-1318.so.bak`) — the same size and
> md5. The **20.9 MB (20 929 704)** figure belongs to the **first** build variant
> (md5 `c3ae539b`, crashed with `Segmentation fault` before output); it is not part
> of the working chain. To be considered correct: 71 MB → **26.2 MB** after
> `strip --strip-debug`.

> [FACT 2026-12-10, captured by the lead] Clarification: the working one at 15:30 —
> **26 206 720 B** (the 15:30 build, already with the ShaderEnv fix), the backups —
> 26 172 048 B (md5 `9226f424…`). The `0x58` cause — wrong ShaderEnv offsets
> (+64/+80/+96/+112 instead of v9: 64 B, fields @+32/@+40/@+48/@+56); after the fix
> `0x58` on the vertex/tiler disappeared, `0x04 TERMINATED` remains on the fragment
> job (see "Clarification 15:45" at the start of §8.6).

  **Verdict:** on the device that day there were **two starts**: ~09:17 (before the
  reboot, the `-kbase-open.md` data) and **10:06** — the one after which `mali_kbase`
  came up and everything moved (verified by `uptime` 3:14 at 13:20:48). No
  contradiction: the reports describe different boots of one day.
