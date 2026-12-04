"""Exercise the production refresh guard against a simulated VI/RI clock."""

import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]


class RefreshGuardTests(unittest.TestCase):
    def test_refresh_budget_and_exception_restoration(self):
        with TemporaryDirectory() as temporary:
            directory = Path(temporary)
            shutil.copy(ROOT / "src/refresh.c", directory / "refresh.c")
            shutil.copy(ROOT / "tests/refresh_hw.h", directory / "refresh_hw.h")
            executable = directory / "refresh-model"
            subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra",
                            "-Werror", "-I", str(ROOT / "src"),
                            str(directory / "refresh.c"), str(ROOT / "src/report.c"),
                            str(ROOT / "tests/refresh_model.c"), "-o", str(executable)],
                           check=True)
            subprocess.run([str(executable)], check=True, timeout=10)
