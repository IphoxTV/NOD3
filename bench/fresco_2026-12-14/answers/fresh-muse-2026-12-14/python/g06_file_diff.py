def read_lines(path):
    with open(path, "r", encoding="utf-8") as f:
        return {
            line
            for raw in f
            if (line := raw.removesuffix("\n").removesuffix("\r"))
        }


a = read_lines("a.txt")
b = read_lines("b.txt")
a_only = sorted(a - b)
b_only = sorted(b - a)
common = a & b

print(f"A_ONLY {len(a_only)}")
for line in a_only:
    print(f"- {line}")
print(f"B_ONLY {len(b_only)}")
for line in b_only:
    print(f"+ {line}")
print(f"COMMON {len(common)}")
