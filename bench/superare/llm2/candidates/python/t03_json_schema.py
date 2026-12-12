import json
data = json.loads('{"name":"astra","age":"3","x":1}')
schema = {"name": str, "age": int}
errors = []
for f, t in schema.items():
  if f not in data: errors.append(f"missing:{f}")
  elif not isinstance(data[f], t) or isinstance(data[f], bool):
    errors.append(f"type:{f}:{'str' if isinstance(data[f],str) else 'num'}")
for f in data:
  if f not in schema: errors.append(f"unknown:{f}")
print(str(not errors).lower(), ",".join(errors))
