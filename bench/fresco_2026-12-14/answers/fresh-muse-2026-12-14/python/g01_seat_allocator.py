import sys

def main():
    capacity = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    remaining = capacity
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        name, size = line.split()
        size = int(size)
        if size <= remaining:
            remaining -= size
            print(f"SEATED {name}")
        else:
            print(f"WAIT {name}")
    print(f"REMAINING {remaining}")

if __name__ == "__main__":
    main()
