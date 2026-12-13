import sys

def main():
    values = {}
    duplicates = 0
    for raw_line in sys.stdin:
        line = raw_line.rstrip("\n").rstrip("\r")
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        if key in values:
            duplicates += 1
        values[key] = value
    for key in sorted(values):
        print(f"{key}={values[key]}")
    print(f"duplicates {duplicates}")

if __name__ == "__main__":
    main()
