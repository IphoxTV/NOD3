total=100
def counter(x):
    global total;total+=x;return total
counter(1);counter(2);last=counter(3)
squares=list(map(lambda x:x*x,[1,2,3,4]))
evens=list(filter(lambda x:x%2==0,squares))
print(last,sum(squares),len(evens))
