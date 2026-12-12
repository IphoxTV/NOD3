import json
root=json.loads('{"user":{"name":"astra","tags":["x","y"]},"n":42}')
print(root['user']['name'],root['user']['tags'][1],root['n'])
