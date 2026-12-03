#!/bin/bash
# Find what limits the frame rate: measure it and capture the USB traffic with usbmon.
# Usage: sudo bash scripts/usb_rate.sh   (optional: A=can0 B=can1)
cd "$(dirname "$(readlink -f "$0")")" || exit 1
A=${A:-can0} B=${B:-can1} SEC=3
OUT=$PWD/usb_rate
[ "$(id -u)" = 0 ] || { echo "Please run with sudo"; exit 1; }
sudo -u "${SUDO_USER:-root}" gcc -O2 -Wall -Wextra -pthread -o busload busload.c || exit 1
modprobe usbmon || exit 1
usbdev() { cat "$(readlink -f /sys/class/net/$1/device)/../$2"; }
BUS=$(usbdev $A busnum)
mkdir -p "$OUT" && rm -f "$OUT"/*
trap 'ip link set $A down; ip link set $B down; [ -n "$SUDO_UID" ] && chown -R "$SUDO_UID:$SUDO_GID" "$OUT"' EXIT
echo "A=$A devnum=$(usbdev $A devnum)  B=$B devnum=$(usbdev $B devnum)  bus=$BUS" | tee "$OUT/result.txt"

# name  interface(classic|fd)  frame_fd(0|1)  direction  length
case_run() {
    local name=$1 iface=$2 fd=$3 dir=$4 len=$5 i dbr=1000000
    for i in $A $B; do
        ip link set $i down
        if [ $iface = fd ]; then
            ip link set $i type can bitrate 1000000 sample-point 0.75 dbitrate 5000000 dsample-point 0.75 fd on || exit 1
        else
            ip link set $i type can bitrate 1000000 sample-point 0.875 fd off || exit 1
        fi
        ip link set $i txqueuelen 1000
        ip link set $i up || exit 1
    done
    [ $fd = 1 ] && dbr=5000000
    sleep 0.3
    # AppArmor on Ubuntu does not let this script signal tcpdump --> it stops by itself:
    # -G 6 -W 1 = exit at the first USB packet after 6 seconds
    tcpdump -G 6 -W 1 -Z root -i usbmon$BUS -s 128 -B 65536 -w "$OUT/$name.pcap" 2>"$OUT/$name.tcpdump" &
    local pid=$!
    sleep 0.5
    echo "=== $name iface=$iface frame_fd=$fd dir=$dir len=$len" | tee -a "$OUT/result.txt"
    timeout 25 ./busload $A $B $dir $len $fd 1000000 $dbr $SEC 2>&1 | tee -a "$OUT/result.txt"
    # reopening the interfaces produces the USB packets that let tcpdump exit
    for i in $(seq 15); do
        [ -d /proc/$pid ] && grep -qv '^State:.*Z' <(grep '^State:' /proc/$pid/status 2>/dev/null) || break
        sleep 1
        ip link set $A down; ip link set $A up; ip link set $A down
    done
    wait $pid
}

case_run 1_classic_len1    classic 0 ab   1
case_run 2_fdif_classic1   fd      0 ab   1
case_run 3_fd_len1         fd      1 ab   1
case_run 4_fd_len64        fd      1 ab   64
case_run 5_classic_len8    classic 0 ab   8
case_run 6_fdif_classic8   fd      0 ab   8
case_run 7_fd_both8        fd      1 both 8
echo "Xong. Log: $OUT/result.txt"
