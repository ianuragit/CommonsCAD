"""Report the last lines of failing tests or package checks on the Actions job."""
import subprocess
import sys


def report(output):
    text = output[-3500:].replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    print(f"::error title=Check failed::{text}", flush=True)


def main(args):
    lines = []
    with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace") as proc:
        for line in proc.stdout:
            print(line, end="", flush=True)
            if args[0] == "ctest" and "Start " in line and "Test #" in "".join(lines):
                if any("***" in s for s in lines):
                    report("".join(lines))
                lines.clear()
            lines.append(line)
        code = proc.wait()
        if code:
            report("".join(lines))
        return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
