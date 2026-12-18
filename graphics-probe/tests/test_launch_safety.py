#!/usr/bin/env python3
"""Host checks for launch-intent expiry and JVM argument validation.

These are small, dependency-light Java checks. The full LauncherLogicTest remains the
integration suite; it needs the pinned LWJGL/Gson jars and generated component jars.
"""

import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "launcher/java/orbis/launcher"
GSON = ROOT / "build/downloads/runner-jars/gson-2.8.9.jar"

TEST_JAVA = """
package orbis.launcher;

import java.io.IOException;
import java.time.Instant;

public final class TestLaunchSafety {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void rejects(Runnable action, String message) {
        try {
            action.run();
            throw new AssertionError(message + " was accepted");
        } catch (RuntimeException expected) {
            // The checked IOException is wrapped so this helper stays simple.
        }
    }

    public static void main(String[] args) throws Exception {
        LaunchRequest request = LaunchRequest.create("instance-1", "elyby-abc");
        LaunchRequest decoded = LaunchRequest.decode(request.encode());
        check(decoded.instanceId().equals("instance-1") && decoded.accountId().equals("elyby-abc"),
                "a fresh request round-trips");
        check(!request.encode().contains("token"), "requests carry no credential");

        String expired = request.encode()
                .replace("\\"created_at\\":", "\\"created_at\\":")
                .replace(String.valueOf(request.createdAt()),
                        String.valueOf(System.currentTimeMillis() - LaunchRequest.MAX_AGE_MILLIS - 1000));
        rejects(() -> {
            try { LaunchRequest.decode(expired); } catch (IOException failure) { throw new RuntimeException(failure); }
        }, "an expired request");
        String future = request.encode().replace(String.valueOf(request.createdAt()),
                String.valueOf(System.currentTimeMillis() + 60000));
        rejects(() -> {
            try { LaunchRequest.decode(future); } catch (IOException failure) { throw new RuntimeException(failure); }
        }, "a request from the future");
        String unsafe = request.encode().replace("\\"account_id\\":\\"elyby-abc\\"",
                "\\"account_id\\":\\"../escape\\"");
        rejects(() -> {
            try { LaunchRequest.decode(unsafe); } catch (IOException failure) { throw new RuntimeException(failure); }
        }, "an unsafe account ID");

        check(InstanceArguments.jvm("-Dely.by.api=https://example.invalid -Xmn64m").size() == 2,
                "ordinary instance JVM options are kept");
        for (String managed : new String[] {"-Duser.dir=/tmp", "-Djava.library.path=/tmp", "-Xmx2G",
                "-Xms2G", "-Dorbis.graphics.arenaMib=9999", "-cp /tmp", "--module-path /tmp",
                "-javaagent:/data/orbis-jdk/launcher/compat/authlib-injector.jar"}) {
            final String option = managed;
            rejects(() -> {
                try { InstanceArguments.jvm(option); } catch (IllegalArgumentException failure) { throw new RuntimeException(failure); }
            }, "managed option " + option);
        }
        rejects(() -> {
            try { InstanceArguments.jvm("-Dunclosed=\\\"value"); } catch (IllegalArgumentException failure) { throw new RuntimeException(failure); }
        }, "an unbalanced quote");

        System.out.println("launch intent and JVM argument checks passed at " + Instant.now());
    }
}
"""


def main():
    javac = shutil.which("javac")
    java = shutil.which("java")
    if not javac or not java:
        raise SystemExit("JDK required for launch safety test")
    if not GSON.is_file():
        raise SystemExit(f"Gson jar missing: {GSON}")
    with tempfile.TemporaryDirectory(dir="/tmp/opencode") as temporary:
        directory = Path(temporary)
        (directory / "orbis/launcher").mkdir(parents=True)
        test = directory / "orbis/launcher/TestLaunchSafety.java"
        test.write_text(TEST_JAVA)
        sources = [SOURCE / "LaunchRequest.java", SOURCE / "InstanceArguments.java", test]
        subprocess.run([javac, "--release", "17", "-Xlint:all", "-Werror", "-encoding", "UTF-8",
                        "-cp", str(GSON), "-d", str(directory / "classes"), *map(str, sources)], check=True)
        subprocess.run([java, "-cp", str(directory / "classes") + ":" + str(GSON),
                        "orbis.launcher.TestLaunchSafety"], check=True)


if __name__ == "__main__":
    main()
