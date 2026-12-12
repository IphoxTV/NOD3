import sys
t, ops = 0, 0
for x in range(100000):
  ops += 1
  if ops > 1000: sys.exit(2)
  t += 1
print(t)
