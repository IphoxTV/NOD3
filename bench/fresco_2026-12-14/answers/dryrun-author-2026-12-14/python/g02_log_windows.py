import sys
tot = {}
err = {}
for line in sys.stdin.read().splitlines():
    parts = line.split()
    if len(parts) < 2:
        continue
    hh = parts[0][:2]
    tot[hh] = tot.get(hh, 0) + 1
    if parts[1] == "ERROR":
        err[hh] = err.get(hh, 0) + 1
if not tot:
    print("EMPTY")
for hh in sorted(tot):
    print(hh, tot[hh], err.get(hh, 0))
