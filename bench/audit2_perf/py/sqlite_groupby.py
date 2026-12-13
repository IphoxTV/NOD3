import sqlite3, sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
db = sqlite3.connect(":memory:")
db.execute("CREATE TABLE t(id INTEGER, grp INTEGER, val INTEGER, name TEXT)")
rows = []
x = 12345
for i in range(n):
    x = (x * 1664525 + 1013904223) % 2147483648
    rows.append((i, i % 20, x % 1000, "item-" + str(i)))
# Idiomatic Python: executemany in one transaction (declared).
with db:
    db.executemany("INSERT INTO t VALUES (?,?,?,?)", rows)
for grp, c, s in db.execute(
        "SELECT grp, COUNT(*), SUM(val) FROM t GROUP BY grp ORDER BY grp"):
    print(f"{grp}|{c}|{s}")
