#!/usr/bin/env python3
"""Sales CSV -> per-category report + JSON summary line.

Usage: task.py <sales.csv>
Columns: id,date,category,amount_cents,quantity,status
Only status == "paid" rows count. Money stays in integer cents.
"""
import csv
import json
import sys
from collections import defaultdict


def main() -> int:
    agg = defaultdict(lambda: [0, 0, 0, 0])  # orders, revenue, units, max
    with open(sys.argv[1], newline="", encoding="utf-8") as f:
        rows = csv.reader(f)
        next(rows)  # header
        for _id, _date, category, amount, quantity, status in rows:
            if status != "paid":
                continue
            cents = int(amount)
            a = agg[category]
            a[0] += 1
            a[1] += cents
            a[2] += int(quantity)
            if cents > a[3]:
                a[3] = cents
    ranked = sorted(agg.items(), key=lambda kv: (-kv[1][1], kv[0]))
    total = [0, 0, 0, 0]
    for category, (orders, revenue, units, peak) in ranked:
        print(f"{category}|{orders}|{revenue}|{units}|{peak}|{revenue // orders}")
        total[0] += orders
        total[1] += revenue
        total[2] += units
        total[3] = max(total[3], peak)
    orders, revenue, units, peak = total
    print(f"TOTAL|{orders}|{revenue}|{units}|{peak}|{revenue // orders}")
    print(json.dumps(
        {"categories": len(ranked), "orders": orders,
         "revenue_cents": revenue, "top": ranked[0][0]},
        separators=(",", ":")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
