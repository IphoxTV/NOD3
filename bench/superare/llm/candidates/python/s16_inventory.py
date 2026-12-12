from dataclasses import dataclass
@dataclass
class Item:
    name:str;price:float;stock:int
items=[Item('pen',2.5,10),Item('book',12,3),Item('lamp',30,0)]
print(int(sum(i.price*i.stock for i in items)),max(items,key=lambda i:i.price).name)
