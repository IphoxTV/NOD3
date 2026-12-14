def lines(name):
    with open(name) as f:
        return {l.rstrip("\n") for l in f if l.rstrip("\n") != ""}
a = lines("a.txt")
b = lines("b.txt")
only_a = sorted(a - b)
only_b = sorted(b - a)
print("A_ONLY", len(only_a))
for l in only_a:
    print("-", l)
print("B_ONLY", len(only_b))
for l in only_b:
    print("+", l)
print("COMMON", len(a & b))
