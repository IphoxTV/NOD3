const n = process.argv[2] ? +process.argv[2] : 100000;
const m = new Map();
const distinct = Math.floor(n / 5);
for (let i = 0; i < n; i++) {
  const k = "user_" + (i % distinct);
  m.set(k, (m.get(k) || 0) + 1);
}
let total = 0;
for (let i = 0; i < distinct; i++) total += m.get("user_" + i);
console.log(m.size, m.get("user_123"), total);
