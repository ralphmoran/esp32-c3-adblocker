#!/bin/sh
# Reboot the board over USB and show its log (setup code, IP address). Ctrl+C quits.
PIO_BIN="$HOME/.platformio/penv/bin"
PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -n 1)
[ -n "$PORT" ] || { echo "No board found. Plug it in with a data cable." >&2; exit 1; }
"$PIO_BIN/python" -m esptool --port "$PORT" --after watchdog-reset flash-id >/dev/null || exit 1
sleep 2
exec "$PIO_BIN/pio" device monitor --port "$PORT" --baud 115200 --dtr 0 --rts 0
