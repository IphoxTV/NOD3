```python
import sys

def main():
    intervals = []
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) < 2:
            continue
        start = int(parts[0])
        end = int(parts[1])
        intervals.append((start, end))
    if not intervals:
        print("none")
        return
    intervals.sort()
    merged = []
    cur_start, cur_end = intervals[0]
    for start, end in intervals[1:]:
        if start <= cur_end + 1:
            if end > cur_end:
                cur_end = end
        else:
            merged.append((cur_start, cur_end))
            cur_start, cur_end = start, end
    merged.append((cur_start, cur_end))
    for start, end in merged:
        print(f"{start} {end}")

if __name__ == "__main__":
    main()
```
