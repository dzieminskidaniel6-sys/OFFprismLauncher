package orbis.launcher;

import java.time.Instant;

/** Timestamped, credential-free launch stage markers for the launcher log and error notices. */
final class LaunchStage {
    private static volatile String last = "process-start";

    private LaunchStage() { }

    static void enter(String stage) {
        last = stage;
        System.out.println("launcher: stage " + Instant.now() + " " + stage);
    }

    /** The last stage reached by this process; always safe to show in the UI. */
    static String last() {
        return last;
    }
}
