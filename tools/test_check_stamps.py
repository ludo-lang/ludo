#!/usr/bin/env python3
"""Tests for check-stamps.py.  Usage: python3 tools/test_check_stamps.py"""

import importlib.util
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

TOOLS = pathlib.Path(__file__).resolve().parent
SCRIPT = TOOLS / "check-stamps.py"
ADR_DIR = TOOLS.parent / "docs" / "adr"

sys.dont_write_bytecode = True  # leave no tools/__pycache__ behind
spec = importlib.util.spec_from_file_location("check_stamps", SCRIPT)
check_stamps = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check_stamps)


def targets(entries, heading="## 11. The stamp list"):
    """What ADR-0099 declares with these entries under this heading."""
    return check_stamps.declared_amendment_targets(f"{heading}\n\n{entries}\n", 99)


class Headings(unittest.TestCase):
    def test_any_heading_that_mentions_amend_or_stamp(self):
        for heading in (
            "## Amendments this ADR makes",
            "## 11. The stamp list",
            "## 9. What this amends",
            "### ADRs AMENDED here",
            "##### Stamps",
        ):
            with self.subTest(heading):
                self.assertEqual(targets("- **ADR-0009 §1** — deleted.", heading), {9})

    def test_other_headings_declare_nothing(self):
        self.assertEqual(targets("- **ADR-0009 §1** — deleted.", "## Consequences"), set())


class Entries(unittest.TestCase):
    def test_only_the_bolded_lead_names_a_target(self):
        self.assertEqual(targets("- **ADR-0009** — deleted, on ADR-0010's reasoning."), {9})

    def test_an_entry_that_says_its_target_was_not_amended(self):
        for entry in (
            "- **ADR-0047 §9** — its hand-off is discharged. No change to ADR-0047.",
            "- **ADR-0047 §9** — its hand-off is discharged. No change\n  to ADR-0047.",
            "- **ADR-0048** — **extended, not amended.** §2 stands.",
            "- **ADR-0048** — not amended.",
            "- **ADR-0009** — unchanged.",
        ):
            with self.subTest(entry):
                self.assertEqual(targets(entry), set())

    def test_no_change_to_something_else_does_not_exempt(self):
        for entry in (
            "- **ADR-0009 §1** — deleted, with no change to the grammar.",
            "- **ADR-0009 §1** — deleted. No change to ADR-0010.",
            "- **ADR-0009 §1** — deleted. No change to ADR-0009 §2.",
            "- **ADR-0009 §1** — deleted. §2 is strengthened, not amended.",
        ):
            with self.subTest(entry):
                self.assertEqual(targets(entry), {9})

    def test_unchanged_about_something_else_does_exempt(self):
        # A known miss, kept from the first version of the rule: "unchanged"
        # exempts the entry even when it speaks of another section.
        self.assertEqual(targets("- **ADR-0009 §1** — deleted. §2 is unchanged."), set())

    def test_prose_after_the_list_does_not_exempt_its_last_entry(self):
        self.assertEqual(
            targets("- **ADR-0009 §1** — deleted.\n\nIssue #11 is unchanged."), {9}
        )


class Corpus(unittest.TestCase):
    def run_checker(self, adr_dir):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "--adr-dir", str(adr_dir)],
            capture_output=True,
            text=True,
        )

    def test_adr_0043_declares_its_three(self):
        (path,) = ADR_DIR.glob("0043-*.md")
        declared = check_stamps.declared_amendment_targets(path.read_text(encoding="utf-8"), 43)
        self.assertEqual(declared, {9, 10, 11})

    def test_removing_a_declared_stamp_is_a_finding(self):
        for target in ("0009", "0010", "0011"):
            with self.subTest(target), tempfile.TemporaryDirectory() as tmp:
                # Stamps link to ../spec, so the fixture keeps docs/'s shape.
                docs = pathlib.Path(tmp) / "docs"
                shutil.copytree(ADR_DIR.parent, docs)
                (path,) = (docs / "adr").glob(f"{target}-*.md")
                text, removed = re.subn(
                    r"^> \*\*Amended by \[ADR-0043\].*\n",
                    "",
                    path.read_text(encoding="utf-8"),
                    flags=re.MULTILINE,
                )
                self.assertEqual(removed, 1)
                path.write_text(text, encoding="utf-8")

                result = self.run_checker(docs / "adr")
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn(f"{path.name}: missing stamp -- ADR-0043", result.stdout)
                self.assertIn("1 finding(s)", result.stdout)


if __name__ == "__main__":
    unittest.main()
