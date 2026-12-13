// node:sqlite (Node 24, experimental): prepared statement loop in
// one transaction, the direct analogue of the NOD3 std/sqlite loop.
const {DatabaseSync} = require("node:sqlite");
const n = process.argv[2] ? +process.argv[2] : 20000;
const db = new DatabaseSync(":memory:");
db.exec("CREATE TABLE t(id INTEGER, grp INTEGER, val INTEGER, name TEXT)");
const ins = db.prepare("INSERT INTO t VALUES (?,?,?,?)");
let x = 12345;
db.exec("BEGIN");
for (let i = 0; i < n; i++) {
  x = (x * 1664525 + 1013904223) % 2147483648;
  ins.run(i, i % 20, x % 1000, "item-" + i);
}
db.exec("COMMIT");
for (const r of db.prepare(
    "SELECT grp, COUNT(*) AS c, SUM(val) AS s FROM t GROUP BY grp ORDER BY grp").all())
  console.log(`${r.grp}|${r.c}|${r.s}`);
