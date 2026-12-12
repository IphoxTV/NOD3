import sys
rows=[[int(x) for x in line.split()] for line in sys.stdin if line.split()]
print("rows",*[sum(r) for r in rows])
print("cols",*[sum(c) for c in zip(*rows)])
bv=rows[0][0];br=bc=1
for i,r in enumerate(rows):
    for j,v in enumerate(r):
        if v>bv: bv,br,bc=v,i+1,j+1
print("max",bv,br,bc)
