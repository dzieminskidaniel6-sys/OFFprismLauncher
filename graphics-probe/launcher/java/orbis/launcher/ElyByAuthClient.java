package orbis.launcher;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.UUID;

import com.google.gson.JsonObject;
import com.google.gson.JsonParser;

/** Ely.by Yggdrasil authentication and the authlib-injector bridge used by Minecraft itself. */
final class ElyByAuthClient {
    static final String AUTH_ROOT = "https://authserver.ely.by";
    private static final String INJECTOR_API = "https://authlib-injector.yushi.moe/artifact/latest.json";
    private static final int MAX_RESPONSE = 1024 * 1024;
    private static final int MAX_INJECTOR = 16 * 1024 * 1024;

    static final class TwoFactorRequiredException extends IOException {
        private static final long serialVersionUID = 1L;
        TwoFactorRequiredException() { super("Ely.by requires a two-factor authentication code."); }
    }

    private record Reply(int status, JsonObject body) { }
    private final AccountStore accounts;

    ElyByAuthClient(AccountStore accounts) { this.accounts = accounts; }

    AccountStore.Session authenticate(String username, String password) throws IOException {
        return authenticate(username, password, "");
    }

    AccountStore.Session authenticate(String username, String password, String totp) throws IOException {
        if (username == null || username.isBlank() || username.length() > 254
                || username.codePoints().anyMatch(Character::isISOControl))
            throw new IOException("Enter a valid Ely.by username or email.");
        if (password == null || password.isEmpty() || password.length() > 1024)
            throw new IOException("Enter your Ely.by password.");
        if (totp != null && !totp.isBlank() && !totp.matches("[0-9]{6,8}"))
            throw new IOException("The two-factor code must contain 6–8 digits.");
        String clientToken = UUID.randomUUID().toString();
        String submittedPassword = password + (totp == null || totp.isBlank() ? "" : ":" + totp);
        JsonObject request = new JsonObject();
        request.addProperty("username", username.strip());
        request.addProperty("password", submittedPassword);
        request.addProperty("clientToken", clientToken);
        request.addProperty("requestUser", true);
        Reply reply = post("authenticate", request);
        if (reply.status != 200) {
            if (requiresTotp(reply.body)) throw new TwoFactorRequiredException();
            throw protocolError("Ely.by sign-in failed", reply);
        }
        AccountStore.Session session = parseSession(reply.body, clientToken);
        accounts.putElyBy(session.uuid(), session.username(), session.accessToken(), clientToken);
        return session;
    }

    /** Best-effort remote revocation; local sign-out remains possible while offline. */
    void invalidate(String accountId) throws IOException {
        AccountStore.ElyByCredential credential = accounts.elyByCredential(accountId);
        JsonObject request = new JsonObject();
        request.addProperty("accessToken", credential.accessToken());
        request.addProperty("clientToken", credential.clientToken());
        Reply reply = post("invalidate", request);
        if (reply.status != 204 && reply.status != 200)
            throw protocolError("Could not revoke Ely.by session", reply);
    }

    AccountStore.Session refresh(String accountId) throws IOException {
        AccountStore.ElyByCredential credential = accounts.elyByCredential(accountId);
        JsonObject request = new JsonObject();
        request.addProperty("accessToken", credential.accessToken());
        request.addProperty("clientToken", credential.clientToken());
        request.addProperty("requestUser", true);
        Reply reply = post("refresh", request);
        if (reply.status != 200) {
            if (reply.status == 403 || reply.status == 401) {
                try { accounts.clearElyByCredential(accountId); } catch (IOException ignored) { }
                throw new IOException("Your Ely.by session expired. Sign in again.");
            }
            throw protocolError("Could not refresh Ely.by sign-in", reply);
        }
        AccountStore.Session session = parseSession(reply.body, credential.clientToken());
        if (!accountId.equals("elyby-" + session.uuid()))
            throw new IOException("Ely.by returned a different Minecraft profile. Sign in again.");
        accounts.rotateElyByCredential(accountId, session.accessToken(), credential.clientToken());
        return session;
    }

