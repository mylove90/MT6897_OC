MT6897 GPU Undervolt (X6873) - KernelSU module
==============================================

What it does
- Packs `mt6897_oc.ko` (built by this repo's workflow) into a KernelSU module.
- On boot, `service.sh` insmod's it with `allow_write=1` and lowers EVERY GPU OPP
  voltage by 1 PMIC step (625 = 6.25 mV). No frequency changes.

Preset
- ALL GPU OPPs: stock_volt - 625 (6.25 mV)

Safety
- max_drop enforced by the module is 3125 (31.25 mV) and volt must stay on PMIC step.
- Only lowers voltage, never raises, never changes frequency.
- Revert: disable/remove the module in KernelSU and reboot (edits are RAM-only).
- Manual revert without reboot: `echo reset > /proc/mt6897_oc/gpu_volt`
- Status: run action.sh in KernelSU or `cat /proc/mt6897_oc/gpu_status`.

Testing (recommended)
1. Flash module, reboot.
2. Confirm: `grep -vc 'volt=\([0-9]*\) .* stock_volt=\1$' /proc/mt6897_oc/gpu_table` equals OPP count.
3. Use normally / run GPU load and watch for instability, artifacts, freezes, or reboot.
4. If stable and you want more, increase the drop in steps of 625 (edit service.sh), staying within max_drop.

Build
- GitHub Actions workflow builds `module/mt6897_oc.ko` and packages this folder + the ko
  into `mt6897_gpu_uv-ksu.zip` (artifact). It also uploads the raw .ko.
