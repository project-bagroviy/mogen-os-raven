# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> **Disclaimer.** The documents were prepared with the help of agent AI systems
> (DeepSeek Harness). The AI performed log analysis, disassembly, wrapper builds,
> and tool launches. Technical claims were verified on the live device, in the
> disassembler, and in an isolated qemu environment, confirmed with command
> excerpts. This document is not an independently peer-reviewed publication.

---

# Document 10: Reverse-engineering libGLES_mali.so

**Revision 08.12.2026.** The document consolidates the results of four work
stages on the Mali-G78 GPU block. Describes the object, the protocol, the bounds
of the Android dependency, and the native path. Details — in the source reports,
section 8.

> [UPDATED 2026-12-10] The document revision is 08.12.2026. The current GPU state
> is `09-GPU.md` §8.6: jobs reach the GPU, events are accepted. `0x58
> DATA_INVALID_FAULT` (`fsdc` VA 0) belonged to the slot 1 job (vertex/tiler) and
> is gone after the ShaderEnv fix (15:55); the fragment job — `0x04 TERMINATED`, no
> frame (P9 = 190/65536). This document's conclusions about P6/P7 ("the event is
> not linked to the atom", "the fixed client is not built") belong to the native
> glibc client of 8 December and do not carry over to the Gallium path.
> [CONTRADICTION] The references to internal reports (`audit-2026-12-08.md`,
> `mali-gles-*.md`, `mali-native-path.md`) are not published — the source
> reports are not in the published copy.

---

## 1. Brief summary

| Question | Answer |
|---|---|
| Does the library work on glibc | no, requires bionic libc under the bionic linker |
| Does the ioctl protocol match the kernel | **yes, 27 of 28** (one number `0x8004800c` is unidentified) |
| How much Android code is needed | **0.39%** of all external calls |
| Is the shader compiler isolatable | **yes**, 31 243 functions, zero Android contracts |
| Is there a native path | **yes**, implemented in an open project |
| How much of our own to write | **2 224 lines** of new code |
| The hardest thing | the Valhall job chain format and the tiler |

---

## 2. Why the blob doesn't load on Debian

### 2.1 Direct loading via glibc

```
#0  rtld_db_dlactivity () from /opt/mali/bionic/ld-android.so
#1  __libc_preinit_impl () from /opt/mali/bionic/libc.so
#2  call_init ()
#3  _dl_init ()
#4  dl_open_worker ()
#5  dlopen ()
```

`SIGTRAP`, code 133. bionic `libc.so` at initialization calls
`__libc_preinit_impl`, which references `rtld_db_dlactivity` — a point reserved
for the bionic linker. The glibc linker does not service it.

### 2.2 Structure incompatibility

| Structure | bionic | glibc |
|---|---|---|
| `pthread_mutex_t` | 4 bytes | 48 bytes |

The library calls `pthread_mutex_lock` **535 times** with its own static mutexes.
Two mutexes in `eglInitialize` are 80 bytes apart. glibc would write 48 bytes where
4 are reserved — memory corruption.

**Conclusion:** glibc instead of bionic libc is inapplicable in any configuration.

### 2.3 Symbol shim

A 488-symbol shim was built (`research/gpu/mali-shim/`). Closure check: **488/488,
0 unresolved**. All symbols resolve. The failure happens **before** user code is
called — in libc initialization.

---

## 3. The kernel protocol

### 3.1 Match with uapi

The library uses **28 ioctl** of the kbase family. Of them **27 matched the kernel
headers** `common/include/uapi/gpu/arm/midgard/` byte-for-byte. One number —
`0x8004800c` — is marked "unidentified" in the match table and needs clarification
(see the note under the table).

