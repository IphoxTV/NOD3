import sys
total=0;invalid=0
for a in sys.argv[1:]:
    try: total+=int(a)
    except ValueError: invalid+=1
print(total,invalid)
