import sys
grid=[l for l in sys.stdin.read().splitlines() if l]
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
print(comps,largest)
