import sys
from collections import deque

def main():
    lines = sys.stdin.read().splitlines()
    while lines and lines[-1] == "":
        lines.pop()
    if not lines:
        print(-1)
        return
    rows = len(lines)
    cols = max(len(row) for row in lines)
    grid = [row.ljust(cols, "#") for row in lines]
    start = None
    end = None
    for r in range(rows):
        for c in range(cols):
            if grid[r][c] == "S":
                start = (r, c)
            elif grid[r][c] == "E":
                end = (r, c)
    if start is None or end is None:
        print(-1)
        return
    dist = [[-1] * cols for _ in range(rows)]
    q = deque()
    q.append(start)
    dist[start[0]][start[1]] = 0
    while q:
        r, c = q.popleft()
        if (r, c) == end:
            print(dist[r][c])
            return
        for dr, dc in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            nr = r + dr
            nc = c + dc
            if 0 <= nr < rows and 0 <= nc < cols:
                if grid[nr][nc] != "#" and dist[nr][nc] == -1:
                    dist[nr][nc] = dist[r][c] + 1
                    q.append((nr, nc))
    print(-1)

if __name__ == "__main__":
    main()
