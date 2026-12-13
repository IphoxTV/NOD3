import sys
from collections import deque

def main():
    grid = [line.rstrip('\n').rstrip('\r') for line in sys.stdin]
    # Remove possible trailing empty lines? Spec: one row per line; empty lines are not valid rows except no rows.
    # Keep as is, but drop trailing empty lines caused by final newline handling already.
    while grid and grid[-1] == '':
        grid.pop()
    if not grid:
        print('0 0')
        return
    rows = len(grid)
    cols = len(grid[0]) if rows else 0
    visited = [[False] * cols for _ in range(rows)]
    components = 0
    largest = 0
    for r in range(rows):
        for c in range(cols):
            if grid[r][c] == '#' and not visited[r][c]:
                components += 1
                size = 0
                dq = deque()
                dq.append((r, c))
                visited[r][c] = True
                while dq:
                    x, y = dq.popleft()
                    size += 1
                    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < rows and 0 <= ny < cols and not visited[nx][ny] and grid[nx][ny] == '#':
                            visited[nx][ny] = True
                            dq.append((nx, ny))
                if size > largest:
                    largest = size
    print(f'{components} {largest}')

if __name__ == '__main__':
    main()
