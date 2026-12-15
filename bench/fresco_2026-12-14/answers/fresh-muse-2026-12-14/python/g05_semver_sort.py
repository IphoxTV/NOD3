import sys

def key(version):
    core, sep, prerelease = version.partition("-")
    major, minor, patch = (int(part) for part in core.split("."))
    if not sep:
        return (major, minor, patch, 1, ())
    identifiers = tuple(
        (0, int(identifier)) if identifier.isdigit() else (1, identifier)
        for identifier in prerelease.split(".")
    )
    return (major, minor, patch, 0, identifiers)

def main():
    versions = [line.strip() for line in sys.stdin if line.strip()]
    versions.sort(key=key)
    if versions:
        sys.stdout.write("\n".join(versions) + "\n")

if __name__ == "__main__":
    main()
