// Idiomatic Node fetch (undici): connections are pooled/kept alive
// by default, unlike urllib and std/http (declared confine).
(async () => {
  const base = process.argv[2];
  const m = process.argv[3] ? +process.argv[3] : 200;
  let total = 0;
  for (let i = 0; i < m; i++) {
    const resp = await fetch(base + "/data");
    total += resp.status + (await resp.text()).length;
  }
  console.log(m, total);
})();
