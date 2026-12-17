MT6897 GPU Undervolt (X6873) - KernelSU module  (v0.3)
======================================================

What it does
- Packs `mt6897_oc.ko` (built by this repo's workflow) into a KernelSU module.
- On boot, `service.sh` loads it with `allow_write=1` and applies the GPU undervolt:
  `preset.txt` (saved from the WebUI) if present, otherwise -1 PMIC step (625 = 6.25 mV)
  on every OPP. No frequency changes.

IMPORTANT: unverified until you check it
- The module edits the GPU OPP table in the GPUEB shared memory. Whether the GPUEB
  firmware actually uses the edited voltages is NOT proven. Verify with the WebUI
  ("How to verify the undervolt") or the adb procedure below before trusting it.

Boot-loop guard
- service.sh creates `.pending` before applying and removes it after 90 s of stable uptime.
- If `.pending` is still there at the next boot, the preset is auto-disabled (`uv_disabled`).
- Re-enable: delete `uv_disabled` or press "Boot preset ON" in the WebUI.
- Rebooting by hand within 90 s of boot also trips the guard (harmless; just re-enable).
- KernelSU safe mode (hold Volume Down at boot) disables all modules as a last resort.

Safety limits (enforced inside the kernel module)
- Lower-only, multiples of 625, at most 3125 (31.25 mV) below the value at module load.
- Edits are RAM-only. `echo reset > /proc/mt6897_oc/gpu_volt` restores stock without reboot.

WebUI
- Open from the KernelSU manager (module -> Open). Needs a manager with WebUI support.
- Pin GPU / Unpin, per-OPP and range edits, "Save current table as boot preset", boot preset on/off,
  real regulator read-back, decoded CPU LUT (read-only), service log.

Verify with adb (A/B at one pinned OPP, GPU must be under load)
  su
  echo reset > /proc/mt6897_oc/gpu_volt
  echo 40 > /proc/gpufreqv2/fix_target_opp_index
  # start a GPU load, then:
  grep -E "GPU   OPP|REALOPP|PowerCount" /proc/gpufreqv2/gpufreq_status      # note ReguVolt (stock)
  echo "40 <stock - 1250>" > /proc/mt6897_oc/gpu_volt
  grep -E "GPU   OPP|REALOPP|PowerCount" /proc/gpufreqv2/gpufreq_status      # ReguVolt changed?
  echo -1 > /proc/gpufreqv2/fix_target_opp_index
  echo reset > /proc/mt6897_oc/gpu_volt

Build
- GitHub Actions builds `module/mt6897_oc.ko` and packages this folder + the .ko into
  `mt6897_gpu_uv-ksu.zip` (artifact), plus the raw .ko.
