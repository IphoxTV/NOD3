import sys
import re

def main():
    try:
        line = sys.stdin.readline()
        if not line.strip():
            print("error")
            return
        stack = []
        for token in line.split():
            if token in ("+", "-", "*", "/"):
                if len(stack) < 2:
                    print("error")
                    return
                b = stack.pop()
                a = stack.pop()
                if token == "+":
                    stack.append(a + b)
                elif token == "-":
                    stack.append(a - b)
                elif token == "*":
                    stack.append(a * b)
                else:
                    if b == 0:
                        print("error")
                        return
                    stack.append(a // b)
            elif re.fullmatch(r"-?[0-9]+", token):
                stack.append(int(token))
            else:
                print("error")
                return
        if len(stack) != 1:
            print("error")
            return
        print(stack[0])
    except Exception:
        print("error")

if __name__ == "__main__":
    main()
