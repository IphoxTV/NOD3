import sys
from collections import Counter
n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
text = "INFO worker-3 request ok path=/api/users status=200 ms=12\n" * n
ws = text.split()
c = Counter(ws)
print(len(ws), len(c), c["INFO"], c["status=200"])
