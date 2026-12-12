from collections import Counter
for k, v in Counter("Red blue red GREEN blue red".lower().split()).items():
  print(f"{k}={v}")
