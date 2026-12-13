import sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 50000
rows = []
x = 12345
for i in range(n):
    x = (x * 1664525 + 1013904223) % 2147483648
    rows.append({"id": i, "grp": i % 50, "val": x % 1000})
# Idiomatic Python: tuple key, no comparator calls (declared advantage).
srt = sorted(rows, key=lambda r: (r["grp"], -r["val"]))
check = 0
for i, r in enumerate(srt):
    check = (check + r["id"] * (i % 97)) % 1000000007
print(srt[0]["id"], srt[-1]["id"], check)
