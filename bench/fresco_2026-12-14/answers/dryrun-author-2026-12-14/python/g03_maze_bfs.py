import sys
from collections import deque
grid = [r for r in sys.stdin.read().splitlines() if r != ""]
start = goal = None
for y, row in enumerate(grid):
    for x, c in enumerate(row):
        if c == "S":
            start = (x, y)
        if c == "E":
            goal = (x, y)
dist = {start: 0}
q = deque([start])
while q:
    x, y = q.popleft()
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nx, ny = x + dx, y + dy
        if 0 <= ny < len(grid) and 0 <= nx < len(grid[ny]) \
                and grid[ny][nx] != "#" and (nx, ny) not in dist:
            dist[(nx, ny)] = dist[(x, y)] + 1
            q.append((nx, ny))
print(dist.get(goal, -1))
