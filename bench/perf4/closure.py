import sys
def apply(f, n):
    a = 0; i = 0
    while i < n:
        a = a + f(i); i = i + 1
    return a
n = int(sys.argv[1]); k = 1
f = lambda x: x + k
print(apply(f, n))
