// Node has no stdlib CSV: hand split/join, valid only for the
// unquoted input this bench generates (declared confine).
const fs = require("fs");
const text = fs.readFileSync(process.argv[2], "utf8");
const rows = text.replace(/\n$/, "").split("\n").map(l => l.split(","));
let total = 0;
for (let i = 1; i < rows.length; i++) total += +rows[i][3];
const out = rows.map(r => r.join(",")).join("\n");
console.log(rows.length, total, out.length);
