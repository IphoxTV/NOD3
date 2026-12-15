#!/usr/bin/env python3
"""Python twin of strlist.n3: same data, same reps, same checksum
line. Idiomatic Python forms (split/join/replace/in/upper/lower/
strip/startswith/endswith/list.index/copy/slice/reversed/Counter/
defaultdict) -- the bar the audit measures against."""
from __future__ import annotations

import sys
from collections import Counter, defaultdict


def main() -> int:
    op, reps = sys.argv[1], int(sys.argv[2])
    total = 0
    if op in ("split", "replace", "contains", "upper", "lower"):
        words = [f"w{(i * 7919) % 5000}" for i in range(100000)]
        csv_text = ",".join(words)
        lf_text = "\n".join(words)
        if op == "split":
            out = []
            for _ in range(reps):
                out = csv_text.split(",")
            print(len(out), out[0], out[-1])
        elif op == "replace":
            s = ""
            for _ in range(reps):
                s = lf_text.replace("w42", "longer42")
            print(len(s), s[:8])
        elif op == "contains":
            hit = 0
            for _ in range(reps):
                if "w4999\nw" in lf_text:
                    hit += 1
                if "zzqq" in lf_text:
                    hit += 100
            print(hit)
        elif op == "upper":
            s = ""
            for _ in range(reps):
                s = lf_text.upper()
            print(len(s), s[:8])
        else:
            s = lf_text.upper()
            for _ in range(reps):
                s = s.lower()
            print(len(s), s[:8])
        return 0
    if op == "join":
        pieces = [f"piece-{i % 997};" for i in range(20000)]
        s = ""
        for _ in range(reps):
            s = ",".join(pieces)
        print(len(s), s[:8])
        return 0
    if op in ("trim", "starts", "ends"):
        lines = [f"  key{i % 5000} = value  " for i in range(50000)]
        for _ in range(reps):
            if op == "trim":
                for x in lines:
                    total += len(x.strip())
            elif op == "starts":
                for x in lines:
                    if x.startswith("  key42"):
                        total += 1
            else:
                for x in lines:
                    if x.endswith("value  "):
                        total += 1
        print(total)
        return 0
    if op == "index_of":
        xs = [f"key{i}" for i in range(100000)]
        for _ in range(reps):
            total += xs.index("key99999")
            try:
                total += xs.index("absent")
            except ValueError:
                total += -1
        print(total)
        return 0
    if op in ("copy", "take", "drop", "reverse"):
        big = list(range(100000))
        out = []
        for _ in range(reps):
            if op == "copy":
                out = big.copy()
            elif op == "take":
                out = big[:50000]
            elif op == "drop":
                out = big[50000:]
            else:
                out = big[::-1]
            total += len(out) + out[0] + out[-1]
        print(total, len(big), big[0], big[-1])
        return 0
    if op in ("count_by", "group_by"):
        words = [f"w{(i * 7919) % 5000}" for i in range(100000)]
        grouped = [[f"g{(i * 7919) % 500}", i] for i in range(100000)]
        if op == "count_by":
            om = Counter()
            for _ in range(reps):
                om = Counter(words)
            print(len(om), om["w42"])
        else:
            om = defaultdict(list)
            gf = lambda x: x[0]  # noqa: E731 -- same shape as
            # the NOD3 group_by(xs, f): key closure per element
            for _ in range(reps):
                om = defaultdict(list)
                for x in grouped:
                    om[gf(x)].append(x)
            print(len(om), len(om["g42"]))
        return 0
    print("unknown op")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
