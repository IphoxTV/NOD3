import bisect
a=[1,3,5,7,9,11]
def search(t):
    i=bisect.bisect_left(a,t)
    return i if i<len(a) and a[i]==t else -1
print(search(7),search(8))
