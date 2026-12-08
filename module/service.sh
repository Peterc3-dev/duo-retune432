#!/system/bin/sh
# retune432 — boot service: set properties after boot

while [ "$(getprop sys.boot_completed)" != "1" ]; do
    sleep 1
done

# Re-assert properties in case they were cleared
ENABLED=$(getprop persist.vendor.retune432.enabled)
if [ -z "$ENABLED" ]; then
    resetprop persist.vendor.retune432.enabled 1
fi

A_HZ=$(getprop persist.vendor.retune432.a_hz)
if [ -z "$A_HZ" ]; then
    resetprop persist.vendor.retune432.a_hz 432
fi

# Keep offload disabled
resetprop audio.offload.disable 1

log -t retune432 "boot service: enabled=$ENABLED a_hz=$A_HZ offload_disable=1"
