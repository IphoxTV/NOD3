import os
def read_allowed(path):
    root = os.path.abspath("data")
    full = os.path.abspath(path)
    if os.path.commonpath([root, full]) != root:
        return None, "capability_denied"
    with open(path) as f:
        return f.read(), None
content, err = read_allowed("data/notes.txt")
print("ok", len(content)) if err is None else print("error", err)
content, err = read_allowed("secret.txt")
print("ok", len(content)) if err is None else print("error", err)
