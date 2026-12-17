MT6897 GPU Undervolt (X6873) - KernelSU module
==============================================

What it does
- Packs `mt6897_oc.ko` (built by this repo's workflow) into a KernelSU module.
- On boot, `service.sh` insmod's it with `allow_write=1` and lowers a FEW mid-range
  GPU OPP voltages by 1 PMIC step (625 = 6.25 mV). This is conservative.

Safe preset (mid OPPs only, no top bins)
- OPP 28  948000 kHz  68125 -> 67500 (-625)
- OPP 32  884000 kHz  66250 -> 65625 (-625)
- OPP 36  820000 kHz  64375 -> 63750 (-625)
- OPP 40  740000 kHz  61875 -> 61250 (-625)

Safety
- max_drop enforced by the module is 3125 (31.25 mV) and volt must stay on PMIC step.
- Only lowers voltage, never raises, never changes frequency.
- Revert: disable/remove the module in KernelSU and reboot (edits are RAM-only).
- Manual revert without reboot: `echo reset > /proc/mt6897_oc/gpu_volt`
- Status: run action.sh in KernelSU or `cat /proc/mt6897_oc/gpu_status`.

Testing (recommended)
1. Flash module, reboot.
2. Confirm: `cat /proc/mt6897_oc/gpu_table | grep -v 'stock_volt=\([0-9]*\)$'` shows only the 4 OPPs.
3. Pin GPU to an undervolted OPP (e.g. 948 MHz / OPP 28), run a GPU load, confirm
   `gpu_status` shows cur_freq/cur_volt for that OPP and stability (no artifacts/reboot).
4. Only after it passes, consider -1 more step on the same OPPs (edit service.sh).

Build
- GitHub Actions workflow builds `module/mt6897_oc.ko` and packages this folder + the ko
  into `mt6897_gpu_uv-ksu.zip` (artifact). It also uploads the raw .ko.
