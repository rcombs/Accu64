"""Build provenance must not require Git or mistake a parent repo for source."""

import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from tools import build_id


class BuildIdTests(unittest.TestCase):
    def test_missing_git_clears_stale_identifier(self):
        with TemporaryDirectory() as directory:
            output = Path(directory) / "build_id.inc"
            output.write_text('#define ACCU64_GIT_HASH "abcdef0"\n')
            with patch.dict(os.environ, {"PATH": ""}):
                build_id.write_header(directory, output)
            self.assertEqual(output.read_text(), '#define ACCU64_GIT_HASH ""\n')
            timestamp = output.stat().st_mtime_ns
            with patch.dict(os.environ, {"PATH": ""}):
                build_id.write_header(directory, output)
            self.assertEqual(output.stat().st_mtime_ns, timestamp)

    @unittest.skipUnless(shutil.which("git"), "requires Git")
    def test_revision_changes_and_source_archive(self):
        with TemporaryDirectory() as directory:
            source = Path(directory)
            def git(*args):
                return subprocess.check_output(["git", "-C", directory, *args],
                                               stderr=subprocess.DEVNULL, text=True).strip()
            git("init")
            self.assertEqual(build_id.git_hash(source), "")
            git("-c", "user.name=Test", "-c", "user.email=test@example.com",
                "-c", "commit.gpgsign=false", "commit", "--allow-empty", "-m", "First")
            first = build_id.git_hash(source)
            self.assertEqual(first, git("-c", "core.abbrev=12", "rev-parse", "--short", "HEAD")[:7])
            archive = source / "archive"
            archive.mkdir()
            self.assertEqual(build_id.git_hash(archive), "")
            output = source / "build/build_id.inc"
            build_id.write_header(source, output)
            git("-c", "user.name=Test", "-c", "user.email=test@example.com",
                "-c", "commit.gpgsign=false", "commit", "--allow-empty", "-m", "Second")
            build_id.write_header(source, output)
            self.assertNotIn(first, output.read_text())
            self.assertIn(build_id.git_hash(source), output.read_text())


if __name__ == "__main__":
    unittest.main()
