import sys
xs=[int(x) for x in sys.stdin.read().split()]
print(len(xs),sum(xs),min(xs) if xs else "none",max(xs) if xs else "none")
