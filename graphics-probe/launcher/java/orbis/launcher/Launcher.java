package orbis.launcher;

import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/**
 * Entry point named by the launcher's version metadata. The runner starts it with the game's
 * arguments on a class path that already holds the game and its libraries.
 *
 * <p>Play publishes a credential-free request and relaunches with a matching invocation ID.
 * Runner settings are restored before authentication and game startup. An unrelated cold start
 * discards stale requests and opens the launcher.
 */
public final class Launcher {
    private Launcher() {}

    public static void main(String[] args) throws Throwable {
        LauncherConfig config;
        Path launcherHome = Path.of(System.getProperty("orbis.launcher.home", "/data/orbis-jdk/launcher"));
        Path runnerRoot = Path.of(System.getProperty("orbis.runner.root", "/data/orbis-jdk/runner"));
        try {
            Path startupError = runnerRoot.resolve("startup-error.txt");
            LauncherFiles.rejectSymlinks(startupError);
            if (Files.isRegularFile(startupError, java.nio.file.LinkOption.NOFOLLOW_LINKS))
                LaunchPreparation.recoverAfterNativeStartupFailure(launcherHome, runnerRoot);
            InstallContinuation.recover(launcherHome, runnerRoot);
            config = LauncherConfig.load();
        }
        catch (java.io.IOException | RuntimeException failure) {
            try {
                LaunchPreparation.recoverAfterConfigFailure(
                        Path.of(System.getProperty("orbis.launcher.home", "/data/orbis-jdk/launcher")),
                        Path.of(System.getProperty("orbis.runner.root", "/data/orbis-jdk/runner")));
            } catch (java.io.IOException recovery) { failure.addSuppressed(recovery); }
            writeFailureEvidence(launcherHome, "configuration-startup", failure);
            throw failure;
        }
        keepLog(config.home.resolve("launcher.log"));
        String notice = readStartupError(config.runnerRoot.resolve("startup-error.txt"));
        try {
            LaunchStage.enter("process-start");
            String intent = null;
            java.util.List<String> base = new java.util.ArrayList<>();
            for (String arg : args) {
                if (arg.startsWith("--orbis-launch-intent=")) {
                    if (intent != null) throw new java.io.IOException("Duplicate launch invocation");
                    String value = arg.substring("--orbis-launch-intent=".length());
                    if (!java.util.UUID.fromString(value).toString().equals(value))
                        throw new java.io.IOException("Invalid launch invocation");
                    intent = value;
                } else base.add(arg);
            }
            InstallContinuation.Pending installation = InstallContinuation.consume(config.home,intent);
            if (installation != null) {
                if (Runtime.version().feature() < installation.java()) throw new java.io.IOException("Installation runtime was not applied");
                InstanceStore.Operation op = new InstanceStore.Operation();
                VersionStore.Installed installed = config.versions.install(installation.game(),installation.loader(),installation.loaderVersion(),op,true);
                config.ensureLoaderRuntime(installed.java(),op::progress);
                InstallContinuation.finish(config,installation,installed.gameProfile(),op);
                notice = installation.request().instanceName().isEmpty() ? installed.title() + " installed."
                        : "Installed " + config.selectedInstance().name() + ". Ready to play.";
            }
            LaunchStage.enter("launch-transaction");
            LaunchRequest request = new LaunchPreparation(config).consume(installation != null ? null : intent);
            if (request != null) {
                notice = null;
                InstanceStore.Instance instance = config.instances.get(request.instanceId());
                AccountStore accounts = new AccountStore(config.home, config.runnerRoot);
                AccountStore.Account account = accounts.get(request.accountId());
                if (account == null) throw new java.io.IOException("The requested account no longer exists");
                LaunchStage.enter("account-refresh");
                AccountStore.Session session = AccountSessions.refresh(accounts, config.home, account.id());
                LaunchStage.enter("version-validation");
                VersionStore.Installed version = config.installed(instance);
                if (version == null && config.launcherOnly)
                    throw new java.io.IOException("Install and select a Minecraft version before playing");
                if (version == null && !instance.runtimeProfile().equals(config.metadata.toAbsolutePath().normalize()))
                    throw new java.io.IOException("The instance's Minecraft version is no longer installed");
                LaunchStage.enter("jvm-argument-generation");
                String[] gameArgs = LaunchArguments.build(base.toArray(String[]::new), instance, session, version,
                        config.versions.assets());
                config.recordPlay(instance);
                System.out.println("launcher: starting instance " + instance.id() + " ("
                        + config.describe(instance) + ")");
                LaunchStage.enter("game-start");
                startGame(version != null ? version.mainClass() : config.gameMainClass, gameArgs);
                return;
            }
        } catch (Throwable failed) {
            try { new LaunchPreparation(config).rollback(); }
            catch (java.io.IOException recovery) { System.err.println("launcher: runner settings need recovery"); }
            // Throwable messages can echo credentials or provider responses; log only types and frames.
            writeFailureEvidence(config.home, LaunchStage.last(), failed);
            notice = "Cannot start at " + LaunchStage.last() + ": " + failed.getMessage();
            logFailure("launcher: launch failed at stage " + LaunchStage.last(), failed);
        }
        LauncherScreen screen = new LauncherScreen(config);
        if (notice != null) screen.showLaunchError(notice);
        screen.run();
    }

