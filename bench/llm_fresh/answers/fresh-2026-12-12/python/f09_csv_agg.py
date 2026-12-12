```python
with open("sales.csv", "r") as f:
    lines = f.read().splitlines()

agg = {}
for line in lines[1:]:
    if not line:
        continue
    region, amount = line.rsplit(",", 1)
    amount = int(amount)
    if region in agg:
        total, count = agg[region]
        agg[region] = (total + amount, count + 1)
    else:
        agg[region] = (amount, 1)

for region, (total, count) in sorted(agg.items(), key=lambda x: (-x[1][0], x[0])):
    print(f"{region} {total} {count} {total // count}")
```
