entries = []

while True:
    try:
        line = input()
    except EOFError:
        break
    line = line.strip()
    if not line:
        continue
    parts = line.split()
    if len(parts) != 3:
        continue
    name, start, end = parts
    entries.append((name, int(start), int(end)))

found = False
for i in range(len(entries)):
    name1, start1, end1 = entries[i]
    for j in range(i + 1, len(entries)):
        name2, start2, end2 = entries[j]
        if start1 < end2 and start2 < end1:
            print(name1, name2)
            found = True

if not found:
    print("NONE")
