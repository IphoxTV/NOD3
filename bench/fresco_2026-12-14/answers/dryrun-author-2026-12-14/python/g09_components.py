import sys
toks = sys.stdin.read().split()
if not toks:
    print("EMPTY")
else:
    n = int(toks[0])
    parent = list(range(n))
    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    rest = [int(t) for t in toks[1:]]
    for i in range(0, len(rest) - 1, 2):
        ra, rb = find(rest[i]), find(rest[i + 1])
        if ra != rb:
            parent[ra] = rb
    sizes = {}
    for x in range(n):
        r = find(x)
        sizes[r] = sizes.get(r, 0) + 1
    print(" ".join(str(s) for s in sorted(sizes.values(), reverse=True))
          if n else "EMPTY")
