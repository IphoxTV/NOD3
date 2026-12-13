import sys
m={}; dup=0
for line in sys.stdin.read().splitlines():
    if not line.strip() or line.startswith("#"): continue
    k,v=line.split("=",1)
    if k in m: dup+=1
    m[k]=v
for k in sorted(m): print(f"{k}={m[k]}")
print("duplicates",dup)
