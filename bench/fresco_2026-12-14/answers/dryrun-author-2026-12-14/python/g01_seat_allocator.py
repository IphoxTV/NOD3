import sys
cap = int(sys.argv[1])
for line in sys.stdin.read().splitlines():
    parts = line.split()
    if not parts:
        continue
    name, size = parts[0], int(parts[1])
    if size <= cap:
        cap -= size
        print("SEATED", name)
    else:
        print("WAIT", name)
print("REMAINING", cap)
