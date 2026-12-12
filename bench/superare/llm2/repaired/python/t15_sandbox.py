import os
def read(root, path):
  full = os.path.normpath(os.path.join(os.path.abspath(root), path))
  if not full.startswith(os.path.abspath(root)): return None, "capability_denied"
  return open(full).read(), None
text, _ = read("data", "in.txt")
print(text.strip())
_, err = read("data", "../secret.txt")
print(err)
os.makedirs("out", exist_ok=True)
open("out/result.txt", "w").write("done")
