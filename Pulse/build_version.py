"""Reserve a local daily Pulse build number and generate the native version header."""
from datetime import date
from pathlib import Path
import re
import shutil
import subprocess
import sys


def reserve(directory, day):
    stamp = day.strftime("%y%m%d")
    numbers = directory / ".builds"
    numbers.mkdir(exist_ok=True)
    used = [p.name for p in numbers.glob(stamp + "+*")]
    # A fresh clone can already contain releases from today.
    if (directory.parent / ".git").exists() and shutil.which("git"):
        tags = subprocess.check_output(["git", "tag", "--list", f"v{stamp}+*"], cwd=directory)
        used.extend(t[1:] for t in tags.decode().splitlines())
    last = max((int(v[7:]) for v in used if v[7:].isascii() and v[7:].isdigit()), default=0)
    for n in range(last + 1, 65536):
        version = f"{stamp}+{n}"
        try:
            (numbers / version).touch(exist_ok=False)
        except FileExistsError:  # Another build reserved this number first.
            continue
        return version
    raise RuntimeError(f"No Windows build numbers left for {stamp}")


def write_header(output, version, toolchain):
    stamp, number = version.split("+")
    parts = [int(stamp[i:i+2]) for i in (0, 2, 4)]
    output.write_text(
        f'#define PULSE_VERSION "{version}"\n'
        f'#define PULSE_FILE_VERSION {parts[0]},{parts[1]},{parts[2]},{number}\n'
        f'#define PULSE_BLOOD_VERSION "{toolchain}"\n', encoding="ascii")


if __name__ == "__main__":
    manifest = Path("package.blood").read_text(encoding="utf-8")
    toolchain = re.search(r'toolchain:\s*"([0-9.]+)"', manifest).group(1)
    version = reserve(Path(__file__).resolve().parent, date.today())
    write_header(Path(sys.argv[1]), version, toolchain)
    print(version)
