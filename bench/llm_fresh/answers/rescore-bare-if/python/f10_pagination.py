import sys
import math

total = int(sys.argv[1])
per_page = int(sys.argv[2])
page = int(sys.argv[3])

pages = math.ceil(total / per_page) if total > 0 else 0

if total > 0 and page > pages:
    print('error page')
    sys.exit(2)

print(f'pages {pages}')
if total == 0:
    print('items none')
else:
    start = (page - 1) * per_page + 1
    end = min(page * per_page, total)
    print(f'items {start}-{end}')
print('prev yes' if page > 1 else 'prev no')
print('next yes' if page < pages else 'next no')
