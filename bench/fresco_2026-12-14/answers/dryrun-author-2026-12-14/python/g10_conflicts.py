import sys
rows = []
for line in sys.stdin.read().splitlines():
    parts = line.split()
    if parts:
        rows.append((parts[0], int(parts[1]), int(parts[2])))
found = False
for i in range(len(rows)):
    for j in range(i + 1, len(rows)):
        if rows[i][1] < rows[j][2] and rows[j][1] < rows[i][2]:
            print(rows[i][0], rows[j][0])
            found = True
if not found:
    print("NONE")
