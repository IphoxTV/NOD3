import sys
sys.setrecursionlimit(10000)
def build(d, v):
    if d == 0:
        return [v, None, None]
    return [v, build(d - 1, (v * 2 + 1) % 1000),
               build(d - 1, (v * 2 + 2) % 1000)]
def walk(node, visit):
    if node is None:
        return 0
    visit()
    return node[0] + walk(node[1], visit) + walk(node[2], visit)
d = int(sys.argv[1]) if len(sys.argv) > 1 else 17
tree = build(d, 1)
visits = 0
def visit():
    global visits
    visits += 1
print(walk(tree, visit), visits)
