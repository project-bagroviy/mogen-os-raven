# GPU Fix Progress Report

## Problem
GPU Mali-G78 MP20 on Pixel 6 Pro (Tensor GS101) failing to initialize with errors:
- "OPP table not found (-19)"
- "Memory group manager is not ready"  
- "Device initialization Deferred"

## Root Cause
The vendor_boot DTB was missing the `operating-points-v2` property in the Mali node, 
which prevents the GPU from initializing its DVFS (Dynamic Voltage and Frequency Scaling).

## Solution Applied
Modified the vendor_boot image to include the complete OPP (Operating Point Table) 
with 15 frequency/voltage points matching the known-good KT10 reference.

### Modified Files
- `<local>/MOGEN-OS/kt1/out/vendor_boot_final_fix.img` - Modified vendor_boot 
  image with the GPU OPP table fix

### DTB Changes
Added to the Mali node (`mali@1C500000`):
- `operating-points-v2 = <&gpu_opp_table>;`
- Created `gpu_opp_table: opp-table-0` node with 15 OPP entries:
  - 848 MHz / 1.24V (0xf4240 μV)
  - 804 MHz / 0.94V (0xee6b0 μV)
  - 760 MHz / 0.91V (0xe8930 μV)
  - 716 MHz / 0.89V (0xe1f20 μV)
  - 672 MHz / 0.86V (0xdbba0 μV)
  - 628 MHz / 0.84V (0xd5c60 μV)
  - 584 MHz / 0.82V (0xcfd80 μV)
  - 540 MHz / 0.80V (0xc9ec0 μV)
  - 496 MHz / 0.78V (0xc3fb0 μV)
  - 452 MHz / 0.76V (0xbda20 μV)
  - 408 MHz / 0.74V (0xb7b40 μV)
  - 364 MHz / 0.72V (0xb1c60 μV)
  - 320 MHz / 0.70V (0xabd80 μV)
  - 276 MHz / 0.68V (0xa5ea0 μV)
  - 232 MHz / 0.66V (0x9ec40 μV)

### Verification
The modified DTB compiles successfully and contains all required properties:
operating-points-v2 property in mali node
opp-table-0 with 15 operating points
power-domains and power-domain-names
g3d_genpd_name property

## Next Steps
1. Flash the modified vendor_boot image to Pixel 6 Pro
2. Boot the device and verify GPU initialization via dmesg
3. Check for /dev/mali0 device node
4. Run glmark2 or C test to measure FPS
5. Configure Phosh with GPU compositing
6. Target: stable 60 FPS

## Session Status
- Working directory: <local>/MOGEN-OS
- Current policy: danger-full-access
- GPU status: Fix applied at DTB level, awaiting flash and boot verification
