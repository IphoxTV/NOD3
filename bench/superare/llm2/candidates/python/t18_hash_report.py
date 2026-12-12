import base64, hashlib
print("b64=" + base64.b64encode(b"hello nod3").decode())
print("sha=" + hashlib.sha256(b"nod3").hexdigest()[:16])
