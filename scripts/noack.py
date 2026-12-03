#!/usr/bin/env python3
"""A sends while B is down (nobody ACKs), then B comes up: A must be able to transmit again.
usage (root): noack.py IF_A IF_B   -- both configured, A up, B down"""
import socket, struct, subprocess, sys, time

a_name, b_name = sys.argv[1:3]

def can_socket(name):
    s = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    s.bind((name,))
    s.settimeout(0.1)
    return s

def frame(can_id):
    return struct.pack("=IB3x8s", can_id, 8, bytes(8))

a = can_socket(a_name)
queued, end = 0, time.monotonic() + 3
while queued < 100 and time.monotonic() < end:
    try:
        a.send(frame(0x200))
        queued += 1
    except OSError:
        time.sleep(0.01)
time.sleep(1.5)                     # several firmware Tx timeouts (500 ms)

subprocess.run(["ip", "link", "set", b_name, "up"], check=True)
b = can_socket(b_name)
time.sleep(0.5)

sent, got, end = False, False, time.monotonic() + 3
while not got and time.monotonic() < end:
    if not sent:
        try:
            a.send(frame(0x7F0))
            sent = True
        except OSError:
            pass
    try:
        got = struct.unpack_from("=I", b.recv(16))[0] == 0x7F0
    except OSError:
        pass
print(f"RESULT noack queued={queued}: " + ("OK" if got else f"TX STUCK: {a_name} can no longer transmit"))
sys.exit(0 if got else 1)
