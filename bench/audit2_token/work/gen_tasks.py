#!/usr/bin/env python3
"""Author-side: reference Python solutions compute sealed expected
outputs for the 8 new fresh tasks. Declared non-independent."""
import json
from pathlib import Path

def g01(stdin):
    xs=[int(x) for x in stdin.split()]
    return f"{len(xs)} {sum(xs)} {min(xs) if xs else 'none'} {max(xs) if xs else 'none'}\n"
def g02(args,stdin):
    w=args[0].lower()
    return f"{sum(1 for t in stdin.split() if t.lower()==w)}\n"
def g03(fx):
    rows=[]
    for line in fx["scores.txt"].splitlines():
        if line.strip():
            n,s=line.split(); rows.append((n,int(s)))
    if not rows: return "none\n"
    rows.sort(key=lambda r:(-r[1],r[0]))
    return "".join(f"{n} {s}\n" for n,s in rows[:3])
def g04(stdin):
    m={}; dup=0
    for line in stdin.splitlines():
        if not line.strip() or line.startswith("#"): continue
        k,v=line.split("=",1)
        if k in m: dup+=1
        m[k]=v
    return "".join(f"{k}={m[k]}\n" for k in sorted(m))+f"duplicates {dup}\n"
def g05(fx):
    agg={}
    for o in json.loads(fx["orders.json"]):
        q,r=agg.get(o["item"],(0,0)); agg[o["item"]]=(q+o["qty"],r+o["qty"]*o["price"])
    if not agg: return "none\n"
    rows=sorted(agg.items(),key=lambda kv:(-kv[1][1],kv[0]))
    return "".join(f"{k} {q} {r}\n" for k,(q,r) in rows)
def g06(stdin):
    grid=[l for l in stdin.splitlines() if l]
    seen=set(); comps=0; largest=0
    for y,row in enumerate(grid):
        for x,c in enumerate(row):
            if c=="#" and (x,y) not in seen:
                comps+=1; stack=[(x,y)]; seen.add((x,y)); size=0
                while stack:
                    cx,cy=stack.pop(); size+=1
                    for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)):
                        nx,ny=cx+dx,cy+dy
                        if 0<=ny<len(grid) and 0<=nx<len(grid[ny]) and grid[ny][nx]=="#" and (nx,ny) not in seen:
                            seen.add((nx,ny)); stack.append((nx,ny))
                largest=max(largest,size)
    return f"{comps} {largest}\n"
def g07(stdin):
    tot={}
    for line in stdin.splitlines():
        if not line.strip(): continue
        u,s,e=line.split()
        sm=int(s[:2])*60+int(s[3:]); em=int(e[:2])*60+int(e[3:])
        tot[u]=tot.get(u,0)+(em-sm)
    if not tot: return "none\n"
    rows=sorted(tot.items(),key=lambda kv:(-kv[1],kv[0]))
    return "".join(f"{u} {m}\n" for u,m in rows)
