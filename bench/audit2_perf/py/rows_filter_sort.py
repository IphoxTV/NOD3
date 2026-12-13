import sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 30000
rows = []
x = 12345
for i in range(n):
    x = (x * 1664525 + 1013904223) % 2147483648
    rows.append({"id": i, "grp": i % 50, "val": x % 1000,
                 "name": "item" + str(i % 5000)})
big = [r for r in rows if r["val"] >= 900]
srt = sorted(big, key=lambda r: r["val"], reverse=True)
print(len(srt), sum(r["val"] for r in srt),
      srt[0]["id"], srt[0]["val"], srt[-1]["id"], srt[-1]["val"])