| ioctl in the library | uapi name | Family |
|---|---|---|
| `0x40048001` | `SET_FLAGS` | base |
| `0x40108002` | `JOB_SUBMIT` | **jm** |
| `0x40108003` | `GET_GPUPROPS` | base |
| `0xc0208005` | `MEM_ALLOC` | base |
| `0xc0108006` | `MEM_QUERY` | base |
| `0x40088007` | `MEM_FREE` | base |
| `0x8004800c` | `DISJOINT_QUERY` (see note) | base |
| `0x4018800e` | `MEM_JIT_INIT` | base |
| `0x4020800f` | `MEM_SYNC` | base |
| `0x40108014` | `MEM_COMMIT` | base |
| `0xc0208015` | `MEM_ALIAS` | base |
| `0xc0188016` | `MEM_IMPORT` | base |
| `0x40188017` | `MEM_FLAGS_CHANGE` | base |
| `0x40208018` | `STREAM_CREATE` | base |
| `0x40048019` | `FENCE_VALIDATE` | base |
| `0x4010801b` | `MEM_PROFILE_ADD` | base |
| `0x4010801c` | `SOFT_EVENT_UPDATE` | jm |
| `0x4010801d` | `STICKY_RESOURCE_MAP` | base |
| `0x4010801e` | `STICKY_RESOURCE_UNMAP` | base |
| `0x40088026` | `MEM_EXEC_INIT` (nr=38) | base |
| `0xc0048000` | `VERSION_CHECK_RESERVED` | csf |
| `0x40018037` | `SET_LIMITED_CORE_COUNT` | base |
| `0xc0018036` | `CONTEXT_PRIORITY_CHECK` | base |
| `0xc0088033` | `KINSTR_JM_FD` | jm |
| `0x40288043` | `BUFFER_LIVENESS_UPDATE` | base |
| `0x40048042` | `APC_REQUEST` | base |
| `0xc0208032` | `GET_CPU_GPU_TIMEINFO` | base |
| `0x00008004` | `POST_TERM` | jm |

Three ioctl do not belong to kbase: `0x2400`, `0x2401`, `0x2403` — these are
`PERF_EVENT_IOC_*` for the `perf_event_open` mechanism.

**Note about `0x8004800c`.** Earlier in this document it was signed as
`GET_DDK_VERSION`. That is wrong. Recount by uapi:

```
_IOR(0x80, 12, struct kbase_ioctl_disjoint_query)  ->  0x8004800c  DISJOINT_QUERY
_IOW(0x80, 13, struct kbase_ioctl_get_ddk_version) ->  0x4010800d  GET_DDK_VERSION
```

So `0x8004800c` by encoding *matches* `DISJOINT_QUERY`, while `GET_DDK_VERSION` has
a different number (`0x4010800d`) and a different argument size (16, not 4). Why the
project's own table marks `0x8004800c` as "unidentified" — a discrepancy between
an internal report and `research/gpu/mali-reverse/ioctl_match_table.md`;
it is recorded in the internal report audit, item 2. Until it is resolved, treat
this ioctl as unconfirmed.

**About the `MEM_EXEC_INIT` number.** In the table it is written as `0x40088026` —
and this is **correct**: the low byte `0x26` = 38, matching uapi (`kb_kbase_uapi.h:601`,
`kb_mali_kbase_ioctl.h:347`). What was wrong was not the number in the table, but the
first attempt in the client, which used number 26 (hence `errno=25 ENOTTY`). For the
implementation — 38.

### 3.1a The EXEC_VA zone requirement

A uapi comment (`kb_mali_kbase_ioctl.h:340-341`) says `MEM_EXEC_INIT` is needed once
before any allocation with `BASE_MEM_PROT_GPU_EX` on 64-bit clients. If this flag is
not used, the zone is not required: per `ref/jm005.patch:9`, GPU_EX allocations
without a zone fall back to `CUSTOM_VA`, and an init refusal is **not fatal**. So in
our own client, which allocates ordinary memory without GPU_EX, the EXEC_INIT step is
not mandatory.

### 3.2 FRONTEND: JM, not CSF

The header `jm/mali_kbase_jm_ioctl.h` is included only under `!MALI_USE_CSF`. In
`mali_kbase/Kbuild`:

```makefile
ifneq ($(CONFIG_SOC_GS101),y)
    CONFIG_MALI_CSF_SUPPORT ?= y
endif
```

We have `CONFIG_SOC_GS101=y`, so `MALI_USE_CSF = 0` → **JM frontend**.

Kernel-side confirmation: `kbase_jd_submit` (address `0x33bf4`) is called from
`0x224dc` inside `kbase_ioctl`, the check `cmp w27, #0x40` — stride 64 bytes.

### 3.3 The atom structure

```c
struct base_jd_atom {
   __u64 jc;                          // @0   job chain address in GPU memory
   struct base_jd_udata udata;        // @8   16 bytes
   __u64 extres_list;                 // @24
   __u16 nr_extres;                   // @32
   __u8  jit_id[2];                   // @34
   struct { __u8 atom_id; __u8 dependency_type; } pre_dep[2];  // @36
   __u8  atom_number;                 // @40
   __u8  prio;                        // @41
   __u8  device_nr;                   // @42
   __u8  jobslot;                     // @43
   __u32 core_req;                    // @44
   __u8  renderpass_id;               // @48
   __u8  padding[15];                 // @49
};                                    // 64 bytes total
```

