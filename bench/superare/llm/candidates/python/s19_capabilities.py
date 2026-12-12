import os
def allowed(path,root):
    p=os.path.normpath(path)
    return p==root or p.startswith(root+os.sep)
def read(path):
    if not allowed(path,'data'): return None,'capability_denied'
    return open(path).read(),None
text,err=read('data/in.txt')
print(text.rstrip('\n'))
_,err=read('../secret.txt')
print(err)
os.makedirs('out',exist_ok=True)
open('out/result.txt','w').write('done')
