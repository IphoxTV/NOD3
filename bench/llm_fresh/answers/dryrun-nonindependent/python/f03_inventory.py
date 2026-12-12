rows=[]
for line in open("inventory.txt"):
    p=line.split()
    if len(p)==3 and int(p[1])<int(p[2]): rows.append((p[0],int(p[2])-int(p[1])))
rows.sort(key=lambda r:(-r[1],r[0]))
for n,d in rows: print(n,d)
print("total",sum(d for _,d in rows))
