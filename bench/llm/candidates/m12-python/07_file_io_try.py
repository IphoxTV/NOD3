try:
    with open("data.txt") as f:
        print("ok", len(f.read()))
except FileNotFoundError:
    print("error not_found")
try:
    with open("missing.txt") as f:
        print("ok", len(f.read()))
except FileNotFoundError:
    print("error not_found")
