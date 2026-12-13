import json, sys
with open(sys.argv[1]) as f:
    doc = json.load(f)
items = doc["items"]
print(len(items), sum(it["val"] for it in items), items[123]["name"])
