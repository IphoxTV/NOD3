```python
with open("note.txt", "rb") as f:
    data = f.read()
h = 2166136261
for b in data:
    h = ((h ^ b) * 16777619) % 4294967296
print(f"bytes {len(data)}")
print(f"fnv1a32 {h}")
```
