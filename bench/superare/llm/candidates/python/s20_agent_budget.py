ops=0;total=0
for i in range(100000):
    ops+=1
    if ops>1000: raise SystemExit(2)
    total+=1
print(total)
