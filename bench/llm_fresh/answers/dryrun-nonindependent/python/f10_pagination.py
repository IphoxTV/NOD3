import sys
total,per,page=map(int,sys.argv[1:4])
pages=(total+per-1)//per if total else 0
if total>0 and page>pages:
    print("error page");sys.exit(2)
print("pages",pages)
if total==0: print("items none")
else: print(f"items {(page-1)*per+1}-{min(page*per,total)}")
print("prev","yes" if page>1 else "no")
print("next","yes" if page<pages else "no")
