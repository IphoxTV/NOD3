import sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 100000
m = {}
distinct = n // 5
for i in range(n):
    k = "user_" + str(i % distinct)
    m[k] = m.get(k, 0) + 1
total = sum(m["user_" + str(i)] for i in range(distinct))
print(len(m), m["user_123"], total)
