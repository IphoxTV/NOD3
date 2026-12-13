import sys
tot={}
for line in sys.stdin.read().splitlines():
    if not line.strip(): continue
    u,s,e=line.split()
    tot[u]=tot.get(u,0)+(int(e[:2])*60+int(e[3:]))-(int(s[:2])*60+int(s[3:]))
if not tot: print("none")
else:
    for u,m in sorted(tot.items(),key=lambda kv:(-kv[1],kv[0])): print(u,m)