    private static AccountStore.Session parseSession(JsonObject body, String clientToken) throws IOException {
        try {
            String accessToken = required(body, "accessToken");
            String returnedClient = optional(body, "clientToken");
            if (!returnedClient.isBlank() && !clientToken.equals(returnedClient))
                throw new IOException("Ely.by changed the client token.");
            JsonObject profile = body.getAsJsonObject("selectedProfile");
            String uuid = AccountStore.compactUuid(required(profile, "id"));
            String username = required(profile, "name");
            if (username.length() > 64 || username.codePoints().anyMatch(Character::isISOControl))
                throw new IOException("Ely.by returned an invalid profile name.");
            return new AccountStore.Session(username, uuid, accessToken, "mojang", "", "");
        } catch (RuntimeException invalid) {
            throw new IOException("Ely.by returned an incomplete authentication response.");
        }
    }

    private static Reply post(String endpoint, JsonObject payload) throws IOException {
        return request(AUTH_ROOT + "/auth/" + endpoint, payload.toString());
    }

    private static Reply request(String address, String payload) throws IOException {
        HttpURLConnection connection = null;
        try {
            URI uri = URI.create(address);
            if (!"https".equalsIgnoreCase(uri.getScheme()) || !"authserver.ely.by".equalsIgnoreCase(uri.getHost()))
                throw new IOException("Refusing an untrusted Ely.by endpoint.");
            connection = (HttpURLConnection) new URL(address).openConnection();
            connection.setRequestMethod("POST");
            connection.setConnectTimeout(10000);
            connection.setReadTimeout(15000);
            connection.setDoOutput(true);
            connection.setRequestProperty("Content-Type", "application/json; charset=utf-8");
            connection.setRequestProperty("Accept", "application/json");
            byte[] bytes = payload.getBytes(StandardCharsets.UTF_8);
            connection.setFixedLengthStreamingMode(bytes.length);
            try (OutputStream out = connection.getOutputStream()) { out.write(bytes); }
            int status = connection.getResponseCode();
            InputStream stream = status >= 400 ? connection.getErrorStream() : connection.getInputStream();
            byte[] response = stream == null ? new byte[0] : readBounded(stream, MAX_RESPONSE);
            JsonObject body = response.length == 0 ? new JsonObject()
                    : JsonParser.parseString(new String(response, StandardCharsets.UTF_8)).getAsJsonObject();
            return new Reply(status, body);
        } catch (IllegalArgumentException invalid) {
            throw new IOException("Ely.by returned invalid JSON.");
        } finally { if (connection != null) connection.disconnect(); }
    }

    private static boolean requiresTotp(JsonObject body) {
        String message = (optional(body, "errorMessage") + " " + optional(body, "cause") + " "
                + optional(body, "error")).toLowerCase(java.util.Locale.ROOT);
        return message.contains("totp") || message.contains("two-factor") || message.contains("two factor")
                || message.contains("2fa");
    }

    private static IOException protocolError(String prefix, Reply reply) {
        String detail = optional(reply.body, "errorMessage");
        if (detail.isBlank()) detail = optional(reply.body, "error");
        if (detail.isBlank()) detail = "HTTP " + reply.status;
        String clean = detail.replaceAll("[\\r\\n\\p{Cntrl}]", " ").strip();
        return new IOException(prefix + ": " + (clean.length() > 180 ? clean.substring(0, 180) : clean));
    }

    private static String required(JsonObject object, String key) throws IOException {
        String value = optional(object, key);
        if (value.isBlank()) throw new IOException("Ely.by response is missing " + key + ".");
        return value;
    }

    private static String optional(JsonObject object, String key) {
        try { return object.has(key) && !object.get(key).isJsonNull() ? object.get(key).getAsString() : ""; }
        catch (RuntimeException invalid) { return ""; }
    }

