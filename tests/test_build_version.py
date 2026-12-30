from concurrent.futures import ThreadPoolExecutor
from datetime import date
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "Pulse" if (root / "Pulse").is_dir() else root))
from build_version import reserve, write_header


class BuildVersionTests(unittest.TestCase):
    day = date(2026, 9, 8)

    def setUp(self):
        test = tempfile.TemporaryDirectory()
        self.addCleanup(test.cleanup)
        self.source = Path(test.name) / "Pulse"
        self.source.mkdir()

    def test_daily_counter(self):
        self.assertEqual(reserve(self.source, self.day), "260908+1")
        self.assertEqual(reserve(self.source, self.day), "260908+2")
        self.assertEqual(reserve(self.source, date(2026, 9, 9)), "260909+1")
        self.assertEqual(reserve(self.source, self.day), "260908+3")

    def test_parallel_builds(self):
        with ThreadPoolExecutor(max_workers=4) as pool:
            versions = list(pool.map(lambda _: reserve(self.source, self.day), range(12)))
        self.assertEqual(set(versions), {f"260908+{n}" for n in range(1, 13)})
        self.assertEqual(reserve(self.source, self.day), "260908+13")

    def test_windows_version_limit(self):
        numbers = self.source / ".builds"
        numbers.mkdir()
        (numbers / "260908+65534").touch()
        self.assertEqual(reserve(self.source, self.day), "260908+65535")
        with self.assertRaises(RuntimeError):
            reserve(self.source, self.day)
        self.assertEqual(reserve(self.source, date(2026, 9, 9)), "260909+1")

    @unittest.skipUnless(shutil.which("git"), "requires Git")
    def test_existing_releases(self):
        def git(*args):
            subprocess.run(["git", *args], cwd=self.source.parent, check=True)
        git("init", "--quiet")
        git("-c", "user.name=Test", "-c", "user.email=test@example.com",
            "commit", "--quiet", "--allow-empty", "-m", "test")
        for tag in ("v260908+2", "v260908+11", "v260908+18-test", "v260907+50", "v0.0.28-gpu"):
            git("tag", tag)
        self.assertEqual(reserve(self.source, self.day), "260908+12")

    def test_version_header(self):
        output = self.source / "pulse-version.h"
        write_header(output, "260908+12", "0.0.28")
        self.assertEqual(output.read_text().splitlines(), [
            '#define PULSE_VERSION "260908+12"',
            '#define PULSE_FILE_VERSION 26,9,8,12',
            '#define PULSE_BLOOD_VERSION "0.0.28"'])


if __name__ == "__main__":
    unittest.main()
