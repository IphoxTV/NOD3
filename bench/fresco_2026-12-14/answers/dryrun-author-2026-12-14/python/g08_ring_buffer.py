import sys
cap = int(sys.argv[1])
buf = []
for line in sys.stdin.read().splitlines():
    parts = line.split()
    if not parts:
        continue
    if parts[0] == "PUSH":
        if len(buf) == cap:
            buf.pop(0)
        buf.append(int(parts[1]))
    elif parts[0] == "POP":
        print(buf.pop(0) if buf else "EMPTY")
    elif parts[0] == "PEEK":
        print(buf[0] if buf else "EMPTY")
print("ITEMS", " ".join(str(x) for x in buf) if buf else "-")
