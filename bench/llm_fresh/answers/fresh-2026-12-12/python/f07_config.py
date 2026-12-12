```python
import sys

def main():
    config = {}
    try:
        with open("config.txt", "r", encoding="utf-8") as f:
            for line in f:
                stripped = line.strip()
                if not stripped or stripped.startswith("#") or "=" not in stripped:
                    continue
                key, value = stripped.split("=", 1)
                config[key.strip()] = value.strip()
    except FileNotFoundError:
        pass
    for key in sys.argv[1:]:
        if key in config:
            print(f"{key}={config[key]}")
        else:
            print(f"{key}=<missing>")

if __name__ == "__main__":
    main()
```
