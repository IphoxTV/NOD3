import sys,json
thr=int(sys.argv[1])
rows=[r for r in json.load(open("data.json")) if r["active"] and r["score"]>=thr]
rows.sort(key=lambda r:(-r["score"],r["name"]))
if not rows: print("none")
for r in rows: print(r["name"],int(r["score"]))
