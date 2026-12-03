#!/bin/bash
# CAN FD busload test with the ElmueSoft USB protocol (bypasses gs_usb, which is reattached afterwards).
# Usage: sudo bash scripts/run_elmue.sh [seconds per case]
cd "$(dirname "$(readlink -f "$0")")" || exit 1
LOG=$PWD/result_elmue.txt
[ "$(id -u)" = 0 ] || { echo "Please run with sudo"; exit 1; }
sudo -u "${SUDO_USER:-root}" gcc -O2 -Wall -Wextra -o elmue_load elmue_load.c || exit 1
for i in /sys/class/net/can*; do ip link set "${i##*/}" down; done
./elmue_load "${1:-5}" 2>&1 | tee "$LOG"
[ -n "$SUDO_UID" ] && chown "$SUDO_UID:$SUDO_GID" "$LOG"
echo "Done. Log: $LOG"
