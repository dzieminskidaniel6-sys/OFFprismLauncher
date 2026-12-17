"""Exercise Ely.by account persistence and provider-specific credential storage."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JDK = Path('/usr/lib/jvm/java-17-openjdk-amd64/bin')


class ElyByAccountsTests(unittest.TestCase):
    def test_account_storage_and_provider_isolation(self):
        gson = ROOT / 'build/downloads/runner-jars/gson-2.8.9.jar'
        sources = ROOT / 'launcher/java/orbis/launcher'
        with tempfile.TemporaryDirectory() as output:
            subprocess.run([str(JDK / 'javac'), '--release', '17', '-Xlint:all', '-Werror',
                            '-cp', str(gson), '-d', output,
                            *[str(sources / name) for name in ('AccountStore.java', 'LauncherFiles.java',
                                                             'ElyByAuthClient.java', 'MicrosoftAuthClient.java',
                                                             'AccountSessions.java')],
                            str(ROOT / 'tests/launcher/orbis/launcher/ElyByAccountStoreTest.java')], check=True)
            subprocess.run([str(JDK / 'java'), '-cp', output + ':' + str(gson),
                            'orbis.launcher.ElyByAccountStoreTest', str(Path(output) / 'accounts-test')], check=True)