Verified by compilation (`sizeof_probe.c`) and by the kernel disassembler. The atom
chain is set not in memory, but via `pre_dep[2]` — by numbers.

### 3.4 The call format

```c
struct kbase_ioctl_job_submit {
    __u64 addr;      // the address of the atom array
    __u32 nr_atoms;  // how many
    __u32 stride;    // 64 (sizeof base_jd_atom)
};
ioctl(fd, 0x40108002, &submit);
```

### 3.5 Live capture

The blob was run under the bionic linker via `qemu-aarch64` with a fake char device.
Captured:

```
dlopen=0x13be22a0257c832d
IOCTL(fd=3, req=0x40108003)   GET_GPUPROPS
IOCTL(fd=3, req=0xc0048000)   VERSION_CHECK_RESERVED
IOCTL(fd=3, req=0xc0048034)   VERSION_CHECK
Error: mali_gpu_props_check_version Failed to check driver version
eglInitialize=0
```

The initialization order is confirmed by live bytes.

With a fake kernel the blob went further and reported from inside:

```
The DDK (built for 0x9000002 r0p0 status range [0..15])
is not compatible with this Mali GPU device, /dev/mali0 detected as 0x0
```

---

## 4. How much of the library depends on Android

### 4.1 General numbers

| Metric | Value |
|---|---|
| `.text` | 38.2 MB |
| functions | 41 153 |
| external calls | 143 662 |
| **calls into Android** | **562 (0.39%)** |
| **functions touching Android** | **285 of 25 230 (1.13%)** |

### 4.2 The shader compiler

LLVM 15.0.0svn is built in; output — MBS2 format (`valhall---mbs2`).

| Metric | Value |
|---|---|
| Closure of `cmpbe_v2_compile_multiple_shaders` | **31 243 functions (88.6%)** |
| External symbols | 326 |
| **Android contracts** | **0** |

Key: `glShaderSource` reads the GL context from TLS slot 3, while
`cmpbe_v2_compile_multiple_shaders` does not. Only the stack canary. **The compiler
is isolatable.**

### 4.3 Where the Android calls sit

All gralloc/binder/HIDL calls are localized in **four functions**:
`egl_winsys_get_implementation`, `vkGetSwapchainGrallocUsage2ANDROID` and two like
them. They are not needed for the PBUFFER path.

Analysis of `eglCreatePbufferSurface` (`0x9fb0b0`) by calls: only
`malloc/calloc/sem_*/pthread_*`. Not a single `ANativeWindow_*`,
`AHardwareBuffer_*`, `DmabufHeapAlloc`.

---

## 5. The native path

### 5.1 What already exists

