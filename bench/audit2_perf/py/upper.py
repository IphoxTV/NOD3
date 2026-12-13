import sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
s = "the quick brown fox jumps over the lazy dog 0123456789 " * n
u = s.upper()
print(len(u), u[:26], u[-26:])
