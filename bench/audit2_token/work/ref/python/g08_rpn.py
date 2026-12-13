import sys
toks=sys.stdin.read().split(); st=[]
try:
    if not toks: raise ValueError
    for t in toks:
        if t in "+-*/":
            b=st.pop(); a=st.pop()
            st.append({"+":a+b,"-":a-b,"*":a*b,"/":a//b}[t])
        else: st.append(int(t))
    if len(st)!=1: raise ValueError
    print(st[0])
except Exception:
    print("error")
