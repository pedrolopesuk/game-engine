import subprocess
import sys


def main() -> int:
    result = subprocess.run(
        [sys.argv[1], sys.argv[2]], capture_output=True, text=True, check=False
    )
    if result.returncode == 0:
        print("broken fixture unexpectedly passed validation")
        return 1
    if "ERROR" not in result.stdout:
        print("validator failed without printing an ERROR result")
        print(result.stdout, result.stderr)
        return 1
    print("broken fixture reported a validation error and nonzero exit status")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
