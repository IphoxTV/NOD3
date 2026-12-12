import sys
free=0
for line in sys.stdin:
    p=line.split()
    if not p: continue
    arr,name,svc=int(p[0]),p[1],int(p[2])
    start=max(arr,free);finish=start+svc;free=finish
    print(name,start,finish,start-arr)
