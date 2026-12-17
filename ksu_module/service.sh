#!/system/bin/sh
# KernelSU module service: load mt6897_oc.ko and apply a SAFE GPU undervolt.
# Conservative defaults: -1 PMIC step (625 = 6.25 mV) on a few mid OPPs only.
# NO top-bin changes. NO max_drop changes. Revert = disable/remove module + reboot.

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

# SAFE preset (conservative, mid-range only, -1 step = 625 = 6.25 mV):
#   OPP 28  948000 kHz  68125 -> 67500
#   OPP 32  884000 kHz  66250 -> 65625
#   OPP 36  820000 kHz  64375 -> 63750
#   OPP 40  740000 kHz  61875 -> 61250
# Do NOT touch OPP 0-15 (high bins) on first test.
for pair in "28 67500" "32 65625" "36 63750" "40 61250"; do
  echo "$pair" > "$PROC/gpu_volt" 2>>"$LOG"
  r=$?
  log "set $pair -> rc=$r"
done

log "after:  $(cat $PROC/gpu_status 2>/dev/null | tr '\n' ' ')"
log "table sample:"
sed -n '27,42p' "$PROC/gpu_table" >> "$LOG" 2>&1
log "done"
