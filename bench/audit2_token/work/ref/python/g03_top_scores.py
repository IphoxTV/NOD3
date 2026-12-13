rows=[]
for line in open("scores.txt"):
    if line.strip():
        n,s=line.split(); rows.append((n,int(s)))
if not rows: print("none")
else:
    for n,s in sorted(rows,key=lambda r:(-r[1],r[0]))[:3]: print(n,s)
