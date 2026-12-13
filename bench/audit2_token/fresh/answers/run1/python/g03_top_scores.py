entries = []
with open("scores.txt") as f:
    for line in f:
        line = line.strip()
        if not line:
            continue
        name, score = line.split()
        entries.append((name, int(score)))

if not entries:
    print("none")
else:
    entries.sort(key=lambda e: (-e[1], e[0]))
    for name, score in entries[:3]:
        print(f"{name} {score}")
