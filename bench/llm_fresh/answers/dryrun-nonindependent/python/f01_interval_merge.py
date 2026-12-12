import sys
ivs=[]
for line in sys.stdin:
    p=line.split()
    if p: ivs.append((int(p[0]),int(p[1])))
ivs.sort()
out=[]
for s,e in ivs:
    if out and s<=out[-1][1]+1: out[-1]=(out[-1][0],max(out[-1][1],e))
    else: out.append((s,e))
if not out: print("none")
for s,e in out: print(s,e)
