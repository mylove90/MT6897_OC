#!/system/bin/sh
MODDIR="${0%/*}"
PROC="/proc/mt6897_oc"
echo "=== mt6897_gpu_uv status ==="
if [ -d "$PROC" ]; then
  cat "$PROC/gpu_status"
  echo "--- changed OPPs (volt != stock) ---"
  grep -v 'volt=\([0-9]*\) .* stock_volt=\1$' "$PROC/gpu_table" | head -n 40
else
  echo "module not loaded ($PROC missing)"
fi
echo "--- last log ---"
tail -n 40 "$MODDIR/service.log" 2>/dev/null || true
