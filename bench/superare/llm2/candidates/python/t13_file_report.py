from collections import Counter
open("notes.txt", "w").write("alpha beta\ngamma\nalpha\n")
ls = open("notes.txt").read().splitlines()
words = " ".join(ls).split()
print(len(ls), len(words))
for k, v in Counter(words).items(): print(f"{k}={v}")
