```python
import sys

pairs = {')': '(', ']': '[', '}': '{'}
opens = set('([{')

for line in sys.stdin:
    line = line.rstrip('\n')
    stack = []
    error = None
    for i, ch in enumerate(line, 1):
        if ch in opens:
            stack.append(ch)
        elif ch in pairs:
            if not stack or stack[-1] != pairs[ch]:
                error = i
                break
            stack.pop()
    if error is not None:
        print(f'error {error}')
    elif stack:
        print(f'unclosed {len(stack)}')
    else:
        print('ok')
```
