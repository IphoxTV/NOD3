import sys
pairs={")":"(","]":"[","}":"{"}
for line in sys.stdin.read().splitlines():
    stack=[];res="ok"
    for i,c in enumerate(line,1):
        if c in "([{": stack.append(c)
        elif c in pairs:
            if not stack or stack[-1]!=pairs[c]: res=f"error {i}";break
            stack.pop()
    else:
        if stack: res=f"unclosed {len(stack)}"
    print(res)
