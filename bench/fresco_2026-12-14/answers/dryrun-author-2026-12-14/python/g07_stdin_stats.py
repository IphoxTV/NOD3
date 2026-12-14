import sys
xs = sorted(int(t) for t in sys.stdin.read().split())
if not xs:
    print("EMPTY")
else:
    n = len(xs)
    med2 = xs[n // 2] * 2 if n % 2 else xs[n // 2 - 1] + xs[n // 2]
    print(n, xs[0], xs[-1], med2)
