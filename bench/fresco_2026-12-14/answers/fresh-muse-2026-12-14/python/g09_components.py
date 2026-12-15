import sys

def main():
    data = sys.stdin.read().strip().split()
    if not data:
        return
    n = int(data[0])
    if n == 0:
        print("EMPTY")
        return
    parent = list(range(n))
    size = [1] * n

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    nums = list(map(int, data[1:]))
    for i in range(0, len(nums) - 1, 2):
        a, b = nums[i], nums[i + 1]
        if 0 <= a < n and 0 <= b < n:
            ra, rb = find(a), find(b)
            if ra != rb:
                if size[ra] < size[rb]:
                    ra, rb = rb, ra
                parent[rb] = ra
                size[ra] += size[rb]

    comps = {}
    for i in range(n):
        r = find(i)
        comps[r] = comps.get(r, 0) + 1
    print(" ".join(map(str, sorted(comps.values(), reverse=True))))

if __name__ == "__main__":
    main()
