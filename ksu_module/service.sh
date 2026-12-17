#!/system/bin/sh
# KernelSU module service: load mt6897_oc.ko and apply a SAFE GPU undervolt.
# Default: -1 PMIC step (625 = 6.25 mV) on ALL GPU OPPs.
# No frequency changes. Revert = disable/remove module + reboot.

MODDIR="${0%/*}"
LOG="$MODDIR/service.log"
KO="$MODDIR/mt6897_oc.ko"
PROC="/proc/mt6897_oc"

log() { echo "$(date '+%F %T') $*" >> "$LOG"; }

echo "=== mt6897_gpu_uv service ===" > "$LOG"
log "moddir=$MODDIR"

if [ ! -f "$KO" ]; then
  log "ERROR: $KO missing"
  exit 0
fi

# Wait for boot to settle so gpufreq/devfreq is up.
sleep 20

# Load with write enabled so we can apply the table edits.
if [ ! -d "$PROC" ]; then
  insmod "$KO" allow_write=1 >> "$LOG" 2>&1
  log "insmod exit=$?"
else
  log "mt6897_oc already loaded"
fi

if [ ! -d "$PROC" ]; then
  log "ERROR: $PROC not present after insmod"
  dmesg | tail -n 30 >> "$LOG" 2>&1
  exit 0
fi

log "before: $(cat $PROC/gpu_status 2>/dev/null | tr '\n' ' ')"

# Apply -1 PMIC step (625 = 6.25 mV) to ALL GPU OPPs.
# Stock values are read from gpu_table so this adapts to the running table.
STEP=625
idx=0
applied=0
failed=0
while [ $idx -lt 128 ]; do
  line=$(grep "^\[$(printf '%02d' $idx)\]" "$PROC/gpu_table" 2>/dev/null)
  [ -z "$line" ] && break
  stock=$(echo "$line" | sed -n 's/.*stock_volt=\([0-9][0-9]*\).*/\1/p')
  if [ -n "$stock" ]; then
    target=$((stock - STEP))
    echo "$idx $target" > "$PROC/gpu_volt" 2>>"$LOG"
    rc=$?
    if [ $rc -eq 0 ]; then
      applied=$((applied + 1))
    else
      failed=$((failed + 1))
      log "FAIL opp=$idx stock=$stock target=$target rc=$rc"
    fi
  fi
  idx=$((idx + 1))
done

log "applied=$applied failed=$failed step=-$STEP"
log "after:  $(cat $PROC/gpu_status 2>/dev/null | tr '\n' ' ')"
log "changed opps:"
grep -v 'volt=\([0-9]*\) .* stock_volt=\1$' "$PROC/gpu_table" >> "$LOG" 2>&1
log "done"
