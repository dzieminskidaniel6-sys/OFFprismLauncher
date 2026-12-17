"""Exercise Ely.by account persistence and provider-specific credential storage."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
import shutil
JDK = Path('/usr/lib/jvm/java-17-openjdk-amd64/bin')
if not (JDK / 'javac').exists():
    JDK = Path(shutil.which('javac') or 'javac').resolve().parent



class ElyByAccountsTests(unittest.TestCase):
    def test_account_storage_and_provider_isolation(self):
        gson = ROOT / 'build/downloads/runner-jars/gson-2.8.9.jar'
        sources = ROOT / 'launcher/java/orbis/launcher'
        with tempfile.TemporaryDirectory() as output:
            subprocess.run([str(JDK / 'javac'), '--release', '17', '-Xlint:all', '-Werror',
                            '-cp', str(gson), '-d', output,
                            *[str(sources / name) for name in ('AccountStore.java', 'LauncherFiles.java',
                                                             'ElyByAuthClient.java', 'AccountSessions.java')],
                            str(ROOT / 'tests/launcher/orbis/launcher/ElyByAccountStoreTest.java')], check=True)
            subprocess.run([str(JDK / 'java'), '-cp', output + ':' + str(gson),
                            'orbis.launcher.ElyByAccountStoreTest', str(Path(output) / 'accounts-test')], check=True)
