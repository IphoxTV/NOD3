data = {"name": "astra", "age": 3, "city": "roma"}
schema = {"name": str, "age": int, "city": str}
ok = all(f in data and isinstance(data[f], t) for f, t in schema.items())
print(str(ok).lower())
for k, v in data.items(): print(f"{k}={v}")
