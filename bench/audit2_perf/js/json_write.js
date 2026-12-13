const n = process.argv[2] ? +process.argv[2] : 20000;
const items = [];
let x = 12345;
for (let i = 0; i < n; i++) {
  x = (x * 1664525 + 1013904223) % 2147483648;
  items.push({id: i, name: "item-" + i, val: x % 1000, ok: true});
}
const out = JSON.stringify({items});
console.log(out.length, out.slice(0, 40), out.slice(-40));
