function build(d, v) {
  if (d === 0) return [v, null, null];
  return [v, build(d - 1, (v * 2 + 1) % 1000),
             build(d - 1, (v * 2 + 2) % 1000)];
}
function walk(node, visit) {
  if (node === null) return 0;
  visit();
  return node[0] + walk(node[1], visit) + walk(node[2], visit);
}
const d = process.argv[2] ? +process.argv[2] : 17;
const tree = build(d, 1);
let visits = 0;
console.log(walk(tree, () => { visits++; }), visits);
