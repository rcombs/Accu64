"""Generate an optional Git identifier without requiring Git or its metadata."""

from pathlib import Path
import re
import subprocess
import sys


def git_hash(source):
    source = Path(source).resolve()
    try:
        result = subprocess.run(
            ["git", "-C", str(source), "rev-parse", "--show-toplevel", "HEAD"],
            check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    except (OSError, subprocess.CalledProcessError):
        return ""
    lines = result.stdout.splitlines()
    # A source archive unpacked inside another repository has no build revision.
    if (len(lines) != 2 or Path(lines[0]).resolve() != source
            or not re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", lines[1])):
        return ""
    return lines[1][:7]


def write_header(source, output):
    output = Path(output)
    contents = f'#define ACCU64_GIT_HASH "{git_hash(source)}"\n'
    output.parent.mkdir(parents=True, exist_ok=True)
    if not output.exists() or output.read_text() != contents:
        output.write_text(contents)


if __name__ == "__main__":
    write_header(*sys.argv[1:])
