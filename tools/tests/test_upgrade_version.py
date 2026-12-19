#!/usr/bin/env python3
"""In-place updates require a higher version and an unchanged package identity."""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class UpgradeVersionTests(unittest.TestCase):
    def test_default_version_is_above_published_01_06(self):
        makefile = (ROOT / 'orbis-java-app/Makefile').read_text()
        version = re.search(r'^VERSION\s*\?=\s*(\d{2}\.\d{2})', makefile, re.MULTILINE)
        self.assertIsNotNone(version)
        self.assertEqual(version.group(1), '02.00')

        workflow = (ROOT / '.github/workflows/release.yml').read_text()
        self.assertIn("default: '02.00'", workflow)
        self.assertNotIn("default: '01.08'", workflow)
        self.assertNotIn("inputs.version || '01.08'", workflow)
        self.assertNotIn("'01.08'", workflow)

    def test_package_identity_matches_the_installed_release(self):
        makefile = (ROOT / 'orbis-java-app/Makefile').read_text()
        self.assertIn('TITLE_ID ?= OJDK00003', makefile)
        self.assertIn('CONTENT_ID ?= IV0000-OJDK00003_00-ORBISJARRUNNER01', makefile)

    def test_cold_start_repair_is_in_release_checks(self):
        workflow = (ROOT / '.github/workflows/release.yml').read_text()
        self.assertIn('python3 orbis-launcher/orbis-java-app/tests/test_installed_runner.py', workflow)
        self.assertIn('python3 orbis-launcher/orbis-java-app/tests/test_runner_config.py', workflow)
        self.assertIn('python3 orbis-launcher/orbis-java-app/tests/test_runner_startup.py', workflow)


if __name__ == '__main__':
    unittest.main()
