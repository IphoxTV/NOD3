import sys
cfg={}
for line in open("config.txt"):
    t=line.strip()
    if not t or t.startswith("#") or "=" not in t: continue
    k,v=t.split("=",1);cfg[k.strip()]=v.strip()
for k in sys.argv[1:]: print(f"{k}={cfg.get(k,'<missing>')}")
