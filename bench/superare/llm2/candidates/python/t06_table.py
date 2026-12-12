headers, rows = ["name", "score"], [["astra", 10], ["bo", 7], ["cy", 100]]
w = [max(len(str(r[i])) for r in [headers] + rows) for i in range(2)]
for r in [headers] + rows:
  print(" ".join(str(c).ljust(w[i]) for i, c in enumerate(r)).rstrip())
