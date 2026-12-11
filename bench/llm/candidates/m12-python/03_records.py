team = [("Astra", 90, True), ("Borin", 70, False), ("Camila", 55, True)]
active = [p for p in team if p[2]]
best = max(active, key=lambda p: p[1])
print(best[0], sum(p[1] for p in active))
