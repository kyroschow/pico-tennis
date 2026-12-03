#!/bin/sh
# Load a built firmware target onto its board:
#   tools/load.sh <target> [usb|swd]
# <target> is tennis_console (Pico 2 W) or tennis_remote_p1 / tennis_remote_p2
# (Pico W); the image is build/firmware/<target>.elf. The VS Code tasks pass the
# build target picked in the CMake status bar.
#   usb (default): picotool. A board already running our firmware is rebooted
#       into BOOTSEL by picotool itself (picked by chip, so the console and a
#       remote can both be plugged in); otherwise put it in BOOTSEL first.
#   swd: the Debug Probe, with OpenOCD.
# ################## BEGIN AI-GENERATED CODE ##################
set -e
target="$1"
how="${2:-usb}"
root=$(cd "$(dirname "$0")/.." && pwd)
sdk="$HOME/.pico-sdk"

case "$target" in
    tennis_console) chip=rp2350 ;;
    tennis_remote_p1|tennis_remote_p2) chip=rp2040 ;;
    *)
        echo "Pick tennis_console, tennis_remote_p1 or tennis_remote_p2 as the build target" >&2
        echo "in the CMake status bar (it's '$target')." >&2
        exit 2 ;;
esac

elf="$root/build/firmware/$target.elf"
if [ ! -f "$elf" ]; then
    echo "$elf isn't built yet." >&2
    exit 1
fi

if [ "$how" = swd ]; then
    ocd="$sdk/openocd/0.12.0+dev"
    exec "$ocd/openocd" -s "$ocd/scripts" -f interface/cmsis-dap.cfg -f "target/$chip.cfg" \
        -c "adapter speed 5000; program \"$elf\" verify reset exit"
fi

pt="$sdk/picotool/2.3.0/picotool/picotool"
CHIP=$(echo "$chip" | tr a-z A-Z)
# Boards running firmware with a USB serial port, of this chip: "RP2040 device at bus 0, address 4 ..."
running=$("$pt" info 2>&1 | grep "^$CHIP device at bus" || true)
count=$(printf '%s' "$running" | grep -c . || true)
if [ "$count" -eq 1 ]; then
    bus=$(echo "$running" | sed -E 's/.*bus ([0-9]+).*/\1/')
    addr=$(echo "$running" | sed -E 's/.*address ([0-9]+).*/\1/')
    exec "$pt" load -x "$elf" --bus "$bus" --address "$addr" -f
elif [ "$count" -gt 1 ]; then
    echo "More than one $CHIP board is plugged in and running:" >&2
    echo "$running" >&2
    echo "Unplug the one you don't want to load, or put the right one in BOOTSEL." >&2
    exit 1
fi
# None running: load whichever board is in BOOTSEL
exec "$pt" load -x "$elf"
# ################### END AI-GENERATED CODE ###################
