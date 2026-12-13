const n = process.argv[2] ? +process.argv[2] : 50000;
const rows = [];
let x = 12345;
for (let i = 0; i < n; i++) {
  x = (x * 1664525 + 1013904223) % 2147483648;
  rows.push({id: i, grp: i % 50, val: x % 1000});
}
const srt = rows.sort((a, b) => (a.grp - b.grp) || (b.val - a.val));
let check = 0;
for (let i = 0; i < n; i++) check = (check + srt[i].id * (i % 97)) % 1000000007;
console.log(srt[0].id, srt[n - 1].id, check);