def g08(stdin):
    toks=stdin.split(); st=[]
    try:
        if not toks: raise ValueError
        for t in toks:
            if t in "+-*/":
                b=st.pop(); a=st.pop()
                st.append({"+":a+b,"-":a-b,"*":a*b,"/":a//b}[t])
            else:
                st.append(int(t))
        if len(st)!=1: raise ValueError
        return f"{st[0]}\n"
    except Exception:
        return "error\n"

TASKS=[
 ("g01_stats","easy","Read all of stdin: integers separated by whitespace (possibly none, possibly negative). Print one line 'count sum min max'. If there are no integers print '0 0 none none'. Example: input '3 -1 4' prints '3 6 -1 4'.",
  [dict(stdin="3 -1 4\n"),dict(stdin=""),dict(stdin="7\n7\n-2\n")], lambda c:g01(c.get("stdin",""))),
 ("g02_word_count","easy","The first command-line argument is a word. Read all of stdin as text, split it into whitespace-separated tokens, and print how many tokens equal the word, ignoring letter case. Punctuation is part of a token, so 'cat,' does not equal 'cat'. Example: argument 'cat' and input 'Cat dog cat CAT' prints '3'.",
  [dict(args=["cat"],stdin="Cat dog cat CAT\n"),dict(args=["x"],stdin=""),dict(args=["go"],stdin="go, go GO stop\n")], lambda c:g02(c["args"],c.get("stdin",""))),
 ("g03_top_scores","medium","Read the file scores.txt in the working directory. Each non-empty line is 'name score' (name has no spaces, score is an integer, possibly negative). Print the top 3 entries as 'name score', ordered by score descending, ties by name ascending. Print fewer lines if there are fewer entries. If the file has no entries, print 'none'. Example: lines 'ana 7', 'bob 9', 'cy 9', 'di 1' print 'bob 9', 'cy 9', 'ana 7'.",
  [dict(fixtures={"scores.txt":"ana 7\nbob 9\ncy 9\ndi 1\n"}),dict(fixtures={"scores.txt":""}),dict(fixtures={"scores.txt":"zed -3\namy -3\n"})], lambda c:g03(c["fixtures"])),
 ("g04_config_merge","medium","Read stdin lines of the form 'key=value'. Ignore empty lines and lines starting with '#'. The key is the text before the first '='; the value is everything after it (it may contain '='). If a key repeats, the last value wins. Print each final 'key=value' on its own line, sorted by key ascending, then a final line 'duplicates N' where N is how many lines overwrote an earlier key. Example: input lines 'b=2', 'a=1', 'b=3' print 'a=1', 'b=3', 'duplicates 1'.",
  [dict(stdin="b=2\na=1\nb=3\n"),dict(stdin="# comment\n\nx=a=b\n"),dict(stdin="")], lambda c:g04(c.get("stdin",""))),
 ("g05_orders_json","medium","Read the file orders.json in the working directory. It contains a JSON list of objects {\"item\": string, \"qty\": integer, \"price\": integer}. Aggregate per item: total quantity and total revenue (sum of qty*price). Print one line 'item qty revenue' per item, ordered by revenue descending, ties by item ascending. If the list is empty, print 'none'. Example: [{\"item\":\"pen\",\"qty\":2,\"price\":3},{\"item\":\"pen\",\"qty\":1,\"price\":3},{\"item\":\"mug\",\"qty\":1,\"price\":10}] prints 'mug 1 10' then 'pen 3 9'.",
  [dict(fixtures={"orders.json":'[{"item":"pen","qty":2,"price":3},{"item":"pen","qty":1,"price":3},{"item":"mug","qty":1,"price":10}]'}),
   dict(fixtures={"orders.json":"[]"}),
   dict(fixtures={"orders.json":'[{"item":"b","qty":1,"price":5},{"item":"a","qty":5,"price":1}]'})], lambda c:g05(c["fixtures"])),
 ("g06_grid_components","hard","Read stdin as a rectangular grid of characters '#' and '.' (one row per line, all rows the same length; possibly no rows). Count the connected components of '#' cells using 4-connectivity (up/down/left/right, not diagonals) and find the size of the largest component. Print one line 'components largest'. If there is no '#', print '0 0'. Example: rows '#.#', '###', '..#' print '1 6'.",
  [dict(stdin="#.#\n###\n..#\n"),dict(stdin="...\n...\n"),dict(stdin="#..\n.#.\n..#\n")], lambda c:g06(c.get("stdin",""))),
 ("g07_sessions","hard","Read stdin lines of the form 'user HH:MM HH:MM' (start and end on the same day, end after start). For each user, sum the session lengths in minutes. Print one line 'user minutes' per user, ordered by minutes descending, ties by user ascending. If there are no lines, print 'none'. Example: lines 'ana 09:00 10:30' and 'ana 11:00 11:15' and 'bob 08:00 08:45' print 'ana 105' then 'bob 45'.",
  [dict(stdin="ana 09:00 10:30\nana 11:00 11:15\nbob 08:00 08:45\n"),dict(stdin=""),dict(stdin="cy 23:00 23:59\namy 00:00 00:59\n")], lambda c:g07(c.get("stdin",""))),
 ("g08_rpn","hardest","Read one line from stdin: whitespace-separated tokens forming a Reverse Polish Notation expression. Tokens are integers (possibly negative) or one of the operators + - * /. Division is floor division (rounding toward negative infinity, so -7 / 2 = -4). Print the single integer result. Print 'error' instead if the input is empty, a token is neither an integer nor an operator, an operator has fewer than two operands, division by zero occurs, or the final stack does not contain exactly one value. Always exit with code 0. Example: input '3 4 + 5 *' prints '35'; input '3 +' prints 'error'.",
  [dict(stdin="3 4 + 5 *\n"),dict(stdin="-7 2 /\n"),dict(stdin="3 0 /\n"),dict(stdin="3 4\n")], lambda c:g08(c.get("stdin",""))),
]

out={"note":"SEALED: never show this file (fixtures/expected) to the model under test. Prompts in prompts/ are generated from 'statement' only. Verify with score.py --verify-seal (MANIFEST.sha256).",
 "sealed":"2026-12-13","protocol":"audit2_token fresh v1, core L0 4345B",
 "tasks":[]}
for tid,diff,stmt,cases,fn in TASKS:
    sealed=[]
    for c in cases:
        sc=dict(c); sc["expected_stdout"]=fn(c); sc["expected_exit"]=0; sealed.append(sc)
    out["tasks"].append({"id":tid,"difficulty":diff,"statement":stmt,"cases":sealed})
    print(tid,[s["expected_stdout"] for s in sealed])
dest=Path(__file__).resolve().parents[1]/"fresh"/"tasks.json"
dest.write_text(json.dumps(out,indent=1)+"\n")
print("wrote",dest)