    private static byte[] readBounded(InputStream input, int limit) throws IOException {
        try (InputStream in = input; ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[8192];
            int total = 0, count;
            while ((count = in.read(buffer)) != -1) {
                total += count;
                if (total > limit) throw new IOException("Response is too large.");
                out.write(buffer, 0, count);
            }
            return out.toByteArray();
        }
    }

    /** Fetches the injector only over HTTPS and verifies it against the publisher's SHA-256 manifest. */
    static java.util.List<String> authlibInjectorOptions(Path home) throws IOException {
        Path directory = home.resolve("compat");
        Path jar = directory.resolve("authlib-injector.jar");
        JsonObject metadata = getInjectorMetadata();
        String download = required(metadata, "download_url");
        String expected = required(requiredObject(metadata, "checksums"), "sha256").toLowerCase(java.util.Locale.ROOT);
        if (!expected.matches("[0-9a-f]{64}")) throw new IOException("Invalid authlib-injector checksum metadata.");
        if (Files.isRegularFile(jar, java.nio.file.LinkOption.NOFOLLOW_LINKS)
                && hex(sha256(LauncherFiles.read(jar, MAX_INJECTOR))).equals(expected)) {
            return java.util.List.of("-javaagent:" + jar.toAbsolutePath().normalize() + "=ely.by");
        }
        byte[] bytes = downloadInjector(download);
        if (!hex(sha256(bytes)).equals(expected)) throw new IOException("authlib-injector checksum verification failed.");
        Files.createDirectories(directory);
        LauncherFiles.write(jar, bytes, true);
        return java.util.List.of("-javaagent:" + jar.toAbsolutePath().normalize() + "=ely.by");
    }

    private static JsonObject getInjectorMetadata() throws IOException {
        HttpURLConnection connection = null;
        try {
            connection = (HttpURLConnection) new URL(INJECTOR_API).openConnection();
            connection.setConnectTimeout(10000);
            connection.setReadTimeout(15000);
            connection.setRequestProperty("Accept", "application/json");
            int status = connection.getResponseCode();
            if (status != 200) throw new IOException("Could not fetch authlib-injector release metadata (HTTP " + status + ").");
            return JsonParser.parseString(new String(readBounded(connection.getInputStream(), 65536),
                    StandardCharsets.UTF_8)).getAsJsonObject();
        } catch (RuntimeException invalid) { throw new IOException("Invalid authlib-injector release metadata."); }
        finally { if (connection != null) connection.disconnect(); }
    }

    private static byte[] downloadInjector(String address) throws IOException {
        HttpURLConnection connection = null;
        try {
            URI uri = URI.create(address);
            if (!"https".equalsIgnoreCase(uri.getScheme()) || uri.getHost() == null
                    || !(uri.getHost().equals("authlib-injector.yushi.moe") || uri.getHost().equals("github.com")
                    || uri.getHost().equals("objects.githubusercontent.com")))
                throw new IOException("Refusing an untrusted authlib-injector download URL.");
            connection = (HttpURLConnection) new URL(address).openConnection();
            connection.setConnectTimeout(15000);
            connection.setReadTimeout(30000);
            int status = connection.getResponseCode();
            if (status != 200) throw new IOException("Could not download authlib-injector (HTTP " + status + ").");
            return readBounded(connection.getInputStream(), MAX_INJECTOR);
        } finally { if (connection != null) connection.disconnect(); }
    }

    private static JsonObject requiredObject(JsonObject object, String key) throws IOException {
        try { return object.getAsJsonObject(key); }
        catch (RuntimeException invalid) { throw new IOException("Invalid injector checksum metadata."); }
    }

    private static byte[] sha256(byte[] bytes) throws IOException {
        try { return MessageDigest.getInstance("SHA-256").digest(bytes); }
        catch (NoSuchAlgorithmException unavailable) { throw new IOException("SHA-256 is unavailable."); }
    }

    private static String hex(byte[] bytes) {
        StringBuilder out = new StringBuilder(bytes.length * 2);
        for (byte value : bytes) out.append(String.format(java.util.Locale.ROOT, "%02x", value & 0xff));
        return out.toString();
    }
}
