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
        // Start logging before config/continuation recovery: failures in either stage used to
        // escape before launcher.log existed, leaving early startup crashes without a trace.
        Path logHome = Path.of("/data/orbis-jdk/logs");
        keepLog(logHome.resolve("offprism.log"));
        keepLog(logHome.resolve("orbis-runner.log"));
        LauncherConfig config;
        try {
            InstallContinuation.recover(Path.of(System.getProperty("orbis.launcher.home","/data/orbis-jdk/launcher")),
                    Path.of(System.getProperty("orbis.runner.root","/data/orbis-jdk/runner")));
            config = LauncherConfig.load();
        }
        catch (java.io.IOException | RuntimeException failure) {
            try {
                LaunchPreparation.recoverAfterConfigFailure(
                        Path.of(System.getProperty("orbis.launcher.home", "/data/orbis-jdk/launcher")),
                        Path.of(System.getProperty("orbis.runner.root", "/data/orbis-jdk/runner")));
            } catch (java.io.IOException recovery) { failure.addSuppressed(recovery); }
            throw failure;
        }
        // Logging is already active before configuration is loaded. Keep the native startup
        // diagnostic once, then append normal launcher diagnostics to the shared log.
        keepLog(config.home.resolve("launcher.log"));
        String notice = readStartupError(config.runnerRoot.resolve("startup-error.txt"));
        boolean gameStarted = false;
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
            // Authentication errors are sanitized by its backend. Never print arguments or tokens.
            notice = "Cannot start at " + LaunchStage.last() + ": " + failed.getMessage();
            System.err.println("launcher: launch failed at stage " + LaunchStage.last());
            // The full cause goes only to launcher.log, which is the diagnostic artifact players share.
            failed.printStackTrace();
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
            // Append-only diagnostics; the primary offprism log has a bounded one-generation rotation.
            Files.createDirectories(file.getParent());
            LauncherFiles.rejectSymlinks(file);
            if (file.getFileName().toString().equals("offprism.log") && Files.isRegularFile(file)
                    && Files.size(file) > 8L * 1024 * 1024) {
                Path previous = file.resolveSibling("offprism.log.1");
                Files.move(file, previous, java.nio.file.StandardCopyOption.REPLACE_EXISTING,
                        java.nio.file.StandardCopyOption.COPY_ATTRIBUTES);
            }
            java.io.OutputStream log = Files.newOutputStream(file,
                    java.nio.file.StandardOpenOption.CREATE, java.nio.file.StandardOpenOption.WRITE,
                    java.nio.file.StandardOpenOption.APPEND);
            System.setOut(new java.io.PrintStream(new Tee(System.out, log), true, StandardCharsets.UTF_8));
            System.setErr(new java.io.PrintStream(new Tee(System.err, log), true, StandardCharsets.UTF_8));
            System.out.println("launcher: started session=" + java.util.UUID.randomUUID()
                    + " timestamp=" + java.time.Instant.now());
        } catch (java.io.IOException unavailable) {
            System.err.println("launcher: no diagnostic log at " + file + ": " + unavailable);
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
            if (text.contains("stage=unsupported-java-agent"))
                return "Ely.by launch stopped: this PS4 Java runtime does not support Java agents/java.instrument. Use an offline profile until a compatible runtime is installed.";
            if (text.contains("stage=jni-create-vm"))
                return "Minecraft JVM failed to start. This runtime rejected the launch JVM options (including a possible Java agent). Check /data/orbis-jdk/logs/offprism.log and use an offline profile.";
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
