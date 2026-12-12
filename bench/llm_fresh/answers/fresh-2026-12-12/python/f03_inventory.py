```python
with open("inventory.txt") as f:
    items = []
    for line in f:
        line = line.strip()
        if not line:
            continue
        name, qty, threshold = line.split()
        qty = int(qty)
        threshold = int(threshold)
        if qty < threshold:
            items.append((name, threshold - qty))
items.sort(key=lambda x: (-x[1], x[0]))
for name, deficit in items:
    print(name, deficit)
print("total", sum(deficit for _, deficit in items))
```
