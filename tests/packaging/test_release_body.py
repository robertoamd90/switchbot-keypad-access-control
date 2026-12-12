# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("release", ROOT / "scripts/release.py")
release = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(release)


class ReleaseBody(unittest.TestCase):
    def test_relative_links_point_to_the_tagged_tree(self):
        notes = ("# SKAC v1.2.3\n\nSee [limits](v1.2.2.md#known-limits), [ADR](../DECISIONS.md#adr-1), "
                 "[site](https://example.org/) and [here](#update).\n")
        base = "https://github.com/robertoamd90/switchbot-keypad-access-control/blob/v1.2.3/docs/"
        self.assertEqual(release.release_body(notes, "v1.2.3"),
                         f"See [limits]({base}releases/v1.2.2.md#known-limits), [ADR]({base}DECISIONS.md#adr-1), "
                         "[site](https://example.org/) and [here](#update).\n")


if __name__ == "__main__":
    unittest.main()