    /**
     * The launcher's output (GLFW errors among it) also goes to its own log: the runner's output log
     * starts over when Play restarts the application.
     */
    private static void keepLog(Path file) {
        try {
            // The previous launcher run's log survives one more start, as launcher.log.1.
            if (Files.exists(file))
                Files.move(file, file.resolveSibling("launcher.log.1"), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
            java.io.OutputStream log = Files.newOutputStream(file);
            System.setOut(new java.io.PrintStream(new Tee(System.out, log), true, StandardCharsets.UTF_8));
            System.setErr(new java.io.PrintStream(new Tee(System.err, log), true, StandardCharsets.UTF_8));
            System.out.println("launcher: started " + java.time.Instant.now());
        } catch (java.io.IOException unavailable) {
            System.err.println("launcher: no launcher.log: " + unavailable);
        }
    }

    /** Log stack locations without exception messages, which may contain credentials or response bodies. */
    static void logFailure(String summary, Throwable failure) {
        System.err.println(summary + " (" + failure.getClass().getName() + ")");
        int causes = 0;
        for (Throwable cause = failure; cause != null && causes++ < 8; cause = cause.getCause()) {
            for (StackTraceElement frame : cause.getStackTrace())
                System.err.println("  at " + frame.getClassName() + "." + frame.getMethodName()
                        + "(" + frame.getFileName() + ":" + frame.getLineNumber() + ")");
        }
    }

    /** A credential-free summary for failures that reached Java. */
    private static void writeFailureEvidence(Path home, String stage, Throwable failure) {
        try {
            Path file = home.resolve("logs/startup-error");
            LauncherFiles.rejectSymlinks(file);
            Files.createDirectories(file.getParent());
            String safeStage = stage == null ? "unknown" : stage.replaceAll("[^A-Za-z0-9_.-]", "_");
            String kind = failure == null ? "unknown" : failure.getClass().getSimpleName()
                    .replaceAll("[^A-Za-z0-9_$]", "_");
            Files.writeString(file, "time=" + System.currentTimeMillis() + " stage=" + safeStage
                    + " failure=" + kind + "\n", StandardCharsets.UTF_8,
                    java.nio.file.StandardOpenOption.CREATE, java.nio.file.StandardOpenOption.APPEND);
        } catch (java.io.IOException ignored) {
            // Startup diagnostics must never prevent recovery or the UI from opening.
        }
    }

    /**
     * Reads the native runner's fatal-startup note once. The file contains only fixed stage names,
     * numeric results and a timestamp; reject anything else before showing it in the UI.
     */
    private static String readStartupError(Path file) {
        try {
            java.nio.file.LinkOption noLinks = java.nio.file.LinkOption.NOFOLLOW_LINKS;
            LauncherFiles.rejectSymlinks(file);
            if (!Files.isRegularFile(file, noLinks)) return null;
            String text = new String(LauncherFiles.read(file, 4096), StandardCharsets.UTF_8).trim();
            Files.deleteIfExists(file);
            if (text.isEmpty() || !text.matches("(?s)[A-Za-z0-9= ._\\-:\\r\\n]+")) return null;
            return "Native startup failed (" + text.replace('\r', ' ').replace('\n', ' ') + ")";
        } catch (java.io.IOException | RuntimeException unreadable) {
            return null;
        }
    }

    private static final class Tee extends java.io.OutputStream {
        private final java.io.OutputStream first, second;

        Tee(java.io.OutputStream first, java.io.OutputStream second) {
            this.first = first;
            this.second = second;
        }

        @Override public synchronized void write(int b) throws java.io.IOException {
            first.write(b);
            second.write(b);
        }

        @Override public synchronized void write(byte[] b, int off, int len) throws java.io.IOException {
            first.write(b, off, len);
            second.write(b, off, len);
        }

        @Override public synchronized void flush() throws java.io.IOException {
            first.flush();
            second.flush();
        }
    }

    static void startGame(String mainClass, String[] args) throws Throwable {
        Class<?> target = LoaderLaunch.mainClass(mainClass);
        if (target.getModule().isNamed()) Thread.currentThread().setContextClassLoader(target.getClassLoader());
        Method main = target.getMethod("main", String[].class);
        try {
            main.invoke(null, (Object) args);
        } catch (java.lang.reflect.InvocationTargetException failure) {
            throw failure.getCause();
        }
        // The game is over once its main returns: a quit, or a failure Minecraft only logged (such as window
        // creation). Leftover non-daemon threads would otherwise keep a dark application open.
        System.out.println("launcher: game main returned; closing the application");
        System.exit(0);
    }
}
