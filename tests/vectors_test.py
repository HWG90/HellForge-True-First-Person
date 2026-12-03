"""The reference vectors name the retail file they were cut from."""
import hashlib
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RETAIL = Path.home() / "Worktrees/goose-gadgets/tfp-smooth/Goose Gadget Kit"
FROZEN = "1d0d453"


def sources(text):
    comment = text.split("*/", 1)[0]
    names = re.findall(
        r"\b([\w./-]+\.lua)(?: at commit [0-9a-f]+)?,?\s+"
        r"(?:sha256\s+)?([0-9a-f]{64}|[0-9a-f]{16})\b", comment
    )
    return [(name if "/" in name else f"src/first_person/{name}", digest) for name, digest in names]


class Vectors(unittest.TestCase):
    def headers(self):
        return sorted((ROOT / "tests/vectors").glob("*_vectors.h"))

    def test_vectors_name_their_source(self):
        self.assertTrue(self.headers())
        for header in self.headers():
            text = header.read_text()
            self.assertRegex(text, rf'_VECTORS?_COMMIT "{FROZEN}"')
            references = sources(text)
            self.assertTrue(references, header.name)
            full = {digest for _, digest in references if len(digest) == 64}
            declared = set(re.findall(r'_(?:VECTOR|CATALOGUE)_SHA256(?:_\d+)? "([0-9a-f]{64})"', text))
            self.assertEqual(bool(full), bool(declared), header.name)
            self.assertTrue(declared <= full, header.name)

    @unittest.skipUnless((RETAIL / "src/first_person").is_dir(), "retail source not on this machine")
    def test_vectors_match_the_retail_files_on_disk(self):
        for header in self.headers():
            references = sources(header.read_text())
            self.assertTrue(references, header.name)
            for name, want in references:
                with self.subTest(header=header.name, source=name):
                    blob = subprocess.check_output(["git", "-C", str(RETAIL), "show", f"{FROZEN}:Goose Gadget Kit/{name}"])
                    self.assertEqual(hashlib.sha256(blob).hexdigest()[:len(want)], want)

    def test_a_c_test_refuses_vectors_from_another_commit(self):
        for name in ("transition", "recovery", "controller", "snapshot_vectors"):
            program = ROOT / "work/tests" / name
            if program.exists():
                self.assertEqual(subprocess.run([str(program), "0000000"], capture_output=True).returncode, 2)


if __name__ == "__main__":
    unittest.main()
