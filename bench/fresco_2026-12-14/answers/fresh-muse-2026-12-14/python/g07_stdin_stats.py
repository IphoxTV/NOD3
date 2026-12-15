import sys

def main():
    data = sys.stdin.read().split()
    if not data:
        print("EMPTY")
        return
    nums = sorted(int(x) for x in data)
    n = len(nums)
    if n % 2:
        median_x2 = 2 * nums[n // 2]
    else:
        median_x2 = nums[n // 2 - 1] + nums[n // 2]
    print(n, nums[0], nums[-1], median_x2)

if __name__ == "__main__":
    main()
