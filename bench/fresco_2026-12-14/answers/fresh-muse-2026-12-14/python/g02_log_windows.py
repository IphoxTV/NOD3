import sys

def main():
    counts = {}
    for line in sys.stdin:
        if not line.strip():
            continue
        hour = line[:2]
        level = line[6:].split(" ", 1)[0]
        total, errors = counts.get(hour, (0, 0))
        total += 1
        if level == "ERROR":
            errors += 1
        counts[hour] = (total, errors)
    if not counts:
        print("EMPTY")
        return
    for hour in sorted(counts):
        total, errors = counts[hour]
        print(f"{hour} {total} {errors}")

if __name__ == "__main__":
    main()
