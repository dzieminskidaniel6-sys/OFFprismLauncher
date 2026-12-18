package orbis.launcher;

import java.io.IOException;
import java.nio.file.Path;

/** Selects the correct identity provider for Ely.by and offline accounts. */
final class AccountSessions {
    private AccountSessions() { }

    static AccountStore.Session refresh(AccountStore accounts, Path home, String accountId) throws IOException {
        AccountStore.Account account = accounts.get(accountId);
        if (account == null) throw new IOException("The selected account no longer exists.");
        return switch (account.kind()) {
            case "elyby" -> new ElyByAuthClient(accounts).refresh(accountId);
            case "offline" -> accounts.offlineSession(accountId);
            default -> throw new IOException("Unsupported account provider.");
        };
    }
}
