rows = "name,score\nAstra,10\nBorin,7\nCamila,13".splitlines()[1:]
print(len(rows), sum(int(r.split(",")[1]) for r in rows))
