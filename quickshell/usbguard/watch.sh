#!/usr/bin/env bash
set -u

UI_QML="$HOME/.config/quickshell/usbguard/shell.qml"

udevadm monitor --udev --property --subsystem-match=usb | while IFS= read -r line; do
    if [[ "$line" == UDEV* ]]; then
        ACTION=""
        DEVTYPE=""
        DEVPATH=""
    elif [[ "$line" == ACTION=* ]]; then
        ACTION="${line#ACTION=}"
    elif [[ "$line" == DEVTYPE=* ]]; then
        DEVTYPE="${line#DEVTYPE=}"
    elif [[ "$line" == DEVPATH=* ]]; then
        DEVPATH="${line#DEVPATH=}"
    elif [[ -z "$line" ]]; then
        if [[ "$ACTION" == "add" && "$DEVTYPE" == "usb_device" && -n "$DEVPATH" ]]; then
            # Give usbguard a brief moment to enforce its block policy
            sleep 0.35
            SYS="/sys${DEVPATH}"
            if [[ -f "$SYS/authorized" ]] && [[ "$(cat "$SYS/authorized" 2>/dev/null)" == "0" ]]; then
                VID=$(cat "$SYS/idVendor" 2>/dev/null || echo "0000")
                PID=$(cat "$SYS/idProduct" 2>/dev/null || echo "0000")
                PROD=$(cat "$SYS/product" 2>/dev/null || echo "USB Device")
                MFR=$(cat "$SYS/manufacturer" 2>/dev/null || echo "")

                # Avoid spawning duplicate popups
                pkill -f "quickshell -p $UI_QML" 2>/dev/null || true

                # Pulse quickbar plasma glow for blocked USB device
                qs ipc -p "$HOME/.config/quickshell/quickbar/shell.qml" call plasma fire critical usb >/dev/null 2>&1 &

                USB_VIDPID="${VID}:${PID}" \
                USB_NAME="$PROD" \
                USB_MFR="$MFR" \
                quickshell -p "$UI_QML" >/dev/null 2>&1 &
            fi
        fi
    fi
done
