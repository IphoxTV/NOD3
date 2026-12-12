import csv,io
rows=list(csv.reader(io.StringIO('name,score\nAstra,10\nBorin,7')))
print(len(rows)-1,sum(int(r[1]) for r in rows[1:]))
