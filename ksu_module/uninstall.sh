#!/system/bin/sh
# Uninstall hook: reset voltages if the module is still loaded.
PROC="/proc/mt6897_oc"
if [ -d "$PROC" ]; then
  echo reset > "$PROC/gpu_volt" 2>/dev/null
fi
