import sys
from collections import deque

def main():
    capacity = int(sys.argv[1])
    buf = deque()
    for line in sys.stdin:
        parts = line.split()
        if not parts:
            continue
        cmd = parts[0]
        if cmd == "PUSH":
            if len(buf) >= capacity:
                buf.popleft()
            buf.append(int(parts[1]))
        elif cmd == "POP":
            if buf:
                print(buf.popleft())
            else:
                print("EMPTY")
        elif cmd == "PEEK":
            if buf:
                print(buf[0])
            else:
                print("EMPTY")
    if buf:
        print("ITEMS " + " ".join(str(x) for x in buf))
    else:
        print("ITEMS -")

if __name__ == "__main__":
    main()
