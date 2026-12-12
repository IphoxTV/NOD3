items = [["pen", 3], ["book", 12], ["lamp", 30], ["cup", 8]]
for name, price in sorted(items, key=lambda r: r[1], reverse=True)[:2]:
  print(name, price)
