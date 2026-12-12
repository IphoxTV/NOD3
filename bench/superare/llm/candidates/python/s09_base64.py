import base64
enc=base64.b64encode(b'hello nod3').decode()
print(enc)
print(base64.b64decode(enc).decode())
