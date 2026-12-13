const n = process.argv[2] ? +process.argv[2] : 30000;
const rows = [];
let x = 12345;
for (let i = 0; i < n; i++) {
  x = (x * 1664525 + 1013904223) % 2147483648;
  rows.push({id: i, grp: i % 50, val: x % 1000, name: "item" + (i % 5000)});
}
const srt = rows.filter(r => r.val >= 900).sort((a, b) => b.val - a.val);
console.log(srt.length, srt.reduce((s, r) => s + r.val, 0),
  srt[0].id, srt[0].val, srt[srt.length - 1].id, srt[srt.length - 1].val);
