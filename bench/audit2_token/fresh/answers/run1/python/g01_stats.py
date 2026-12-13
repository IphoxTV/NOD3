import sys

def main():
    data = sys.stdin.read().split()
    if not data:
        print("0 0 none none")
        return
    nums = [int(x) for x in data]
    print(f"{len(nums)} {sum(nums)} {min(nums)} {max(nums)}")

if __name__ == "__main__":
    main()
