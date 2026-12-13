const fs = require("fs");
const doc = JSON.parse(fs.readFileSync(process.argv[2], "utf8"));
const items = doc.items;
console.log(items.length, items.reduce((s, it) => s + it.val, 0), items[123].name);
