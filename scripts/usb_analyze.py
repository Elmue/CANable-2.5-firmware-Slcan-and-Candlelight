#!/usr/bin/env python3
"""Summarize the usbmon captures of usb_rate.sh: URB sizes, rates and timing per adapter."""
import collections, pathlib, re, statistics, struct, sys

out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).parent / "usb_rate")
head = (out / "result.txt").read_text().splitlines()[0]
devs = {int(n): name for name, n in re.findall(r"[AB]=(\w+) devnum=(\d+)", head)}

def events(path):
    data = path.read_bytes()
    magic, = struct.unpack_from("<I", data)
    assert magic in (0xa1b2c3d4, 0xa1b23c4d), "unexpected pcap format"
    pos = 24
    while pos + 16 <= len(data):
        cap = struct.unpack_from("<I", data, pos + 8)[0]
        p = pos + 16
        pos = p + cap
        if cap < 64 or pos > len(data):
            continue
        urb, = struct.unpack_from("<Q", data, p)
        kind, xfer, ep, dev = chr(data[p + 8]), data[p + 9], data[p + 10], data[p + 11]
        sec, usec, status, length = struct.unpack_from("<qiiI", data, p + 16)
        if xfer == 3 and dev in devs:               # bulk only
            yield urb, kind, ep, dev, sec + usec * 1e-6, status, length

def pct(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(q * len(v)))] if v else 0

for path in sorted(out.glob("*.pcap")):
    ev = list(events(path))
    print(f"=== {path.stem}  ({(out / (path.stem + '.tcpdump')).read_text().strip().splitlines()[-1]})")
    if not ev:
        continue
    # steady window: from 0.5 s to 2.5 s after the first OUT submit
    start = next(t for _, k, ep, _, t, _, _ in ev if k == "S" and not ep & 0x80)
    t0, t1 = start + 0.5, start + 2.5
    for dev, name in sorted(devs.items(), key=lambda x: x[1]):
        for ep_in, label in ((False, "OUT"), (True, "IN ")):
            submit, lat, done, sizes, inflight = {}, [], [], collections.Counter(), []
            for urb, kind, ep, d, t, status, length in ev:
                if d != dev or bool(ep & 0x80) != ep_in:
                    continue
                if kind == "S":
                    submit[urb] = t
                    if t0 <= t < t1:
                        inflight.append(len(submit))
                elif kind == "C":
                    s = submit.pop(urb, None)
                    if t0 <= t < t1 and status == 0:
                        done.append(t)
                        sizes[length] += 1
                        if s is not None:
                            lat.append((t - s) * 1e6)
            if len(done) < 2:
                continue
            gaps = [(b - a) * 1e6 for a, b in zip(done, done[1:])]
            line = (f"  {name} {label} urb/s={len(done) / 2:.0f} bytes=" +
                    ",".join(f"{s}x{c / sum(sizes.values()):.0%}" for s, c in sizes.most_common(3)) +
                    f"  gap_us p10/50/90={pct(gaps, .1):.0f}/{pct(gaps, .5):.0f}/{pct(gaps, .9):.0f}")
            if not ep_in and lat:
                line += (f"  submit->done_us p50={statistics.median(lat):.0f}"
                         f"  inflight p50={statistics.median(inflight):.0f}")
            print(line)
