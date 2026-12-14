import sys

def key(v):
    core, dash, pre = v.partition("-")
    nums = tuple(int(x) for x in core.split("."))
    if not dash:
        return (nums, 1, ())
    ids = []
    for p in pre.split("."):
        if p.isdigit():
            ids.append((0, int(p), ""))
        else:
            ids.append((1, 0, p))
    return (nums, 0, tuple(ids))

versions = [l.strip() for l in sys.stdin.read().splitlines() if l.strip()]
for v in sorted(versions, key=key):
    print(v)
