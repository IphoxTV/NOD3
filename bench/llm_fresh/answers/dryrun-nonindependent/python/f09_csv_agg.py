agg={}
lines=open("sales.csv").read().splitlines()[1:]
for line in lines:
    if not line.strip(): continue
    region,amount=line.split(",")
    t,c=agg.get(region,(0,0));agg[region]=(t+int(amount),c+1)
for region,(t,c) in sorted(agg.items(),key=lambda kv:(-kv[1][0],kv[0])):
    print(region,t,c,t//c)
