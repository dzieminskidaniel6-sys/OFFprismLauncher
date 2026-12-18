#!/usr/bin/env python3
"""Host check for the java.instrument capability gate used before Ely.by launches."""

import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "launcher/java"

TEST_JAVA = """
package orbis.launcher;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

public final class TestJavaAgentSupport {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Path root = Path.of(args[0]);
        Path withModule = root.resolve("with-module");
        Path withoutModule = root.resolve("without-module");
        Files.createDirectories(withModule);
        Files.createDirectories(withoutModule);
        Files.writeString(withModule.resolve("release"),
                "JAVA_VERSION=\\"17\\"\\nMODULES=\\"java.base java.instrument java.logging\\"\\n");
        Files.writeString(withoutModule.resolve("release"),
                "JAVA_VERSION=\\"17\\"\\nMODULES=\\"java.base java.desktop\\"\\n");

        check(JavaAgentSupport.supportsJavaAgents(withModule), "java.instrument is declared");
        check(!JavaAgentSupport.supportsJavaAgents(withoutModule), "a runtime without the module is rejected");
        check(!JavaAgentSupport.supportsJavaAgents(null), "a missing runtime is rejected");
        JavaAgentSupport.requireJavaAgents(new Runtimes.Runtime(withModule, 17), "Ely.by sessions");
        try {
            JavaAgentSupport.requireJavaAgents(new Runtimes.Runtime(withoutModule, 17), "Ely.by sessions");
            throw new AssertionError("an unsupported runtime was accepted");
        } catch (IOException expected) {
            check(expected.getMessage().contains("java.instrument"), "error names the missing module");
            check(expected.getMessage().contains("offline profile"), "error offers a usable alternative");
        }
        System.out.println("java agent capability check passed");
    }
}
"""


def main():
    javac = shutil.which("javac")
    java = shutil.which("java")
    if not javac or not java:
        raise SystemExit("JDK required for JavaAgentSupport test")
    with tempfile.TemporaryDirectory(dir="/tmp/opencode") as temporary:
        directory = Path(temporary)
        (directory / "orbis/launcher").mkdir(parents=True)
        test = directory / "orbis/launcher/TestJavaAgentSupport.java"
        test.write_text(TEST_JAVA)
        sources = [SOURCE / "orbis/launcher/JavaAgentSupport.java",
                   SOURCE / "orbis/launcher/LauncherFiles.java",
                   SOURCE / "orbis/launcher/Runtimes.java", test]
        subprocess.run([javac, "--release", "17", "-d", str(directory / "classes"),
                        *map(str, sources)], check=True)
        subprocess.run([java, "-cp", str(directory / "classes"),
                        "orbis.launcher.TestJavaAgentSupport", str(directory)], check=True)


if __name__ == "__main__":
    main()
