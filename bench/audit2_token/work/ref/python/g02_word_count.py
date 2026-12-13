import sys
w=sys.argv[1].lower()
print(sum(1 for t in sys.stdin.read().split() if t.lower()==w))
