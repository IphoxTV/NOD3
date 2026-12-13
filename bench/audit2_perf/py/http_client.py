import sys, urllib.request
base = sys.argv[1]
m = int(sys.argv[2]) if len(sys.argv) > 2 else 200
total = 0
for _ in range(m):
    with urllib.request.urlopen(base + "/data", timeout=5) as resp:
        total += resp.status + len(resp.read())
print(m, total)
