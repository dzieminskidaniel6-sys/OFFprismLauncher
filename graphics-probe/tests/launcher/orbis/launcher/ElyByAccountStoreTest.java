package orbis.launcher;

import java.nio.file.Files;
import java.nio.file.Path;

/** Ely.by profiles persist independently and never inherit Microsoft's ownership gate. */
public final class ElyByAccountStoreTest {
    private ElyByAccountStoreTest() { }

    public static void main(String[] args) throws Exception {
        Path root = args.length == 0 ? Files.createTempDirectory("elyby-account-store-") : Path.of(args[0]);
        Path home = root.resolve("home"), runner = root.resolve("runner");
        AccountStore store = new AccountStore(home, runner);
        String uuid = "0123456789abcdef0123456789abcdef";
        store.putElyBy(uuid, "ElyPlayer", "access-token-1", "client-token");
        String id = "elyby-" + uuid;
        check(store.get(id) != null && store.get(id).kind().equals("elyby"), "stores Ely.by account kind");
        check(store.defaultAccountId().equals(id), "first Ely.by account becomes default");
        check(store.hasOwnedMinecraft(), "Ely.by identity enables offline/install eligibility in Ely.by-only build");
        AccountStore.ElyByCredential saved = store.elyByCredential(id);
        check(saved.accessToken().equals("access-token-1") && saved.clientToken().equals("client-token"),
                "stores Ely.by tokens separately from Microsoft credentials");
        AccountStore reopened = new AccountStore(home, runner);
        check(reopened.resolveAccount("").id().equals(id), "Ely.by default survives restart");
        reopened.rotateElyByCredential(id, "access-token-2", "client-token");
        check(new AccountStore(home, runner).elyByCredential(id).accessToken().equals("access-token-2"),
                "rotated Ely.by token survives restart");
        reopened.remove(id);
        check(reopened.get(id) == null, "sign-out removes Ely.by account metadata");
        check(!Files.exists(home.resolve("accounts/credentials/" + id + ".json")),
                "sign-out removes Ely.by credential file");
        System.out.println("Ely.by account storage passed");
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
}
