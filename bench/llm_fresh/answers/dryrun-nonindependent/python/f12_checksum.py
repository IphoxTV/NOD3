data=open("note.txt","rb").read()
h=2166136261
for b in data: h=((h^b)*16777619)%4294967296
print("bytes",len(data))
print("fnv1a32",h)