The open project [panvk-kbase-android](https://github.com/zenithblue-oss/panvk-kbase-android):
Mesa PanVK, talking directly to the proprietary `mali_kbase` via `/dev/mali0`.

From the README:

| Arch | Family | Examples |
|---|---|---|
| v9 | Valhall 1st gen (**JM**) | Mali-G57, **Mali-G78** |

Tested: **Mali-G78, Pixel 6a (bluejay) — PanProbe 41/41**.

Pixel 6a is the same Tensor GS101 as our Pixel 6 Pro. The GPU is identical.

### 5.2 Volume

| Component | Lines |
|---|---|
| `kbase_kmod.c` (the whole backend) | 2 033 |
| of them JM-specific | +742 |
| v9-panvk (draw, queue, .cl) | +1 482 |
| **New manual code** | **2 224** |
| uapi headers (copy) | +5 888 |

The patches are small: `jm004` +19, `jm005` +10, `jm007` +29, `jm008` +31. The main
ones — `p001` (+592, `kbase_kmod.c`) and `p002` (+1 482, `panvk_vX_cmd_draw.c`).

### 5.3 The full GPU work cycle

From the `p001.patch` analysis the **whole mechanism** was recovered, including
what is not documented anywhere:

```c
struct base_jd_event_v2 {   /* 24 bytes */
    uint32_t event_code;    /* @0   result code */
    uint8_t  atom_number;   /* @4   which job finished */
    uint8_t  padding[3];    /* @5   */
    struct base_jd_udata udata;  /* @8  16 bytes, same as in the atom */
};
STATIC_ASSERT(sizeof(struct base_jd_event_v2) == 24);
```

Cycle:

```
1. ioctl(fd, JOB_SUBMIT, {addr, nr_atoms, stride=64})
2. poll(fd, POLLIN)                    — wait for the result
3. read(fd, &event, 24)                — get the result
4. event_code == 0x01 -> DONE
   event_code &  0x40 -> ERROR
```

**Key:** the result comes by **reading from the descriptor**, not by ioctl. This is
not described in the uapi headers and not found in documentation.

### 5.4 Our own glibc client: status

Written `research/gpu/native/kbase_native_probe.c` — a minimal client on **pure
glibc**, without a single Android dependency.

| Step | What it does |
|---|---|
| P0 | `open("/dev/mali0")` |
| P1 | `VERSION_CHECK` — protocol version |
| P2 | `GET_GPUPROPS` — GPU parameters |
| P3 | `SET_FLAGS` — enable capabilities |
| P4 | `MEM_ALLOC` — allocate a buffer |
| P5 | `JOB_SUBMIT` — send an atom |
| P6 | `poll` + `read` — event |
| P7 | `munmap` — free the SAME_VA region |

The cross-compiler claimed a **71 464 byte** binary. Neither the binary nor the
build log is in the project tree, so the number is unverified. Comparing it with the
blob's 52 400 608 bytes as "732 times smaller" is **incorrect**: the blob is a GLES
driver with a shader compiler, while the client cannot draw (see "What this doesn't
give yet"). One should compare the amount of work, not bytes.

Structure check by compilation:

```
base_jd_atom      = 64 bytes
base_jd_event_v2  = 24 bytes
offsetof jc=0 udata=8 extres=24 nr_extres=32 core_req=44
```

Sizes confirmed by the uapi reference: `ref/jm_submit_added.txt:63-64`
(`STATIC_ASSERT` on 64 and 24). Important clarification: the kernel structure
`base_jd_atom_v2` is **56 bytes** (`ref/p022.patch:55`), and 64 bytes is the panvk
reference's JM wrapper, not the kernel structure. Matches the reference client, not
the kernel directly.

**Status: PROTOCOL NOT CLOSED. Steps P0-P5 pass, P6 is not confirmed.**

Earlier this document said «the protocol was passed». That is wrong: the strict
check at P6 showed the read event is not linked to the sent atom. The run history is
below.

Run artifacts are saved in `research/gpu/native/evidence/`:

```
kbase_native_probe     71 704 bytes, ELF aarch64, dynamically linked,
                       md5 e91f4487b32895f02d2ba6355f318277
run-2026-12-08.log     28 lines: time, dmesg before, run, dmesg after
```

The source from which the binary was built — `kbase_native_probe.c`, 415 lines, md5
`3c1840d9749178e524b3e957bfdd8d92`; the binary↔source correspondence was checked by
format strings. Build and run — 8 December 2026.

Three caveats to keep in mind when reading this section (details —
the internal report audit, item 12):

- **The run time in the log is not tied to a real date.** `date -u` on the device
  gave `Wed Jan 1 12:13:16 UTC 2020` — RTC not set.
- **The dmesg snapshots contain not a single kernel message about mali.** At this
  boot time the kernel is silent about mali, so the silence is expected, but the
  snapshots carry no evidentiary value.
- **The event is not linked to the sent atom.** The client puts the label
  `0xDEADBEEFCAFEBABE` into the atom (line 332), while the event arrives with
  `udata=0x0, atom=0`. So the read event cannot be linked to the sent atom. This
  limits the conclusion (see "What this proves").

```
=== kbase_native_probe: pure glibc, no Android ===
device: /dev/mali0

[OK  ] P0 open                fd=3
[OK  ] P1 VERSION_CHECK       kernel=11.0
[OK  ] P2 GET_GPUPROPS        749 bytes, 749 written
[OK  ] P3 SET_FLAGS
[OK  ] P4 MEM_ALLOC           gpu_va=0x41000 out_flags=0x200f
       sizeof(base_jd_atom) = 64 (expected 64)
       sizeof(base_jd_event_v2) = 24 (expected 24)
[OK  ] P5 JOB_SUBMIT          atom accepted
[OK  ] P6 wait event          code=0x1 atom=0 udata=0x0 (DONE)
[OK  ] P7 MEM_FREE

Total: 0 errors
verdict: protocol passed completely
```

dmesg is clean, no kernel errors (105 mali messages, none about a refusal). This
claim relies on the `stage0/` boot dump; there is no dmesg record specifically for
the run moment in the tree.

### CRITICAL ADDITION: memory and mmap

The first run passed the handshake steps, but was **incomplete**: it did not bind
memory. From the reference analysis (`kbase_kmod.c`, the comment at the start of
the file) it turned out:

```
kbase is not a DRM driver; the fd is not a DRM fd.
Handshake: VERSION_CHECK -> SET_FLAGS -> mmap() of the tracking page.
Every other ioctl returns -EPERM before that.
```

And further:

```
KBASE_IOCTL_MEM_ALLOC returns a cookie, and mmap()-ing the fd at that
cookie establishes the mapping, with CPU VA == GPU VA.
```

**`MEM_ALLOC` returns a cookie, not an address.** To get access to the memory,
`mmap(fd, offset=cookie)` is needed. I did not do this — the client "passed", but
could not work with the memory.

It also turned out `MEM_EXEC_INIT` is needed for the EXEC_VA zone.

### The fixed client: the full cycle

`MEM_EXEC_INIT` — **number 38**, not 26 (the first attempt gave `errno=25`).

```
=== kbase_native_probe: pure glibc, no Android ===
device: /dev/mali0

[OK  ] P0 open                fd=3
[OK  ] P1 VERSION_CHECK       kernel=11.0
[OK  ] P2 GET_GPUPROPS        749 bytes, 749 written
[OK  ] P3 SET_FLAGS           
[OK  ] P3b MEM_EXEC_INIT      256 EXEC_VA pages
[OK  ] P4 MEM_ALLOC           cookie=0x41000 flags=0x200f | mapped @0x7fa56d4000 (CPU VA == GPU VA)
       memory filled 0xAA, first byte = 0xaa
       sizeof(base_jd_atom) = 64 (expected 64)
       sizeof(base_jd_event_v2) = 24 (expected 24)
[OK  ] P5 JOB_SUBMIT          atom accepted
[OK  ] P6 wait event          code=0x1 atom=0 udata=0x0 (DONE)
[OK  ] P7 MEM_FREE            munmap SAME_VA

Total: 0 errors
verdict: protocol passed completely
```

This is a verbatim excerpt from `research/gpu/native/evidence/run-2026-12-08.log`.

**What is established here:** `CPU VA == GPU VA` — the SAME_VA mapping works, and
the memory is really written and read back (`0xaa`), so the buffer is accessible to
the CPU without the GPU. `JOB_SUBMIT` returned 0 and the kernel did not reject the
atom. 24 bytes of an event with `event_code = 0x1` were read from the descriptor.

**What is NOT established here.** The `P7 MEM_FREE` label is inaccurate: the client
only does `munmap`, the `MEM_FREE` ioctl is not called. And the event cannot be
linked to the sent atom: the client puts the label `0xDEADBEEFCAFEBABE` (line 332)
and atom number 1, while `udata=0x0, atom=0` arrives. One cannot claim "the GPU
accepted the job and reported completion" on this basis.

### The full GPU work sequence

```
1. open("/dev/mali0")
2. ioctl VERSION_CHECK       — agree on the protocol version
3. ioctl SET_FLAGS           — enable capabilities
4. ioctl MEM_EXEC_INIT (38)  — create the EXEC_VA zone
5. ioctl MEM_ALLOC (5)       — allocate, get the cookie
6. mmap(fd, offset=cookie)   — get CPU VA == GPU VA
7. write commands into the memory
8. ioctl JOB_SUBMIT (2)      — hand the atom with jc=<commands address>
9. poll + read(fd, 24)       — wait for the DONE event
10. munmap                   — free
```

Steps 1-6 and 8-10 are implemented in `kbase_native_probe.c` (415 lines). What
remains is learning to fill step 7 — the Valhall command format.

### What this proves

| Claim | Evidence |
|---|---|
| The GPU is accessible without Android | a glibc client, zero Android dependencies, binary `evidence/kbase_native_probe` |
| Protocol elements are accepted | `open`/`VERSION_CHECK`/`GET_GPUPROPS`/`SET_FLAGS`/`MEM_ALLOC` returned success |
| SAME_VA mapping works | `CPU VA == GPU VA`, memory written and read back |
| `JOB_SUBMIT` accepted by the kernel | ioctl returned 0, not rejected |
| There are events on the descriptor | 24 bytes read, `event_code = 0x1` |
| Structures match the reference | 64 and 24 bytes, offsets correct (56 for the kernel's `base_jd_atom_v2`) |

### The P6 run history

There were three runs. Two are done, the third isn't yet.

**Run 1 — a soft check (does not close P6).**
`evidence/run-2026-12-08.log`. The client accepted any event with `event_code = 0x1`
as success. In the log `udata=0x0 atom=0`, although the client put the label. The
"atom -> event" link was not checked. This run was previously called "protocol
passed".

**Run 2 — a strict check (P6 fails).**
`evidence/run-strict-2026-12-08.log`, md5 `2a2ae9f2af31e7869b41b940686b64f1`. The
client requires `atom.udata.blob[0] == PROBE_MAGIC` and `atom_number ==
PROBE_ATOM_NUM`. Output:

```
[OK  ] P5 JOB_SUBMIT          atom accepted
[FAIL] P6 wait event          code=0x1 atom=0 udata=0x0 (DONE) | the label DIDN'T MATCH, the atom DIDN'T MATCH
       EXPECTED: atom=7 udata=0xdeadbeefcafebabe
       The event is NOT linked to the sent atom.
[OK  ] P7 MEM_FREE            munmap SAME_VA

Total: 1 errors
verdict: protocol not passed
```

This is the honest result: the strict check showed the event isn't ours. What looked
like success earlier was an artifact of a weak check.

**The found cause.** In the reference, an event with `atom_number == 0` is treated
as service and skipped:

```c
unsigned num = ev->atom_number;
if (num && kd->atoms[i].atom_number == num)
```

The client of the 1st strict edition failed on the very first event, instead of
continuing to read.

**Run 3.** The fixed edition reads up to 20 events in a row, skipping service ones
(`atom_number == 0`), and waits for its own. Source 447 lines. The mention "the phone
is in fastboot" is outdated: the device is in Debian. A strict run of this edition is
not recorded in the project tree.

**Important about artifact versions.** `evidence/` now holds different revisions:

```
evidence/kbase_native_probe       md5 477709afae773c345a95f795ee0c4faa
                                  = the strict version that FAILED (run 2)
evidence/run-strict-2026-12-08.log md5 2a2ae9f2af31e7869b41b940686b64f1
evidence/run-2026-12-08.log       md5 6432c5cb6d4f6a0de71c2316ffd90454
kbase_native_probe.c              447 lines, md5 f797cf63fbcd1e058dd14c5ada8c9a14
```

The source `kbase_native_probe.c` (447 lines, md5
`f797cf63fbcd1e058dd14c5ada8c9a14`) is a research artifact. No binary was built
from it: the build requires the GKI kernel tree and the `kbase` structure
definition. The `event %d` journal lines present in the source are absent from the
`evidence/` binary — it was built from an earlier revision (415 lines).

### What is not confirmed

An honest list. These items are unproven and must not be read as fact.

| Item | Why not confirmed |
|---|---|
| **`PRODUCT_ID` not decoded reliably** | the raw value `0x9202` doesn't fit the `MAJOR/MINOR/STATUS/PRODUCT` encoding (gives status=146). The interpretation "product 0x92, Mali-G78" is wrong. Only PRODUCT 0x2 from dmesg is reliable (`PRODUCT 0x2, arch 9.2.0 r0p1 status 0`). The number `0x9202` from gpu_id and its interpretation as "product 0x92 / Mali-G78" — raw data, unconfirmed |
| **P6 not closed: the event not linked to the atom** | the strict check (`run-strict-2026-12-08.log`) gave FAIL: `atom=0 udata=0x0` instead of `atom=7 udata=0xdeadbeefcafebabe`. The log verdict — "protocol not passed". The cause (service events with `atom_number == 0`) is found and fixed in code, but the fixed version is **not built and not run** |
| **Job execution on the GPU** | the atom leaves with `jc = 0` and `core_req = 0`, no work; the execution question doesn't even arise until P6 is closed |
| **The fixed client (447 lines) is not verified** | the source `kbase_native_probe.c` (md5 `f797cf63fbcd1e058dd14c5ada8c9a14`) is a research artifact; no binary was built from it (requires the GKI kernel tree and the `kbase` structure), no run |
| **Run dates** | `run-2026-12-08.log` has `date -u` = `Jan 1 2020` (RTC not set); the strict log has `2026-12-07 22:34:52`, i.e. run 2 was done on **7 December**, not 8 |
| **`MEM_FREE` via ioctl not checked** | `step_mem_free` only calls `munmap`; the declared `KBASE_IOCTL_MEM_FREE` is unused in the client. The line `P7 MEM_FREE` is the step label, not a check |
| **dmesg at the run moment is uninformative** | the snapshots have no kernel message about mali; in this boot window the kernel is silent about mali |
| **GPUPROPS parameters are taken on word** | there is no raw `kbase_gpuprops_dump` in the tree; `THREAD_MAX_THREADS=19`, `THREAD_MAX_BARRIER_SIZE=4`, `THREAD_FEATURES=512`, `L2_CACHE_SIZE=526` not re-verified |
| **«512 threads» is not a thread count** | it's a `THREAD_FEATURES` mask, not a thread count; unusable as a silicon fact |
| **`0x9202` -> «Mali-G78»** | the interpretation removed; only the raw number remains |

### What this does not give yet

`jc=0` — an empty command chain. The GPU accepted the atom and completed, but
**drew nothing**, because there was nothing to draw.

For drawing a **job chain** is needed — a stream of Valhall commands in GPU memory.
This is the next step and the hardest part (`panvk_vX_cmd_draw.c`, 729 lines in the
reference).

### GPU parameters read from the device

With a separate tool `kbase_gpuprops_dump.c`, the `GET_GPUPROPS` response (749 bytes,
key/value pairs) was captured. The dump file of this response is not yet saved in the
project tree, so the table below is **from the lead agent's words** and unverified
(details — internal report audit, items 0 and 11).

| Property | Value | Note |
|---|---|---|
| `PRODUCT_ID` | `0x9202` | raw value, **not decoded**; see the analysis below |
| `VERSION_MAJOR` / `MINOR` | `0` / `1` | matches dmesg, r0p1 |
| `VERSION_STATUS` | `0` | matches dmesg, status 0 |
| max frequency | `848000` kHz | in the DT `gpu_dvfs_max_freq` = 800 000, while 848 770 is the first v2 table OPP |
| `THREAD_MAX_THREADS` | `19` | requires dump confirmation |
| `THREAD_MAX_BARRIER_SIZE` | `4` | requires dump confirmation |
| `THREAD_FEATURES` | `512` | a capability bitmask, **not** a thread count |
| `L2_CACHE_SIZE` | `526` | requires dump confirmation |

**What is reliable about the GPU identifier.** The only reliable source is the kernel
dmesg (`research/gpu/stage0/gpu-recon/02-dmesg-gpu.txt:20`):

```
mali 1c500000.mali: GPU identified as 0x2 arch 9.2.0 r0p1 status 0
```

The identifier encoding in kbase is four 8-bit fields:

```
gpu_id = (MAJOR << 24) | (MINOR << 16) | (STATUS << 8) | PRODUCT
```

For arch 9.2.0 r0p1 status 0: `(9<<24)|(2<<16)|(0<<8)|2` = **`0x9020002`**.

The value `0x9202` doesn't fit this form:

```
0x9202 -> MAJOR=0x0, MINOR=0x0, STATUS=0x92 (146), PRODUCT=0x2
```

`status = 146` for this silicon is meaningless (dmesg says status 0), so `0x9202` is
not a complete `gpu_id`. What exactly `GET_GPUPROPS` returned is unknown until a raw
dump appears.

Not to be confused with `0x9000002`: this is the number under which the **DDK was
built** (internal report:314, the blob's own message: «built for
0x9000002 r0p0 status range [0..15]»). Its MINOR = 0, i.e. the DDK was built for
arch 9.0, while the GPU is arch 9.2. The high-bit coincidence here is not a sign of
identity.

Conclusion: **the GPU identifier is PRODUCT 0x2, arch 9.2.0 r0p1 status 0, verified
by dmesg.** The raw `0x9202` is given as an observed number without interpretation.
The "Mali-G78 product 0x92" interpretation is to be considered erroneous.

The TLV format: each element is a `u32` where the low 2 bits encode the value size
(1, 2, 4 or 8 bytes), and the high 30 — the property number. The value is aligned by
`(key >> 2) & 0x3` (see `native/kbase_gpuprops_dump.c`, the `value_size` and
`align_of` functions).

### Errors found along the way

| Symptom | Cause |
|---|---|
| `GET_GPUPROPS` errno=22 | passed `flags=1`, but the field must be 0; the size is returned as the ioctl result |
| `MEM_FREE` errno=22 | `kbase_ioctl_mem_alloc` is a union, `gpu_va` is in the place of `commit_pages`, not `va_pages` |

Both errors were in my code, not the protocol. Found and fixed in two passes.

### 5.5 What Mesa gives for free

- the Valhall compiler
- the ISA (`valhall/ISA.xml`, `va_pack.c`)
- the descriptor format
- the tiler logic

### 5.6 The hardest thing

Not the protocol — it is simple, 7 ioctl of which one is working. The hard part is
the **Valhall job chain format** and the **tiler**. Confirmation: of the 1 482 lines
of the v9 patch, **729 (half)** are `panvk_vX_cmd_draw.c`, i.e. command formation.

G78 is tiled. In the reference there is a separate patch for it with a comment about
stale tiles under transactional exclusion.

### 5.7 Forecast

| Stage | Person-days |
|---|---|
| Up to `glClear` | 40-60 |
| Up to a triangle with a texture | +25-35 |

**Gap:** `malioc` was not found. Offline shaders cannot be built the standard way.
The workaround is the Valhall compiler from Mesa.

**Main risk:** the DDK compatibility check. The blob requires agreement on a dozen
props fields. On live hardware this will be passed by the real kbase.

---

## 6. What was disproven

| Hypothesis | Check |
|---|---|
| `job_submit` doesn't exist | **Wrong.** It's in `jm/mali_kbase_jm_ioctl.h`, number 2 |
| A CSF frontend is needed | **Wrong.** GS101 = JM |
| The shader compiler can't be isolated | **Wrong.** Isolatable, 0 Android contracts |
| There is no third path | **Wrong.** panvk-kbase-android exists |
| glibc instead of bionic suffices | **Wrong.** `pthread_mutex_t` 4 vs 48 bytes |
| 37 ioctl suffice for rendering | **Partially.** One is working — `JOB_SUBMIT` |
| Fixed shaders solve everything | **Partially.** True for blit/alpha/solid, not for scaling |

---

## 7. Dissecting the device

The device is in fastboot, serial `<SERIAL>`.

Captured via `getvar all` (289 variables, `forensics/fastboot-vars.txt`):

| Parameter | Value |
|---|---|
| DDR | 12 GB Micron LPDDR5 |
| Slot | `a` |
| Battery | 3544 mV, 278 mA (charging) |
| baseband | `g5123b-145971-250708-B-13746081` |
| Entry reason | `vol down pressed` |
| `boot_a` | 0x4000000 (64 MB) |
| `vendor_boot_a` | 0x4000000 (64 MB) |
| `super` | 0x1fc800000 (8 GB) |

**Limitation:** `fastboot fetch` is blocked for all partitions (`Fetching restricted
partition`). Partition dumps cannot be taken, only reading variables and writing.

---

## 8. Artifacts

| Path | Contents |
|---|---|
| (internal report, not published) | the 488-symbol map, the pbuffer path, wrapper variants (697 lines) |
| (internal report, not published) | the 28-ioctl protocol, the bionic boundary, the compiler (709 lines) |
| (internal report, not published) | reference volume, live capture, minimal JM (441 lines) |
| (internal report, not published) | practical device verification (80 lines) |
| `research/gpu/mali-shim/` | `android_shim.c` (64 stubs), `.so`, `verify.sh`, `mali_probe.c` |
| `research/gpu/mali-reverse/` | `FINDINGS.txt`, `ioctl_match_table.md`, `calls.json`, `kbase_ioctl_disasm.txt` |
| `research/gpu/mali-reverse/ref/` | reference patches, `kb_kbase_kmod.c` (2 033 lines), uapi |
| `research/gpu/mali-reverse/live/` | `capture_probe.c`, `capture_probe_fakekernel.c`, `egl_init_ioctl_trace.log` |
| `research/gpu/forensics/` | `fastboot-vars.txt` (289 variables) |

---

## 9. Recommendation

Two paths, both open:

**Fast.** Build `panvk-kbase-android` for the `g57-v9-jm` profile, get working
Vulkan on G78, OpenGL via Zink. Verified on Pixel 6a: 41/41.

**Own.** Write our own `kbase_kmod.c` (~600 lines minimum), take Mesa PanVK on top.
Gives our own code in the critical layer while reusing the ready compiler and ISA.

Both paths work on top of **the same** `/dev/mali0`, which is already up and
verified on the device.

---

*The document was consolidated 8 December 2026.*

*State as of 8 December 2026: **the protocol is not closed.** Steps P0-P5 pass, P6
is not confirmed — the strict check showed the read event is not linked to the sent
atom. The full list of the unproven is in the "What is not confirmed" section.*

*Confirmed by the disassembler and the uapi reference: the protocol structure
numbers and sizes, the Android dependency bounds (0.39% of external calls), the
`GET_GPUPROPS` response format. Discrepancies with previous report versions are
recorded in section 6, the revision — in the internal report audit.*
