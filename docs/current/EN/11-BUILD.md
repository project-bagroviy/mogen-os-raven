<a id="top"></a>

# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

---

# Document 11: Building Mesa for MOGEN

**Revision 08.12.2026.** The document describes preparing our own Mesa build for
Mali-G78 on MOGEN. Filled in as results arrive from the lead agent. Everything
not yet confirmed by a run is marked explicitly.

Related documents: `09-GPU.md` (GPU state and `gpu-init`), `10-REVERSE.md`
(protocol reverse-engineering and Android boundaries).

---

## 1. Brief summary

| Question | Answer (updated 2026-12-10) |
|---|---|
| What we build | Mesa, `kbase` backend (JM), GLES on Panfrost/PanVK |
| Source | Mesa 26.3-devel, commit `5a07217f` |
| Where it lives | `<local>/mogged-mesa/mesa-5a07217f.../` (the lead agent's zone); on the device — `/tmp/mesa-src`, `/tmp/mesabuild` (§7f) |
| Already done | unpacking, copying `kbase_kmod.c`/`.h`, editing `meson.build`; **the driver built 9 December (§7d), Gallium built on the host and rebuilt on the device itself 10 December (§7f)** |
| Binary built | **yes**: `libgallium-26.3.0-devel.so`; at 15:55 the working one — md5 `ab56350fb44037f339966782a203a446` (the ShaderEnv-fixed build, 26 206 720 B), the rollback reference — `9226f42463a607ce91d6ddc319e3ddbc` (§7f, `12-BACKUPS.md`) |
| Verified on the device | **yes**: `gl_smoke` — EGL context, shaders, FBO, draw; `0x58` on slot 1 (vertex/tiler) gone after the fix, the fragment job `0x04 TERMINATED`, no frame (P9 = 190/65536) |
| What blocks | the fragment job crash (`0x04 TERMINATED`); hypotheses — zero TLS and the `PAYLOAD.Framebuffer` format; the thin-archive `libpanfrost-v9.a` trap (§7f.4) |

> [UPDATED 2026-12-10] The previous text of this section ("answer as of 08.12.2026",
> "no built library yet", "document status: preparatory") is outdated: on 9
> December the driver was built (§7d), on 10 December Gallium was built and
> verified on the device (§7f). The journal (§8) and section 7c "What we are
> waiting for" are preserved as history of 8 December; their status does not apply
> to 10 December.

---

## 2. Boundaries of responsibility

- The `<local>/mogged-mesa/` directory — **the lead agent's zone**. The reviewer does
  not modify it or build in it: any edits there could diverge from parallel work.
- This document records **what is described and what is verified**, not a
  replacement for the build scripts.

---

## 3. What was downloaded and unpacked

| Element | Value | Status |
|---|---|---|
| Mesa version | 26.3-devel | per the lead agent's message |
| Commit | `5a07217f` | per the lead agent's message |
| Directory | `mogged-mesa/mesa-5a07217f.../` | per the lead agent's message |

Reviewer-side check: the `mogged-mesa/` contents were deliberately not read, to
avoid loading the directory during the build. The final tree and commit checksums
must be recorded when the lead agent sends the result.

---

## 4. What was copied from the reference

| File | To | Purpose |
|---|---|---|
| `kbase_kmod.c` | `src/panfrost/lib/kmod/` | kbase (JM) protocol implementation |
| `kbase_kmod.h` | `src/panfrost/lib/kmod/` | header |

The patched reference is in `research/gpu/mali-reverse/ref/` (`p001/p002/p021/p022`
— sources, `jm004/jm005/jm007/jm008` — fixes). The size of our own JM backend per
the report is 2 224 lines (`reports/mali-native-path.md:16`); an independent recount
has not been done yet (see `reports/audit-2026-12-08.md`, item 10).

---

## 5. Build edits

### 5.1 `meson.build`

A source inclusion line was added:

```
'kbase_kmod.c'
```

into the file list of the `src/panfrost/lib/kmod/` target. There is no other
description of the edit yet — the exact context (which target, which line) must be
recorded at the next message.

### 5.2 What else will be needed (per the reference analysis)

Per `ref/jm005.patch` and `ref/p001.patch`, the build relies on two memory
parameters that must be set in the backend code:

```c
/* EXEC_VA zone: in the reference it was { .va_pages = 0x100000 } */
struct kbase_ioctl_mem_exec_init exec_init = {
   .va_pages = (4ull << 30) / kbase_kmod_page_size(),
};

/* JIT: in the reference it was { .va_pages = 1ull << 25 } */
struct kbase_ioctl_mem_jit_init jit_init = {
   .va_pages  = (128ull << 30) / kbase_kmod_page_size(),
   .phys_pages = (128ull << 30) / kbase_kmod_page_size(),
};
```

Explanations from the patch:

- The EXEC_VA zone is only needed for `BASE_MEM_PROT_GPU_EX` allocations on
  64-bit clients (uapi `kb_mali_kbase_ioctl.h:340-341`). Its absence is **not
  fatal**: GPU_EX allocations fall back to `CUSTOM_VA`.
- JIT initialization is not fatal for device enumeration, but breaks the tiler
  heaps, so it's important to warn about its refusal.

These values are page counts, not bytes; an off-by-one in scale is typical here
(as it was on the first `MEM_EXEC_INIT` call with number 26 instead of 38).

---

## 6. kbase mechanics that must not be lost during the build

Below — what was obtained by reverse-engineering and what directly affects build
correctness. An error in any item gives a crash not at build time, but at runtime.

### 6.1 `MEM_ALLOC` returns a cookie, not an address

```
ioctl MEM_ALLOC -> cookie
mmap(fd, offset=cookie) -> CPU VA == GPU VA
```

Without `mmap` the client "passes" the protocol, but does not own the memory.

### 6.2 `MEM_EXEC_INIT` — number 38

```
encoding: 0x40088026 -> nr=38, type=0x80, size=8, dir=1
uapi:     kb_kbase_uapi.h:601, kb_mali_kbase_ioctl.h:347
the nr=26 error gives errno=25 (ENOTTY)
```

### 6.3 The result comes by reading, not by ioctl

```
JOB_SUBMIT -> poll(POLLIN) -> read(fd, &event_v2, 24)
event_code == 0x01 -> DONE
event_code &  0x40 -> ERROR
```

### 6.4 Structure sizes

```
base_jd_atom (the reference's JM wrapper) = 64 bytes
base_jd_atom_v2 (the kernel structure)   = 56 bytes
base_jd_event_v2                         = 24 bytes
```

64 and 56 must not be mixed: the kernel and the client must agree on one of them.

### 6.5 GPU identifier

The kernel reports in dmesg: `GPU identified as 0x2 arch 9.2.0 r0p1 status 0`. In
kbase encoding `gpu_id = (MAJOR<<24)|(MINOR<<16)|(STATUS<<8)|PRODUCT`, i.e.
`0x9020002`. Not to be confused with `0x9000002` — the number under which the DDK
itself is built (arch 9.0, MINOR=0), mentioned in the blob message
`reports/mali-native-path.md:314`.

The value `0x9202` that appeared in the documents does not fit this encoding and
is not used as a GPU identifier. Analysis — `10-REVERSE.md`, the GPU parameters
section and `reports/audit-2026-12-08.md`, item 12.6.

### 6.6 What is known about GPU work and what isn't

For the build setup it is important not to overestimate what was achieved.

Established by a run (`research/gpu/native/evidence/run-2026-12-08.log`): opening
`/dev/mali0`, the protocol version, GPU parameters, `SET_FLAGS`, `MEM_ALLOC` with a
working SAME_VA mapping, accepting `JOB_SUBMIT`, reading the event from the
descriptor.

Not established: execution of GPU commands (the atom left with `jc = 0`), linking
the event to the sent atom (the `udata` label did not return), freeing via the
`MEM_FREE` ioctl (the client only does `munmap`).

Consequence for the build: at this stage Mesa can be built and linked, but the
first execution of a real command will need a Valhall job chain, not only
`kbase_kmod` from the reference.

---

## 7. Configuration: passed

`meson setup` completed successfully. Command:

```
meson setup build-test \
  -Dvulkan-drivers=panfrost -Dgallium-drivers= -Dglx=disabled -Degl=disabled \
  -Dgles1=disabled -Dgles2=disabled -Dplatforms= -Dllvm=enabled \
  -Dvalgrind=disabled -Dbuildtype=release
```

Actual option values read from `build-test/meson-info/intro-buildoptions.json`:

```
buildtype        = 'release'
vulkan-drivers   = ['panfrost']
gallium-drivers  = []
glx              = 'disabled'
egl              = 'disabled'
gles1 / gles2    = 'disabled'
platforms        = []
llvm             = 'enabled'
valgrind         = 'disabled'
mesa-clc         = 'auto'
```

Tail of the configuration output:

```
llvm             : enabled
platforms        :
valgrind         : disabled
vulkan-drivers   : panfrost
Found ninja-1.13.2 at <local>/.venv-mesa/bin/ninja
```

**What builds and what doesn't.** Only the `panfrost` Vulkan driver (PanVK) is
enabled. Gallium, EGL, GLES1/GLES2 and platform windows are off: this is a pure
Vulkan build without GL. For MOGEN at this stage that is enough — the first
artifact will be a Vulkan library.

**The target architecture is the host, not the phone.**

```
$ cc --version | head -1
cc (Debian 14.2.0-19) 14.2.0
$ uname -m
x86_64
```

The default compiler is the system `cc` (gcc 14.2.0, x86_64 Debian); there is no
cross-compilation file in the `meson setup` command. So an **x86_64 binary for the
host** is built, not aarch64 for the Pixel 6 Pro. The directory is named
`build-test` — in essence it's a configuration/build probe, not a target artifact.
A separate configuration with `--cross-file` and `aarch64-linux-gnu-gcc` is needed
for the phone.

Separately noted: `meson-log.txt` declares `-DMESA_SYSTEM_HAS_KMS_DRM=1`, i.e. the
build expects a KMS/DRM platform. This doesn't hinder the x86 probe, but for MOGEN
with the kbase (non-DRM) path the behavior will have to be reconsidered.

---

## 7a. Dependencies and overcome obstacles

Eight obstacles in order. For each, what confirms the claim and what remains open.

### 1. glslangValidator not found

Per the claim it's only needed for `with_vulkan_overlay_layer`, `with_aco_tests`
and `with_bvh`; under the current configuration these parts are not built. Status:
**accepted**, only relevant for tooling build, not for `panfrost`.

### 2. libdrm not found — a custom `.pc` was created

`/tmp/pc/libdrm.pc` created, version 2.4.124, pointing at `libdrm-dev` unpacked
into `<local>/mesa-deps/sysroot`.

Confirmation: `meson-log.txt` shows the dependency was found exactly via pkg-config
with this file:

```
Called: `/usr/bin/pkg-config --cflags libdrm` -> 0
-I<local>/mesa-deps/sysroot/usr/include -I<local>/mesa-deps/sysroot/usr/include/libdrm
Run-time dependency libdrm found: YES 2.4.124
```

Status: **confirmed**. Note for the future: `/tmp/pc/libdrm.pc` has
`libdir=/usr/lib/aarch64-linux-gnu`, i.e. an `aarch64` path, although the libraries
are in `<local>/mesa-deps/sysroot/usr/lib/x86_64-linux-gnu/libdrm.so`. This doesn't break
the build now (meson takes the libraries from the sysroot by its own mechanism, not
from the `.pc` `libdir`), but on the cross-build transition the path must be
corrected, otherwise there's a risk of pulling the wrong architecture.

### 3. «Feature llvm cannot be enabled: CLC requires LLVM»

Per the claim, PanVK is listed in `with_driver_using_cl`, so it requires CLC, and
CLC requires LLVM, and this cannot be avoided.

Checked against the source `meson.build:1043-1051` — the claim is **verbatim
correct**:

```meson
with_driver_using_cl = [
  with_gallium_iris, with_gallium_crocus, with_intel_vk, with_intel_hasvk,
  with_gallium_asahi, with_asahi_vk, with_tools.contains('asahi'),
  with_gallium_panfrost, with_panfrost_vk,
  ...
].contains(true)
```

`with_panfrost_vk` is in the list. So LLVM is mandatory with
`vulkan-drivers=panfrost`. There really is no `mesa-clc=disabled` value: the actual
configuration value is `auto`, consistent with the story of failed `disabled`
attempts.

Status: **confirmed**.

### 4. LLVM 19 vs LLVMSPIRVLib 17

LLVM 19.1.7 and LLVMSPIRVLib 19.1.6 were taken, because Mesa requires LLVMSPIRVLib
at least the LLVM version.

Confirmation: `/tmp/pc/llvm.pc` contains `Version: 19.1.7`, the compile flags have
`-DMESA_LLVM_VERSION_STRING="19.1.7"`.

Status: **confirmed** (the LLVM version). The LLVMSPIRVLib version was not checked
separately — it does not stand out in the meson log.

### 5. SPIRV-Tools not found

The `spirv-tools 2025.1~rc1-1` package from Debian trixie was taken. The build
shows `-DHAVE_SPIRV_TOOLS`, i.e. the dependency is connected.

Status: **confirmed**.

### 6. «SPIRV-Tools doesn't contain PR 5534» — a false error

Per the claim, the method `spvtools::LinkerOptions::SetAllowPtrTypeMismatch` is
present in the header, and the check failed because `pkg-config` did not give
`Cflags` (in `SPIRV-Tools.pc` the `includedir` was not defined correctly). Fixed by
a custom `/tmp/pc/SPIRV-Tools.pc` with an explicit `includedir`.

The current `/tmp/pc/SPIRV-Tools.pc` really contains a correct includedir:

```
prefix=<local>/mesa-deps/sysroot/usr
includedir=${prefix}/include
Cflags: -I${includedir}
```

Status: **accepted as a progress story**, but the PR 5534 check itself was not
separately re-verified: without the original (broken) `.pc` and the failed-check
log, "it was broken" cannot be reproduced. The fact that the current `.pc` is
correct and the build proceeds is evident.

### 7. «clangBasic not found»

`libclang-19-dev` was taken (per the claim 305 MB unpacked); the `libclang-dev`
metapackage turned out too small (5828 bytes).

Status: **accepted**. The 305 MB and 5828 bytes were not re-verified.

### 8. Python: packaging, yaml, mako

Installed in the venv `~/.venv-mesa`. Important observation: do not mix `PYTHONPATH`
from the sysroot — it breaks mako; `PYTHONPATH` must stay empty.

Status: **accepted**. Consistent with the build launch command, which explicitly
sets `PYTHONPATH=`.

### Summary: what was confirmed independently

| Item | Confirmation |
|---|---|
| Configuration passed | `intro-buildoptions.json` contains the claimed values |
| `meson.build:1046` and CLC/LLVM | read in the source, matched |
| LLVM 19.1.7 | `llvm.pc` and `-DMESA_LLVM_VERSION_STRING` |
| libdrm 2.4.124 via a custom `.pc` | `meson-log.txt` |
| SPIRV-Tools connected | `-DHAVE_SPIRV_TOOLS` |
| The build starts, no errors at the time of writing | `/tmp/build.log`, step 447 and beyond |

---

## 7b. Build progress

```
nohup ninja -C build-test
```

Environment:

```
SYS=$HOME/mesa-deps/sysroot
PATH=$HOME/.venv-mesa/bin:$SYS/usr/bin:$PATH
PYTHONPATH=            (empty)
PKG_CONFIG_PATH=/tmp/pc
LD_LIBRARY_PATH=$SYS/usr/lib/llvm-19/lib:$SYS/usr/lib/x86_64-linux-gnu
```

**The build stopped with an error at step 448 of 1100.**

```
[448/1100] Compiling C++ object src/compiler/clc/liblibmesaclc.a.p/clc_helpers.cpp.o
ninja: build stopped: subcommand failed.
```

The stop reason is not CLC, but a `kbase_kmod.c` compile error (analysis below).
The progress claimed in the message ("202 of 1100, 0 errors") belongs to an earlier
moment; by the end of the run a FAILED appeared and the build stopped.

### An open error found during verification

`/tmp/build.log` already has an **extraneous** FAILED line that must be analyzed.
It did not stop the build (ninja continued), but it is a real problem:

```
FAILED: [code=1] src/panfrost/lib/kmod/libpankmod_lib.a.p/kbase_kmod.c.o
../src/panfrost/lib/kmod/kbase_kmod.c:53:10: fatal error:
    drm-uapi/mali_kbase_ioctl.h: No such file or directory
   53 | #include "drm-uapi/mali_kbase_ioctl.h"
```

Causes and consequences:

- The header `drm-uapi/mali_kbase_ioctl.h` is **in neither the Mesa tree nor the
  sysroot**:

```
$ find . -name "mali_kbase_ioctl.h"
(empty)
$ ls include/drm-uapi/ | grep -i mali
(empty)
```

- So the `kbase_kmod.c` from the reference itself **does not compile** in the
  current tree. The object file `kbase_kmod.c.o` is not created.
- The build **stopped exactly because of it**: `ninja: build stopped: subcommand
  failed` at step 448 (`/tmp/build.log`).
- In `build.ninja` the target `libpankmod_lib.a` includes `kbase_kmod.c.o`, so
  without this header the build won't finish at all, rather than "finish without
  kbase". There is no artifact entirely.
- The lead agent's message "202 of 1100 steps, 0 errors" belongs to an earlier
  moment; at step 448 the build stopped.

What to do: put `mali_kbase_ioctl.h` into `include/drm-uapi/` (versions exist in
`research/gpu/mali-reverse/ref/kb_mali_kbase_ioctl.h` and `kb_kbase_uapi.h`) and
rebuild the target, then make sure `libpankmod_lib.a` contains `kbase_kmod.c.o`.

---

## 7d. The driver built (9 December 2026)

### Two errors that nearly nullified the work

**kbase was not enabled.** Mesa's `panfrost-kmds` option defaults to
`['panfrost', 'panthor']` — these are mainline kernels, the vendor `kbase` is not
there. Sign: in the built library there are six `kbase` strings, all service ones,
and no `/dev/mali*` strings at all. Such a driver would not find the GPU under any
conditions. Fix: `-Dpanfrost-kmds=kbase`.

**glibc 2.38 vs 2.36.** The first build required `GLIBC_2.38` via `__isoc23_sscanf`,
`__isoc23_strtoll` and four more symbols. Cause: the headers were taken from the
Debian 13 (trixie) sysroot against glibc 2.41 — the version tags are put in the
headers, so a cross-release transfer gives false requirements. Solution: one clean
Debian 12 sysroot, built in one pass via `apt-get download` for `arch=arm64`.

### Artifact

Verified by the file on disk:

```
file            dist/gpu/libvulkan_panfrost.so
size            18 435 352 bytes
md5             65ae1f8ef0611c780e53a9553ac61bde
max GLIBC       GLIBC_2.34 (objdump -T, the highest tag)
__isoc23 symbols  0
kbase strings   108
/dev/mali        present (/dev/mali%d)
```

The session report named 18 595 936 bytes and md5 `9b8228f2...` — the file was
rebuilt since then (mtime later than the report). The actual values are in the
table above.

The required glibc version is below the target 2.36, so the ABI is compatible with
the phone.

### Verification

Under qemu: `dlopen OK`, ICD v5, `vkCreateInstance -> 0`, `physical devices: 0` —
expected, under qemu there is no `/dev/mali*`. The driver did **not run** on the
device: the phone was discharging.

### What remains

| Task | State |
|---|---|
| Run on the phone | not done, needs charge |
| `PROD_ID(9,2,2)=0x090202` into Mesa's model table | **done** 9 December: the entry added to `pan_model.c`, the GPU recognized (`gpu_id=0x92020010`), see `09-GPU.md` §8.3 |
| The `[JOB_TYPE_JUMP_TERMINATOR, 0]` chain for P6 | not started |

---

## 7e. Gallium (OpenGL) build with kbase (9 December 2026)

The Vulkan path (`panvk`) for arch 9 in Mesa `5a07217f` is incomplete, so Gallium
was built. Details, patches, and the honest status — `09-GPU.md` §8.5.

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

[FACT] Without `-Dllvm=disabled` an x86_64 `libLLVM` gets linked and the ARM build
crashes.

### Artifacts

Re-measured on disk 9 December 2026:

| File | Size | Max glibc |
|---|---|---|
| `dist/gpu/gl/libEGL.so.1` | 317 312 b | GLIBC_2.34 |
| `dist/gpu/gl/libGLESv2.so.2` | 68 576 b | — |
| `dist/gpu/gl/libgallium-26.3.0-devel.so` | 24 234 576 b | GLIBC_2.36 |
| `dist/gpu/gl/libgbm.so.1` | 198 880 b | GLIBC_2.36 |

The phone's glibc is 2.36. The requirements do not exceed the target.

### Status

The context creates, no drawing: the job completion event does not arrive. The
wording for reports — "the context works, drawing does not". Analysis — `09-GPU.md`
§8.5.

[FACT] The runs are confirmed by the logs in `dist/gpu/gl/logs/` and
`research/gpu/native/logs/` (md5 identical):

```
eglfinal.log       13eaac1a3cdefe2bfe2ec9b57271c1d7
eglq4-context.log  60678ef0dd30c29c99c381b0b5039183
gl_smoke.log       d57ff07be1ebaf404cda061836652f61
README.md          6802cc3d475bb5a32caff73dcc7c0c75
```

`eglfinal.log` confirms the context creation and the `GL_RENDERER`/`GL_VERSION`
strings. `gl_smoke.log` confirms the opposite — drawing does not pass:
`no completion event for atom 1 after 5000 ms`, then `Segmentation fault`.

---

## 7f. Building Mesa on the device itself (2026-12-10)

**Section revision: 10 December 2026, 15:30.** The build was brought to working
state **on the phone** for the first time (native `gcc 12`, aarch64), without
cross-compilation and without flashing. Sources: `reports/2026-12-10-lead-T03-device-build.md`,
`-position-ok.md`, `-build-trap.md`, `-fragdraw.md`; the current task state —
`09-GPU.md` §8.6.

The tree on the device: sources `/tmp/mesa-src` (395 MB), configuration
`/tmp/mesabuild` (464 MB, formerly `build-gl2`; paths rewritten to `/tmp/mesa-src`
and `/tmp/mesabuild`).

### 7f.1. Packages that were installed

```
gcc  meson  ninja  libdrm-dev  libzstd-dev  libexpat1-dev
```

[FACT] `libzstd-dev` and `libexpat1-dev` are needed by the **linker**, not the
compiler: without them `-lzstd` and `libexpat.a` are not found. Without
`libdrm-dev` the panfrost layer doesn't build (the `libdrm` headers).

### 7f.2. How the compile command was obtained from `build.ninja`

The ready command is taken from `build.ninja` (the rule for `pan_jm.c.o`) and run
by the native `gcc`; `--target`/`--sysroot`/clang paths are not needed. Working
form:

```sh
cd /tmp/mesabuild && gcc -I/usr/include/libdrm -I/tmp/mesabuild/src \
  -I/tmp/mesa-src/src -I/tmp/mesa-src/include \
  <ARGS from ninja, without clang flags> \
  -c -o .../pan_jm.c.o /tmp/mesa-src/src/gallium/drivers/panfrost/pan_jm.c
```

`PAN_ARCH=9` is already present in the ARGS from `build.ninja`.

**What is dropped from ARGS** (clang-specific):

- `--target=…` and `--sysroot=…`;
- `-Qunused-arguments`;
- `-B…clang` (the path to clang binaries);
- `-Werror=…` and clang-warning leftovers (`-W*-declaration`, `-W*-prototypes`,
  etc.) — after removing `-Werror=` they remain as **separate tokens**, so
  individual `sed`s are needed, not a single removal.

[FACT] Compiling one `pan_jm.c` object — **~3 s**.

### 7f.3. What is needed for linking

1. **The real `dri_target.c.o` from the host build** — in it `kmsro_driver_descriptor`
   is defined. Custom stubs `kmsro_driver_descriptor`, `zink_driver_descriptor`,
   `sw_screen_create_vk`, `noop_screen_create` (`/tmp/mesabuild/stub_kmsro.o`) —
   a workaround, but with the real object the linking works.
2. **Remove `pipe_loader_drm.c.o`** — it's a duplicate of `sw_helper`.
3. **`g++` instead of `gcc`** at the linking step — for the pipe-loader's C++
   symbols.
4. **`libzstd-dev`, `libexpat1-dev`** — otherwise `-lzstd` and `libexpat.a` are
   not found.
5. the symlink scripts `dri.sym`, `dri.dyn` (in the host `build-gl2` tree and
   `src/gallium/targets/`).

Linking by `LINK_ARGS` from `build.ninja` (the `/tmp/cc_link3.sh` script) — **~100
s**. Then:

```
strip --strip-debug libgallium-26.3.0-devel.so   # 20.9 MB in the -device-build report
```

and the substitution in `/root/gl` (having saved the working one first — the rule
in `12-BACKUPS.md`).

### 7f.4. Trap: the thin archive `libpanfrost-v9.a`

[FACT] In the migrated configuration `/tmp/mesabuild`, the file `libpanfrost-v9.a`
is a **thin archive**: **2286 bytes**, no content, only references to objects.

An easy-to-repeat error: editing the archive via `ar rcs` with one new object.
Then:

- `ar rcs` **turns the thin archive into a normal one** and puts only the passed
  object into it (the other 7 are not in it);
- `ninja` regenerates the thin archive on the next build;
- as a result the built `pan_jm.c.o` contains the fixes (e.g. `MOGEN FRAGSIMPLE`/
  `DRAWDRAW3`), while `libgallium` gets the **old** `jm_emit_fragment_job`.

[FACT] Check: `strings libpanfrost-v9.a.p/pan_jm.c.o | grep FRAGSIMPLE` = 1, but in
the `gl_smoke` log there is neither `FRAGSIMPLE` nor `DRAWDRAW3`, while `POSMAP`
(the emitter from the same function) is there. So the built library has different
code — the fixes did not make it into the binary.

**Working workaround** (verified):

```sh
rm -f libpanfrost-v9.a
ar rcs libpanfrost-v9.a libpanfrost-v9.a.p/*.o      # 8 objects, the archive becomes normal
sh /tmp/cc_link3.sh                                  # linking ~100 s
strip --strip-debug .../libgallium-26.3.0-devel.so
```

[FACT] `ninja` does not work in this tree at all: the `build.ninja` regeneration
(`meson --internal regenerate`) crashes on wrong paths, and after disabling
regeneration the build hits `<local>/mesa-tools/mesa_clc` — a host tool path. So on the
device individual objects are compiled by hand, not `ninja -C`.

### 7f.5. Status and limitations

- The build tools work: the on-device library with `POSMAP` was run — `gl_smoke`
  spun up, P9 135/65536, `0x58` as in the working build.
- The first linking variant (without `-g`, without the real `dri_target.c.o`)
  crashed with `Segmentation fault` right at `pan_disk_cache_init`
  (`assert(build_id note)`) — this is a tools/ABI incompatibility, not our patched
  code.
- A "full rebuild via `ninja`" is unavailable on the device (see above); individual
  objects are compiled.
- [CONTRADICTION] Size after `strip`: 20.9 MB (`-device-build.md`) vs 26.2 MB
  (`-position-ok.md`). Requires an `ls -l`/md5 check on the device.
- For a long build, stop the stack: with `phoc`+`mogen-blit` the drain is
  −0.32…−0.38 A, without them −0.05…−0.07 A (`09-GPU.md` §8.6).

---

## 7c. What we are waiting for

| Expectation | Why it matters |
|---|---|
| Fix the `mali_kbase_ioctl.h` error | **blocker**: the build stopped at 448/1100 |
| Build the target `libvulkan_panfrost.so` | the first built artifact |
| aarch64 cross-configuration | the current build is x86_64 for the host |
| Valhall job chain format | without it there is no drawing even with built Mesa |

---

## 8. Journal

### 08.12.2026, evening: configuration passed

- `meson setup build-test` passed, options recorded in section 7.
- 8 obstacles overcome (section 7a).
- `ninja -C build-test` reached 448 of 1100 and **stopped**: `drm-uapi/mali_kbase_ioctl.h`
  not found, see 7b.
- No binary artifact.
- Target architecture — x86_64 host, not the phone.

### 08.12.2026, early revision

- Mesa 26.3-devel unpacked, commit `5a07217f`.
- `kbase_kmod.c` and `kbase_kmod.h` copied into `src/panfrost/lib/kmod/`.
- The `'kbase_kmod.c'` line added to `meson.build`.
- The build was not started, no binary.

---

## 9. Known risks

1. **BLOCKER: `kbase_kmod.c` does not compile.** The header
   `drm-uapi/mali_kbase_ioctl.h` is absent from the tree and the sysroot, the build
   stopped at 448/1100. No artifact. Section 7b.
2. **Not what the phone needs is built.** The current configuration gives an
   x86_64 binary for the host; a cross-configuration is needed for the Pixel 6 Pro.
3. **No first pixel.** GPU control from our own code is verified up to `JOB_SUBMIT`,
   but job execution is not proven (see `10-REVERSE.md`, the "What is not confirmed"
   section). The Valhall job chain format is not closed.
4. **The GPUPROPS numbers are not confirmed by a dump.** Follow dmesg (`PRODUCT 0x2`,
   arch 9.2.0 r0p1), not the table from document 10.
5. **The documentation copies diverged.** `01-MANIFEST.md`, `05-APPROACHES.md`,
   `06-PID1-PATH.md`, `07-BREAKTHROUGH.md` and `08-CONSOLE.md` in `FOR_GIT` and
   `MOGEN-TRUE` differed. Decision: `MOGEN-TRUE` is primary. See
   `reports/audit-2026-12-08.md`, item 8.1.

---

## 10. Related documents

| File | Contents |
|---|---|
| `09-GPU.md` | GPU state: what's up, how `gpu-init` works, driver choice |
| `10-REVERSE.md` | `libGLES_mali.so` reverse: protocol, Android boundaries, native path |
| `reports/mali-native-path.md` | what to write over the reference, the JM backend size |
| `reports/2026-12-10-lead-T03-device-build.md` | 10 December: building Mesa on the phone — packages, clang flags, linking |
| `reports/2026-12-10-lead-T03-build-trap.md` | 10 December: the thin `libpanfrost-v9.a` archive and the working workaround |
| `reports/mali-gles-deep-reverse.md` | the ioctl protocol, classification of external calls |
| `reports/mali-gles-reverse.md` | the 488-symbol map, wrapper variants |
| `reports/audit-2026-12-08.md` | review of GPU claims, recount of numbers |
| `research/gpu/native/kbase_native_probe.c` | our own glibc client |
| `research/gpu/native/kbase_gpuprops_dump.c` | GPU parameter dumper |
| `research/gpu/mali-reverse/ref/` | reference: patches and `kbase_kmod` sources |

---

*The document was created 8 December 2026.*

*10 December 2026, 15:30: section 7f "Building Mesa on the device itself" added
(packages, the command from `build.ninja`, clang flags to drop, linking
requirements, the thin-archive trap and workaround, timings). The previous text was
not removed.*

*State as of 8 December 2026: the Mesa configuration passed, the **build stopped
at step 448 of 1100**. The cause — the `drm-uapi/mali_kbase_ioctl.h` header is
missing, which prevents `kbase_kmod.c` and the `libpankmod_lib.a` target from
compiling. No artifact. Details — section 7b. Also, the current configuration
builds x86_64 for the host, not aarch64 for the phone (section 7).*

*Sources: `meson setup` output and `intro-buildoptions.json`, `meson-log.txt`,
`/tmp/build.log`, `research/gpu/mali-reverse/ref/`, the uapi headers
`common/include/uapi/gpu/arm/midgard/`, the device dmesg.*

> **[RESOLVED 2026-12-10 15:35, verified on the device]** Size after `strip`: the
> working library — **26 172 048 bytes (≈26.2 MB)**, md5
> `9226f42463a607ce91d6ddc319e3ddbc` (all four `.bak`s identical). **20.9 MB
> (20 929 704)** — this is the first build variant (md5 `c3ae539b`, crashed with
> `Segmentation fault`), not part of the working chain.

> [FACT 2026-12-10, captured by the lead] Clarification: the 15:30 build —
> `/root/gl/libgallium-26.3.0-devel.so` = **26 206 720 B**, already with the
> ShaderEnv fix; the backups = 26 172 048 B (md5 `9226f424…`). The cause of `0x58`
> — wrong ShaderEnv offsets in `pan_jm.c` (+64/+80/+96/+112 instead of v9:
> `resources` @+32, `shader` @+40, `tls` @+48, `fau` @+56 at 64 B); after the fix
> `0x58` on the vertex/tiler disappeared, `0x04 TERMINATED` remains on the fragment
> job (`09-GPU.md` §8.6). Details, measurements and the next step —
> `reports/2026-12-10-lead-T03-shaderenv-offsets.md`: the current working md5
> `ab56350fb44037f339966782a203a446` (26 206 720 B), P9 = 190/65536; the fs/vs
> descriptors valid, `LOCAL_STORAGE` with `tls_size=0`, the `Draw` in the tail of
> the fragment job the GPU does not take, `MOGEN_NO_FRAGJOB=1` removes the fault and
> renders; check `TILER_JOB.DRAW` and `FULLSCREEN_JOB.DCD`.
