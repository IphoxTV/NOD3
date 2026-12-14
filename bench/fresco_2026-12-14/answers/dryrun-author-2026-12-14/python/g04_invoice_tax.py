import sys
agg = {}
for line in sys.stdin.read().splitlines():
    if not line.strip():
        continue
    _item, qty, unit, bp = line.split(",")
    net = int(qty) * int(unit)
    bp = int(bp)
    tax = (net * bp + 5000) // 10000
    a = agg.setdefault(bp, [0, 0])
    a[0] += net
    a[1] += tax
tn = tt = 0
for bp in sorted(agg):
    net, tax = agg[bp]
    tn += net
    tt += tax
    print(bp, net, tax, net + tax)
print("TOTAL", tn, tt, tn + tt)
