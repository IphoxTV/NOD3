import sys

def main():
    word = sys.argv[1].lower() if len(sys.argv) > 1 else ""
    tokens = sys.stdin.read().split()
    print(sum(1 for token in tokens if token.lower() == word))

if __name__ == "__main__":
    main()
