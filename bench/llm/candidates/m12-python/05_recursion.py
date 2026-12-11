def fib(n):
    return n if n <= 1 else fib(n - 1) + fib(n - 2)

def factorial(n):
    return 1 if n <= 1 else n * factorial(n - 1)

print(fib(15), factorial(10))
