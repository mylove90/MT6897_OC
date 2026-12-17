#!/system/bin/sh
MODDIR="${0%/*}"
PROC="/proc/mt6897_oc"
echo "=== mt6897_gpu_uv status ==="
if [ -d "$PROC" ]; then
  cat "$PROC/gpu_status"
  echo "--- changed OPPs (volt != stock) ---"
  grep -v 'volt=\([0-9]*\) .* stock_volt=\1$' "$PROC/gpu_table" | head -n 40
  echo "--- real regulator read-back (0 = GPU powered off) ---"
  grep -E "GPU   OPP|REALOPP|PowerCount" /proc/gpufreqv2/gpufreq_status 2>/dev/null
else
  echo "module not loaded ($PROC missing)"
fi
[ -f "$MODDIR/uv_disabled" ] && echo "NOTE: boot preset is DISABLED (uv_disabled exists)"
echo "--- last log ---"
tail -n 40 "$MODDIR/service.log" 2>/dev/null || true
