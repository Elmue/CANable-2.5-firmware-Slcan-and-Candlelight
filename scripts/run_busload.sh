#!/bin/bash
# CAN busload test between two adapters on the same bus.
# Usage: sudo bash scripts/run_busload.sh [stall]   (optional: A=can0 B=can1 SEC=5)
# "stall" runs only the saturated bidirectional cases and the no-ACK test
# and logs to result_stall.txt
cd "$(dirname "$(readlink -f "$0")")" || exit 1
A=${A:-can0} B=${B:-can1} SEC=${SEC:-5}
LOG=$PWD/result.txt
[ "$1" = stall ] && LOG=$PWD/result_stall.txt
DIRS="ab ba both"
[ "$(id -u)" = 0 ] || { echo "Hãy chạy bằng sudo"; exit 1; }
# build as the invoking user so the binary is not owned by root
sudo -u "${SUDO_USER:-root}" gcc -O2 -Wall -Wextra -pthread -o busload busload.c || exit 1
# after flashing, the adapters need some seconds until they show up again
for i in $(seq 20); do
    [ -e /sys/class/net/$A ] && [ -e /sys/class/net/$B ] && break
    sleep 0.5
done
[ -e /sys/class/net/$A ] && [ -e /sys/class/net/$B ] || { echo "Không thấy $A và $B"; exit 1; }
trap 'ip link set $A down; ip link set $B down; [ -n "$SUDO_UID" ] && chown "$SUDO_UID:$SUDO_GID" "$LOG"' EXIT
: > "$LOG"

config() { # nominal data fd
    local i
    for i in $A $B; do
        ip link set $i down
        if [ "$3" = 1 ]; then
            ip link set $i type can bitrate $1 sample-point 0.75 dbitrate $2 dsample-point 0.75 fd on || return 1
        else
            ip link set $i type can bitrate $1 sample-point 0.875 fd off || return 1
        fi
        ip link set $i txqueuelen 1000
        ip link set $i up || return 1
    done
    sleep 0.3
}

run() { # nominal data fd lengths...
    local n=$1 d=$2 f=$3 len dir; shift 3
    echo "=== nominal=$n data=$d fd=$f" | tee -a "$LOG"
    for len in "$@"; do
        for dir in $DIRS; do
            # reconfigure each time so one failed case (bus-off) cannot affect the next
            config $n $d $f 2>&1 | tee -a "$LOG"
            [ "${PIPESTATUS[0]}" = 0 ] || { echo "  config failed" | tee -a "$LOG"; return; }
            timeout $((SEC + 20)) ./busload $A $B $dir $len $f $n $d $SEC 2>&1 | tee -a "$LOG"
            rc=${PIPESTATUS[0]}
            [ "$rc" = 0 ] || echo "  FAILED: $dir len=$len exit=$rc" | tee -a "$LOG"
            for i in $A $B; do
                echo "  $i $(ip -d link show $i | grep -o 'can .*state [A-Z-]*.*' | head -1)" >> "$LOG"
            done
        done
    done
}

if [ "$1" = stall ]; then
    DIRS=both
    run  500000  500000 0 8
    run 1000000 1000000 0 8
    run  500000 2000000 1 64
    # nobody ACKs for a while: both directions
    for pair in "$A $B" "$B $A"; do
        read -r x y <<< "$pair"
        echo "=== noack: $x sends while $y is down" | tee -a "$LOG"
        config 500000 500000 0 2>&1 | tee -a "$LOG"
        ip link set $y down
        timeout 20 python3 -I noack.py $x $y 2>&1 | tee -a "$LOG"
    done
    echo "Xong. Log: $LOG"
    exit
fi

run  500000  500000 0 8
run 1000000 1000000 0 1 8
run  500000 2000000 1 8 64
run 1000000 5000000 1 1 8 64
# no 8M: this board is limited to 5 Mbaud (MAX_CAN_BAUDRATE in Firmware/settings.h)
echo "Xong. Log: $LOG"
