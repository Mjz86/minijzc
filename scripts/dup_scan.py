#!/usr/bin/env python3
# dup_scan.py -- same-file/cross-file near-identical window detector
# (recreated after the sandbox recycle; the ckpt-36 spec: normalization
# = whitespace-stripped lines, blank lines and full-line // comments
# dropped, md5 over the joined window; windows over src/).
# usage: dup_scan.py [window] [window...] (default 8 10 12)
import hashlib, os, re, sys

WINDOWS = [int(a) for a in sys.argv[1:]] or [8, 10, 12]
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")


def norm_lines(path):
    out = []
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                s = line.strip()
                if not s or s.startswith("//"):
                    continue
                out.append(re.sub(r"\s+", "", s))
    except OSError:
        pass
    return out


def scan(window):
    # window -> md5 -> [(file, line-index)] over normalized content
    hits = {}
    for dirpath, _, files in os.walk(ROOT):
        for name in files:
            if not name.endswith((".hpp", ".cpp", ".h")):
                continue
            path = os.path.join(dirpath, name)
            lines = norm_lines(path)
            if len(lines) < window:
                continue
            for i in range(len(lines) - window + 1):
                blob = "\n".join(lines[i : i + window])
                key = hashlib.md5(blob.encode()).hexdigest()
                hits.setdefault(key, []).append((path, i))
    # report only keys with 2+ DISTINCT locations
    reported = 0
    for key, locs in sorted(hits.items()):
        uniq = {(p, i) for p, i in locs}
        if len(uniq) < 2 or len(locs) < 2:
            continue
        # collapse repeated same-window repeats: require distinct starts
        starts = {(p, i) for p, i in locs}
        if len(starts) < 2:
            continue
        reported += 1
        print(f"--- window {window} x{len(locs)} ---")
        for p, i in sorted(locs)[:4]:
            print(f"    {os.path.relpath(p, ROOT)}:{i}")
    print(f"window {window}: {reported} hit groups")


for w in WINDOWS:
    scan(w)
