const n = process.argv[2] ? +process.argv[2] : 20000;
const s = "the quick brown fox jumps over the lazy dog 0123456789 ".repeat(n);
const u = s.toUpperCase();
console.log(u.length, u.slice(0, 26), u.slice(-26));
