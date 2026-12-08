#!/system/bin/sh
# Magisk module installer for retune432

ui_print "- retune432: system-wide 432 Hz audio retune"

# Copy SELinux labels from the stock volume_listener lib
STOCK64="/vendor/lib64/soundfx/libvolumelistener.so"
STOCK32="/vendor/lib/soundfx/libvolumelistener.so"

if [ -f "$STOCK64" ]; then
    LABEL64=$(ls -Z "$STOCK64" 2>/dev/null | awk '{print $1}')
fi
if [ -f "$STOCK32" ]; then
    LABEL32=$(ls -Z "$STOCK32" 2>/dev/null | awk '{print $1}')
fi

set_perm_recursive "$MODPATH" 0 0 0755 0644
# CLI needs execute permission
set_perm "$MODPATH/system/bin/retune432" 0 2000 0755

# Apply SELinux labels matching stock soundfx libs
if [ -n "$LABEL64" ] && [ -f "$MODPATH/system/vendor/lib64/soundfx/libretune432.so" ]; then
    chcon "$LABEL64" "$MODPATH/system/vendor/lib64/soundfx/libretune432.so"
    ui_print "  SELinux label (64-bit): $LABEL64"
fi
if [ -n "$LABEL32" ] && [ -f "$MODPATH/system/vendor/lib/soundfx/libretune432.so" ]; then
    chcon "$LABEL32" "$MODPATH/system/vendor/lib/soundfx/libretune432.so"
    ui_print "  SELinux label (32-bit): $LABEL32"
fi

# Set default properties
resetprop persist.vendor.retune432.enabled 1
resetprop persist.vendor.retune432.a_hz 432

# Disable audio offload to ensure all streams go through the mixer
resetprop audio.offload.disable 1

ui_print "- retune432 installed. Reboot to activate."
