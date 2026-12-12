```python
import sys

def main():
    rows = []
    for line in sys.stdin:
        line = line.strip()
        if line:
            rows.append([int(x) for x in line.split()])
    row_sums = [sum(r) for r in rows]
    col_sums = [sum(rows[i][j] for i in range(len(rows))) for j in range(len(rows[0]))]
    max_v = rows[0][0]
    max_r = 1
    max_c = 1
    for i, row in enumerate(rows):
        for j, v in enumerate(row):
            if v > max_v:
                max_v = v
                max_r = i + 1
                max_c = j + 1
    print("rows", *row_sums)
    print("cols", *col_sums)
    print("max", max_v, max_r, max_c)

if __name__ == "__main__":
    main()
```
