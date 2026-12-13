import json
agg={}
for o in json.load(open("orders.json")):
    q,r=agg.get(o["item"],(0,0)); agg[o["item"]]=(q+o["qty"],r+o["qty"]*o["price"])
if not agg: print("none")
else:
    for k,(q,r) in sorted(agg.items(),key=lambda kv:(-kv[1][1],kv[0])): print(k,q,r)
