import sys

def main():
    free = 0
    out = []
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        arrival_s, name, service_s = line.split()
        arrival = int(arrival_s)
        service = int(service_s)
        start = max(arrival, free)
        finish = start + service
        wait = start - arrival
        out.append(f"{name} {start} {finish} {wait}")
        free = finish
    if out:
        sys.stdout.write("\n".join(out) + "\n")

if __name__ == "__main__":
    main()
