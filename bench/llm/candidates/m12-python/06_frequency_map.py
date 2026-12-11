counts = {}
best, best_count = "", 0
for w in "red blue red green blue red".split():
    counts[w] = counts.get(w, 0) + 1
    if counts[w] > best_count:
        best, best_count = w, counts[w]
print(best, best_count)
