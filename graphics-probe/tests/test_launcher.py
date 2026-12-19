#!/usr/bin/env python3
"""Host test of the launcher's input and page logic (tests/launcher/LauncherLogicTest.java)."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import launcher_deps  # noqa: E402
JDK17 = Path(os.environ.get('BOOT_JDK17', '/usr/lib/jvm/java-17-openjdk-amd64'))
JDK25 = Path(os.environ.get('BOOT_JDK25', str(ROOT.parent.parent / 'jdk25u/.boot-jdks/jdk-25')))
JARS = ROOT / 'build/java-jars/3.2.2'
GSON = ROOT / 'build/downloads/runner-jars/gson-2.8.9.jar'


def main():
    # LWJGL native classifiers are required only at runtime for the host logic test.
    # Keep javac warning-free by adding each existing native jar rather than guessing a missing path.
    base_names = ('lwjgl-3.2.2.jar', 'lwjgl-opengl-3.2.2.jar', 'lwjgl-glfw-3.2.2.jar')
    native_names = ('lwjgl-3.2.2-natives-linux.jar',)
    classpath_entries = [JARS / name for name in base_names]
    classpath_entries.extend(JARS / name for name in native_names if (JARS / name).exists())
    classpath_entries.append(GSON)
    classpath = ':'.join(map(str, classpath_entries))
    classpath += ''.join(':' + str(path) for path in launcher_deps.jars())
    native_runner = ROOT.parent / 'orbis-java-app/src/runner/lwjgl'
    sources = sorted((ROOT / 'launcher/java').rglob('*.java')) + sorted((ROOT / 'tests/launcher').rglob('*.java'))
    sources += [native_runner / 'JsonReader.java', native_runner / 'JsonFields.java',
                native_runner / 'LaunchPlanException.java']
    # The launcher JAR embeds the compatibility mod; Play extracts it from the class path.
    subprocess.run([sys.executable, str(ROOT / 'tools/build_launcher.py'), '--boot-jdk', str(JDK17),
                    '--java22-jdk', str(JDK25), '--jars', str(JARS), '--gson', str(GSON)],
                   check=True, stdout=subprocess.DEVNULL)
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'orbis/launcher').mkdir(parents=True)
        (Path(tmp) / 'orbis/launcher/orbis-compat.jar').write_bytes((ROOT / 'build/launcher/orbis-compat.jar').read_bytes())
        subprocess.run([str(JDK17 / 'bin/javac'), '--release', '17', '-Xlint:all', '-Werror', '-encoding', 'UTF-8',
                        '-cp', classpath, '-sourcepath', str(ROOT / 'lwjgl/java'), '-implicit:class',
                        '-d', tmp, *map(str, sources)], check=True)
        subprocess.run([str(JDK17 / 'bin/java'), '-cp', f'{tmp}:{classpath}', 'orbis.launcher.LauncherLogicTest',
                        *sys.argv[1:]], check=True)


if __name__ == '__main__':
    main()
