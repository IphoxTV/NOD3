a=[2,7,11,15,3,6]
for i in range(len(a)):
    for j in range(i+1,len(a)):
        if a[i]+a[j]==9: print(i,j);raise SystemExit
print(-1,-1)
