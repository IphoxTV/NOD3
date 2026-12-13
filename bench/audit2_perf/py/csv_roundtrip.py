import csv, io, sys
with open(sys.argv[1], newline="") as f:
    rows = list(csv.reader(f))
total = sum(int(r[3]) for r in rows[1:])
buf = io.StringIO()
csv.writer(buf, lineterminator="\n").writerows(rows)
out = buf.getvalue().removesuffix("\n")  # match NOD3 to_csv: no trailing LF
print(len(rows), total, len(out))
