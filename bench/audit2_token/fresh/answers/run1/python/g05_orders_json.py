import json
from collections import defaultdict

with open("orders.json") as f:
    data = json.load(f)

if not data:
    print("none")
else:
    agg = defaultdict(lambda: [0, 0])
    for o in data:
        agg[o["item"]][0] += o["qty"]
        agg[o["item"]][1] += o["qty"] * o["price"]
    for item, (qty, revenue) in sorted(agg.items(), key=lambda x: (-x[1][1], x[0])):
        print(item, qty, revenue)
