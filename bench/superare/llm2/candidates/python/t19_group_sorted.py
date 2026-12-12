from collections import Counter
rows = [["b",1],["a",2],["b",3],["c",4],["a",5]]
counts = Counter(r[0] for r in rows)
for k in sorted(counts): print(k, counts[k])
