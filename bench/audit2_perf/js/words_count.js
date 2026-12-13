const n = process.argv[2] ? +process.argv[2] : 20000;
const text = "INFO worker-3 request ok path=/api/users status=200 ms=12\n".repeat(n);
const ws = text.split(/\s+/).filter(w => w.length > 0);
const c = new Map();
for (const w of ws) c.set(w, (c.get(w) || 0) + 1);
console.log(ws.length, c.size, c.get("INFO"), c.get("status=200"));
