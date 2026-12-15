#!/usr/bin/env python3
"""Python twins of the app-shaped audit kernels (follow-up 7).

Same data, same rep counts as the NOD3 programs in this folder
(unique.n3, sorted_keys.n3, text_build.n3, record_field.n3,
app_shapes.n3); each kernel reports median ms of 5 runs with
perf_counter, data generation excluded. The idiomatic Python
form is used (dict.fromkeys, sorted, Counter, join, += build),
which is the bar the audit measured against.
"""
from __future__ import annotations

import statistics
import time
from collections import Counter, defaultdict
from functools import cmp_to_key


def bench(name, fn):
    ts = []
    out = None
    for _ in range(5):
        t0 = time.perf_counter()
        out = fn()
        ts.append((time.perf_counter() - t0) * 1000)
    print(f"{name} {statistics.median(ts):.1f} {out}")


def main():
    us = [f"key{(i * 7919) % 30000}" for i in range(100000)]
    un = [(i * 7919) % 30000 for i in range(100000)]
    bench("unique_str", lambda: [list(dict.fromkeys(us))
                                 for _ in range(10)][-1].__len__())
    bench("unique_num", lambda: [list(dict.fromkeys(un))
                                 for _ in range(10)][-1].__len__())
    m = {}
    for i in range(50000):
        m[f"key{(i * 7919) % 100000}"] = i
    bench("sorted_keys", lambda: [sorted(m) for _ in range(20)][-1][0])

    words = [f"w{(i * 7919) % 5000}" for i in range(100000)]
    lf = "\n".join(words)
    bench("join_str", lambda: [",".join(str(x) for x in words)
                               for _ in range(20)][-1].__len__())
    bench("lines", lambda: [lf.splitlines()
                            for _ in range(20)][-1].__len__())
    bench("upper", lambda: [lf.upper() for _ in range(20)][-1].__len__())

    class Row:
        __slots__ = ("id", "name", "score", "active")

        def __init__(self, i, n, sc, ac):
            self.id, self.name, self.score, self.active = i, n, sc, ac

    rows = [Row(i, f"n{i % 997}", i % 1000, True) for i in range(20000)]
    bench("record_field",
          lambda: sum(sum(r.score + r.id for r in rows)
                      for _ in range(100)))

    srows = [[(i * 2654435761) % 1000, f"name{i % 9973}", i]
             for i in range(50000)]

    def cmp(a, b):
        if a[0] != b[0]:
            return -1 if a[0] < b[0] else 1
        return -1 if a[1] < b[1] else (1 if a[1] > b[1] else 0)

    bench("sort_with_cmp", lambda: [sorted(srows, key=cmp_to_key(cmp))
                                    for _ in range(5)][-1][0][2])
    bench("sort_with_key", lambda: [sorted(srows,
                                           key=lambda a: (a[0], a[1]))
                                    for _ in range(5)][-1][0][2])
    bench("count_by", lambda: [Counter(words)
                               for _ in range(20)][-1]["w42"])
    grouped = [[f"g{(i * 7919) % 500}", i] for i in range(100000)]

    def group():
        out = None
        for _ in range(20):
            d = defaultdict(list)
            for x in grouped:
                d[x[0]].append(x)
            out = d
        return len(out["g42"])

    bench("group_by", group)
    m2 = {f"key{i}": i for i in range(20000)}
    bench("map_iter", lambda: sum(sum(m2[k] for k in m2)
                                  for _ in range(50)))
    a = {f"k{i}": i for i in range(10000)}
    b = {f"k{i + 5000}": i for i in range(10000)}
    bench("merge_maps", lambda: [{**a, **b}
                                 for _ in range(50)][-1].__len__())
    big = list(range(100000))

    def copy_take_drop():
        total = 0
        for _ in range(100):
            x = big.copy()
            y = big[:50000]
            z = big[50000:]
            total += len(x) + len(y) + len(z) + x[99999]
        return total

    bench("copy_take_drop", copy_take_drop)
    pieces = [f"piece-{i % 997};" for i in range(20000)]

    def concat():
        s = ""
        for _ in range(20):
            s = ""
            for p in pieces:
                s = s + p
        return len(s)

    bench("concat_build", concat)
    bench("join_build", lambda: ["".join(pieces)
                                 for _ in range(20)][-1].__len__())
    nums = [f"{i % 10000}.25" for i in range(20000)]
    bench("parse_num", lambda: sum(sum(float(s) for s in nums)
                                   for _ in range(20)))
    k = 3
    f = lambda x, y: x * k + y  # noqa: E731

    def closure2():
        total = 0
        for i in range(5000000):
            total += f(i % 1000, 7)
        return total

    bench("closure2", closure2)


if __name__ == "__main__":
    main()
