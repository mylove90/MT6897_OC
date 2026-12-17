#!/system/bin/sh
# KernelSU module service: load mt6897_oc.ko and apply the GPU undervolt preset.
#
# Preset source (first match wins):
#   1. $MODDIR/preset.txt   lines of "<opp_idx> <volt>"  (written by the WebUI "Save as boot preset")
#   2. default: stock - 625 (one PMIC step, 6.25 mV) on every OPP
#
# Boot-loop guard: a flag file is created before applying and removed after the system
# has stayed up for STABLE_SECS. If the flag is still there on the next boot, the last
# boot died (or was rebooted) inside that window: the undervolt is auto-disabled by
# creating $MODDIR/uv_disabled. Remove that file (or press "Boot preset ON" in the WebUI)
# to re-enable.

MODDIR="${0%/*}"
LOG="$MODDIR/service.log"
KO="$MODDIR/mt6897_oc.ko"
PROC="${PROC:-/proc/mt6897_oc}"
PENDING="$MODDIR/.pending"
DISABLED="$MODDIR/uv_disabled"
STABLE_SECS="${STABLE_SECS:-90}"
STEP=625

log() { echo "$(date '+%F %T') $*" >> "$LOG"; }

echo "=== mt6897_gpu_uv service ===" > "$LOG"
log "moddir=$MODDIR"

if [ ! -f "$KO" ]; then
  log "ERROR: $KO missing"
  exit 0
fi

# Wait for the system to finish booting, then let gpufreq settle.
while [ "$(getprop sys.boot_completed)" != "1" ]; do sleep 2; done
sleep 10

# Always load read-only/inspection side so the WebUI works, even when the preset is disabled.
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

if [ -f "$PENDING" ]; then
  touch "$DISABLED"
  rm -f "$PENDING"
  log "previous boot did not stay up ${STABLE_SECS}s after applying the undervolt -> boot preset DISABLED"
fi
if [ -f "$DISABLED" ]; then
  log "boot preset is disabled ($DISABLED exists); not applying anything"
  exit 0
fi

log "before: $(cat "$PROC/gpu_status" 2>/dev/null | tr '\n' ' ')"
touch "$PENDING"

applied=0
failed=0
apply_one() {
  echo "$1 $2" > "$PROC/gpu_volt" 2>>"$LOG"
  if [ $? -eq 0 ]; then applied=$((applied + 1)); else failed=$((failed + 1)); log "FAIL opp=$1 volt=$2"; fi
}

if [ -s "$MODDIR/preset.txt" ]; then
  log "using preset.txt"
  while read -r idx volt rest; do
    case "$idx" in ''|\#*) continue ;; esac
    case "$volt" in ''|*[!0-9]*) log "skip bad line: $idx $volt"; continue ;; esac
    apply_one "$idx" "$volt"
  done < "$MODDIR/preset.txt"
else
  log "using default preset: -$STEP on all OPPs"
  idx=0
  while [ $idx -lt 128 ]; do
    line=$(grep "^\[$(printf '%02d' $idx)\]" "$PROC/gpu_table" 2>/dev/null)
    [ -z "$line" ] && break
    stock=$(echo "$line" | sed -n 's/.*stock_volt=\([0-9][0-9]*\).*/\1/p')
    [ -n "$stock" ] && apply_one "$idx" $((stock - STEP))
    idx=$((idx + 1))
  done
fi

log "applied=$applied failed=$failed"
log "after:  $(cat "$PROC/gpu_status" 2>/dev/null | tr '\n' ' ')"
log "changed opps:"
grep -v 'volt=\([0-9]*\) .* stock_volt=\1$' "$PROC/gpu_table" >> "$LOG" 2>&1

# Stay in the background and clear the guard once the system has proven stable.
sleep "$STABLE_SECS"
rm -f "$PENDING"
log "stable for ${STABLE_SECS}s, guard cleared"
