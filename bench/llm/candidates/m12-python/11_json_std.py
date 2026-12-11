import json
doc = json.loads('{"name":"Astra","scores":[10,7,13],"active":true}')
total = sum(doc["scores"])
print(doc["name"], total, str(doc["active"]).lower())
print(json.dumps({"total": total, "count": len(doc["scores"])}, separators=(",", ":")))
