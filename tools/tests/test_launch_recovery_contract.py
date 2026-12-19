#!/usr/bin/env python3
"""Source contracts for launch recovery paths that need a Java-enabled release build."""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
JAVA_RECOVERY = (ROOT / 'graphics-probe/launcher/java/orbis/launcher/LaunchPreparation.java').read_text()
JAVA_LAUNCHER = (ROOT / 'graphics-probe/launcher/java/orbis/launcher/Launcher.java').read_text()
NATIVE = (ROOT / 'orbis-java-app/tools/runner_config.c').read_text()
NATIVE_TEST = (ROOT / 'orbis-java-app/tests/test_installed_runner.py').read_text()
RELEASE = (ROOT / '.github/workflows/release.yml').read_text()


def section(source, start, end):
    first = source.index(start)
    last = source.index(end, first + len(start))
    return source[first:last]


class LaunchRecoveryContract(unittest.TestCase):
    def test_java_fresh_window_and_recovery_order(self):
        self.assertIn('FALLBACK_MILLIS = 30_000', JAVA_RECOVERY)
        self.assertIn('return age >= 0 && age < FALLBACK_MILLIS;', JAVA_RECOVERY)
        self.assertIn('if (isFresh(pending.createdAt()))', JAVA_RECOVERY)
        java_test = (ROOT / 'graphics-probe/tests/launcher/orbis/launcher/LauncherLogicTest.java').read_text()
        self.assertIn('System.currentTimeMillis() - 29_000', java_test)
        recovery = section(JAVA_RECOVERY, 'private void recoverStalePrepared(', 'private static void backupFailed(')
        self.assertLess(recovery.index('backupFailed(optionsFile)'), recovery.index('quarantine(nextStart)'))
        self.assertLess(recovery.index('quarantine(journal)'), recovery.index('restoreDefault('))
        self.assertIn('jvm-options.txt', recovery)
        self.assertIn('runner.conf', recovery)

    def test_native_fresh_window_and_preservation_scope(self):
        self.assertIn('created <= now + 5000 && created > now - 30000', NATIVE)
        recovery = section(NATIVE, 'static int recover_failed_transaction(', 'int runner_config_repair_installed(')
        ordered = ('move_aside(runner_conf', 'move_aside(options', 'move_aside(next_path',
                   'move_aside(journal_path', 'restore_default_file(defaults, root, "runner.conf"',
                   'restore_default_file(defaults, root, "jvm-options.txt"')
        positions = [recovery.index(item) for item in ordered]
        self.assertEqual(positions, sorted(positions))
        for preserved in ('accounts', 'instances', 'downloads', 'licenses', 'saves'):
            self.assertNotIn(preserved, recovery)
        for game_file in ('target.jar', 'version.json', 'main-class.txt', 'app-args.txt'):
            self.assertNotIn(game_file, recovery)
        self.assertIn('native-startup-failed', NATIVE)

    def test_native_tests_cover_user_and_game_data(self):
        for preserved in ('accounts', 'instances', 'downloads', 'licenses', 'saves'):
            self.assertIn("'" + preserved + "'", NATIVE_TEST)
        for game_file in ('target.jar', 'version.json', 'main-class.txt', 'app-args.txt'):
            self.assertIn(game_file, NATIVE_TEST)
        self.assertIn('age_ms=31_000', NATIVE_TEST)
        self.assertIn('age_ms=29_000', NATIVE_TEST)
        self.assertIn("b'game-preserved'", NATIVE_TEST)
        self.assertIn('runner.conf.stale', NATIVE_TEST)
        self.assertIn('jvm-options.txt.stale', NATIVE_TEST)

    def test_failure_logs_omit_throwable_messages_and_ci_runs_java_tests(self):
        logger = section(JAVA_LAUNCHER, 'static void logFailure(', 'private static void writeFailureEvidence(')
        self.assertNotIn('getMessage()', logger)
        self.assertNotIn('printStackTrace(', logger)
        self.assertIn("failure.getClass().getName()", logger)
        self.assertIn("failure.getClass().getSimpleName()", JAVA_LAUNCHER)
        self.assertIn('fix/upgrade-without-uninstall', RELEASE)
        self.assertIn('graphics-probe/tests/test_launcher.py', RELEASE)


if __name__ == '__main__':
    unittest.main()
