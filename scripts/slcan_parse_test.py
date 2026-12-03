#!/usr/bin/env python3
"""Slcan firmware: broken commands must be rejected and never sent to CAN with wrong data.

Simulates a host that loses the end of a command (partial write() on a non-blocking port
ignored by the host) so that it is joined with the next command, and lines that are too long.
Adapter a receives the commands, adapter b listens on the bus.
Usage: sudo python3 scripts/slcan_parse_test.py   (also written to scripts/result_parse.txt)
"""
import builtins, glob, os, select, sys, termios, time

LOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "result_parse.txt")
log = open(LOG, "w")
if os.environ.get("SUDO_UID"):
    os.chown(LOG, int(os.environ["SUDO_UID"]), int(os.environ["SUDO_GID"]))

def print(*args):
    builtins.print(*args)
    builtins.print(*args, file=log, flush=True)

def fail(msg):
    print(msg)
    sys.exit(1)

def find_adapters():
    found = []
    for tty in glob.glob("/sys/class/tty/ttyACM*"):
        usb = os.path.dirname(os.path.realpath(tty + "/device"))
        try:
            vid = open(usb + "/idVendor").read().strip()
            pid = open(usb + "/idProduct").read().strip()
        except OSError:
            continue
        if (vid, pid) == ("16d0", "117e"):
            found.append((os.path.basename(usb), "/dev/" + os.path.basename(tty)))
    if len(found) != 2:
        fail(f"need exactly 2 Slcan adapters (16d0:117e), found {len(found)}")
    return [dev for _, dev in sorted(found)]

class Port:
    def __init__(self, dev):
        self.dev = dev
        self.fd = os.open(dev, os.O_RDWR | os.O_NOCTTY)   # blocking: write() sends everything
        attr = termios.tcgetattr(self.fd)
        attr[0] = attr[1] = attr[3] = 0                    # raw
        attr[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        termios.tcsetattr(self.fd, termios.TCSANOW, attr)
        termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.rest = b""

    def send(self, line):
        os.write(self.fd, line.encode() + b"\r")

    def lines(self, wait):
        """all lines received within wait seconds"""
        end, out = time.time() + wait, []
        while True:
            left = end - time.time()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                break
            self.rest += os.read(self.fd, 4096)
        *done, self.rest = self.rest.split(b"\r")
        return [x.decode(errors="replace") for x in done if x]

    def command(self, line):
        self.send(line)
        resp = self.lines(0.3)
        if not resp or not resp[0].startswith("#"):
            fail(f"{self.dev}: {line!r} -> {resp}")
        return resp[0]

a, b = (Port(d) for d in find_adapters())
def open_channel(p, flags):
    p.send("C")                        # close: never answers and resets all flags
    p.lines(0.2)
    for cmd in (flags, "s1,119,40,40", "y1,23,8,8", "O"):   # 1M / 5M
        if p.command(cmd) != "#":
            fail(f"{p.dev}: {cmd} failed")

for p in (a, b):
    open_channel(p, "MFem")            # feedback on, no error reports, no echo

frame = "b123F" + "".join(f"{i:02X}" for i in range(64))   # a 64 byte frame
cases = [
    # name, command sent to a, expected answer, expected frames on b
    ("valid FD frame",             "b1232AABB",              "#",  ["b1232AABB"]),
    ("FD: too few data bytes",     "b1238AABB",              "#2", []),
    ("FD: end lost, joined",       frame[:10] + "b4562CCDD", "#2", []),
    ("classic: too few data",      "t1238AABB",              "#2", []),
    ("FD: too many data bytes",    "b1232AABBCC",            "#2", []),
    ("line of 165 characters",     "0" * 165,                "#1", []),
    ("too long, valid end",        "0" * 165 + "t4562CCDD",  "#1", []),
    ("valid classic frame after",  "t4562CCDD",              "#",  ["t4562CCDD"]),
]
failed = 0
for name, cmd, want, want_rx in cases:
    a.send(cmd)
    got = a.lines(0.3)
    rx = [x for x in b.lines(0.1) if x[:1] in "tTbBdDrR"]
    ok = got == [want] and rx == want_rx
    failed += not ok
    print(f"{'PASS' if ok else 'FAIL'}  {name:27} answer={got} on_bus={rx}"
          + ("" if ok else f"   expected answer=[{want!r}] on_bus={want_rx}"))

# with Tx echo markers: missing data must not eat the marker
for p in (a, b):
    open_channel(p, "MFeM")            # feedback and Tx echo with marker
for name, cmd, want, want_rx in [
    ("marker: valid frame",        "b1232AABB01",   ["M01", "#"], ["b1232AABB"]),
    ("marker: too few data",       "b1238AABB02",   ["#2"],       []),
]:
    a.send(cmd)
    got = sorted(a.lines(0.3))
    rx = [x for x in b.lines(0.1) if x[:1] in "tTbBdDrR"]
    ok = got == sorted(want) and rx == want_rx
    failed += not ok
    print(f"{'PASS' if ok else 'FAIL'}  {name:27} answer={got} on_bus={rx}"
          + ("" if ok else f"   expected answer={sorted(want)} on_bus={want_rx}"))

for p in (a, b):
    p.send("C")
print("all passed" if not failed else f"{failed} FAILED")
sys.exit(1 if failed else 0)
