open('notes.txt','w').write('alpha\nbeta\ngamma\n')
text=open('notes.txt').read()
print(len(text.splitlines()),len(text))
