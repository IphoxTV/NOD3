def balanced(s):
    stack=[];pairs={')':'(',']':'[','}':'{'}
    for c in s:
        if c in '([{': stack.append(c)
        elif c in pairs:
            if not stack or stack.pop()!=pairs[c]: return False
    return not stack
print(str(balanced('({[a+b]})')).lower(),str(balanced('([)]')).lower())
