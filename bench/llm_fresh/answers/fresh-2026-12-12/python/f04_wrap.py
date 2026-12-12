```python
import sys

def main():
    width = int(sys.argv[1])
    words = sys.stdin.read().split()
    lines = []
    current = ""
    for word in words:
        if not current:
            current = word
        elif len(current) + 1 + len(word) <= width:
            current += " " + word
        else:
            lines.append(current)
            current = word
    if current:
        lines.append(current)
    if lines:
        sys.stdout.write("\n".join(lines) + "\n")

if __name__ == "__main__":
    main()
```
