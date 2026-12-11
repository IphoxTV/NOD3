import sys
total = 0
for a in sys.argv[1:]:
    try:
        total += int(a)
    except ValueError:
        print("invalid")
        sys.exit(1)
print(total)
