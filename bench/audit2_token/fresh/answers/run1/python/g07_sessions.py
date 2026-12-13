import sys
from collections import defaultdict

def main():
    totals = defaultdict(int)
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        user, start, end = line.split()
        sh, sm = map(int, start.split(':'))
        eh, em = map(int, end.split(':'))
        totals[user] += (eh * 60 + em) - (sh * 60 + sm)
    if not totals:
        print('none')
        return
    for user, minutes in sorted(totals.items(), key=lambda kv: (-kv[1], kv[0])):
        print(f'{user} {minutes}')

if __name__ == '__main__':
    main()
