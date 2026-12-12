import sys
w=int(sys.argv[1]);words=sys.stdin.read().split();line=""
for word in words:
    if not line: line=word
    elif len(line)+1+len(word)<=w: line+=" "+word
    else: print(line);line=word
if line: print(line)
