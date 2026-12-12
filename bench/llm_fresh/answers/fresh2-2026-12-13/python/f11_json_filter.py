```python
import json
import sys

def main():
    threshold = int(sys.argv[1])
    with open("data.json", "r", encoding="utf-8") as f:
        data = json.load(f)

    result = [
        entry for entry in data
        if entry.get("active") and entry.get("score", 0) >= threshold
    ]
    result.sort(key=lambda e: (-e["score"], e["name"]))

    if not result:
        print("none")
    else:
        for entry in result:
            print(f"{entry['name']} {int(entry['score'])}")

if __name__ == "__main__":
    main()
```
