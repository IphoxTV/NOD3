import csv, io
rows = list(csv.reader(io.StringIO("city,sales\nroma,10\nmilano,7\nroma,5")))[1:]
tot = {}
for city, sales in rows: tot[city] = tot.get(city, 0) + int(sales)
for k, v in tot.items(): print(f"{k}={v}")
