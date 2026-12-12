import sys
total = bad = 0
for a in sys.argv[1:]:
  try: total += int(a)
  except ValueError: bad += 1
print(total, bad)
