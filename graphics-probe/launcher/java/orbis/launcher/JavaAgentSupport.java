package orbis.launcher;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Runtime capability gate for features that need {@code -javaagent}.
 *
 * <p>The Orbis JDK exports used by this launcher do not include {@code java.instrument}. Passing a
 * Java agent to such a VM makes JNI_CreateJavaVM fail before any Java code can report the error.
 * Check the runtime's own release metadata before preparing a launch so the player gets an
 * actionable message instead of a frozen loading screen.
 */
final class JavaAgentSupport {
    private static final Pattern MODULES = Pattern.compile("(?m)^MODULES=\"([^\"]*)\"");
    private static final String REQUIRED_MODULE = "java.instrument";

    private JavaAgentSupport() { }

    /** True only when the runtime explicitly declares the java.instrument module. */
    static boolean supportsJavaAgents(Path home) {
        if (home == null) return false;
        Path release = home.resolve("release");
        if (!Files.isRegularFile(release, LinkOption.NOFOLLOW_LINKS)) return false;
        try {
            byte[] bytes = LauncherFiles.read(release, 65536);
            Matcher match = MODULES.matcher(new String(bytes, StandardCharsets.UTF_8));
            if (!match.find()) return false;
            for (String module : match.group(1).trim().split("\\s+"))
                if (REQUIRED_MODULE.equals(module)) return true;
            return false;
        } catch (IOException | RuntimeException unreadable) {
            return false;
        }
    }

    /** Fails with a user-facing reason when a Java agent cannot be used on the selected runtime. */
    static void requireJavaAgents(Runtimes.Runtime runtime, String feature) throws IOException {
        if (supportsJavaAgents(runtime == null ? null : runtime.home())) return;
        String name = runtime == null ? "the default Java runtime" : "Java " + runtime.feature();
        throw new IOException(feature + " needs Java agents, but " + name
                + " has no java.instrument module. Use an offline profile or a runtime with Java-agent support.");
    }
}
