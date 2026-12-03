#!/bin/bash
# CAN FD busload test with the ASCII Slcan protocol over the virtual serial ports (Slcan firmware).
# Usage: sudo bash scripts/run_slcan.sh [seconds per case]
cd "$(dirname "$(readlink -f "$0")")" || exit 1
LOG=$PWD/result_slcan.txt
[ "$(id -u)" = 0 ] || { echo "Please run with sudo"; exit 1; }
sudo -u "${SUDO_USER:-root}" gcc -O2 -Wall -Wextra -o slcan_load slcan_load.c || exit 1
# ModemManager probes new serial ports with AT commands and would disturb the test
if systemctl is-active -q ModemManager; then
    systemctl stop ModemManager
    trap 'systemctl start ModemManager' EXIT
fi
for i in $(seq 20); do
    [ "$(ls /dev/ttyACM* 2>/dev/null | wc -l)" -ge 2 ] && break
    sleep 0.5
done
./slcan_load "${1:-5}" 2>&1 | tee "$LOG"
[ -n "$SUDO_UID" ] && chown "$SUDO_UID:$SUDO_GID" "$LOG"
echo "Done. Log: $LOG"
