package orbis.launcher;

import java.io.IOException;
import java.nio.file.Path;

/** Selects the correct identity provider without treating Ely.by as offline or Microsoft. */
final class AccountSessions {
    private AccountSessions() { }

    static AccountStore.Session refresh(AccountStore accounts, Path home, String accountId) throws IOException {
        AccountStore.Account account = accounts.get(accountId);
        if (account == null) throw new IOException("The selected account no longer exists.");
        return switch (account.kind()) {
            case "elyby" -> new ElyByAuthClient(accounts).refresh(accountId);
            case "microsoft", "offline" -> new MicrosoftAuthClient(accounts, home).refresh(accountId);
            default -> throw new IOException("Unsupported account provider.");
        };
    }
}
