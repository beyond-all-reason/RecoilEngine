# This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from validate_workspace import replay_births


class ReplayBirthsTest(unittest.TestCase):
    def convert(self, rows):
        with TemporaryDirectory() as directory:
            path = Path(directory) / 'strafe-sides.tsv'
            path.write_text(rows)
            return replay_births(path)

    def test_both_sides_and_reused_id(self):
        self.assertEqual(self.convert("1 17 0\n10 17 1\n"),
                         b"return {\n[1]={[17]=false},\n[10]={[17]=true},\n}\n")

    def test_rejects_ambiguous_birth_or_invalid_capture(self):
        for rows in ("1 17 0\n1 17 1\n", "2 17 3\n", "ERROR unable to read native seed\n"):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                self.convert(rows)
