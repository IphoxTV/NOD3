import json, sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
items = []
x = 12345
for i in range(n):
    x = (x * 1664525 + 1013904223) % 2147483648
    items.append({"id": i, "name": "item-" + str(i),
                  "val": x % 1000, "ok": True})
out = json.dumps({"items": items}, separators=(",", ":"))
print(len(out), out[:40], out[-40:])
