def pal(s): return s==s[::-1]
print(str(pal('racecar')).lower(),str(pal('nod3')).lower(),sum(c in 'aeiou' for c in 'programming'))
