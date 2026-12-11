import re
text = "order 4217 shipped in 3 days"
m = re.search(r"([0-9]+)", text)
print(m.group(0), m.group(1))
print(re.sub(r"[0-9]+", "#", text))
