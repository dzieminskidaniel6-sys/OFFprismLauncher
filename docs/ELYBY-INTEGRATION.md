# Ely.by authentication integration

Status: first implementation committed on `feature/elyby-yggdrasil-auth`; build and console validation are still pending. The shipped Orbis runtimes (17, 21 and 25) do not declare `java.instrument`, so Ely.by Play is rejected before restart with an actionable message. This is not yet a stable release.

## Goal

Add Ely.by as a first-class account provider without requiring a Microsoft account. Keep Microsoft login as an optional provider unless a later product decision removes it. Ely.by accounts authenticate only with servers configured for Ely.by/Yggdrasil; this is not Microsoft/Mojang account federation.

## Protocol

Ely.by documents its Minecraft authentication service at `https://authserver.ely.by`.

Launcher authentication:
- `POST /auth/authenticate`: JSON containing `username`, `password`, a stable per-installation `clientToken`, and `requestUser: true`.
- Parse `accessToken`, `clientToken`, `selectedProfile.id`, and `selectedProfile.name`.
- Handle 2FA explicitly. Ely.by returns HTTP 401 with `errorMessage` indicating that the account is protected by two-factor authentication; retry only after asking the user for a TOTP code and append it to the password as `password:token`.
- `POST /auth/refresh` refreshes an access token. The implementation retains the Ely.by `clientToken` and rotates the saved access token.
- Never log passwords, TOTP codes, access tokens, or request bodies containing credentials. Store tokens in the launcher's private credential directory using the existing atomic-write and symlink protections.

Game session authentication:
- Ely.by uses `/session/join`, `/session/hasJoined`, and `/session/profile/{uuid}`.
- The game client's authlib session endpoints are redirected for Ely.by sessions using authlib-injector (`-javaagent:...=ely.by`). The injector is downloaded from its published artifact metadata and SHA-256 verified before use. The argument is added only to the Ely.by launch's temporary JVM options; Microsoft sessions are not redirected.
- Validate modern Minecraft versions and secure-profile/signature behavior against Ely.by's current documentation before claiming support.

## Required code changes

Implemented in the current branch:
1. `AccountStore` now recognizes `elyby` accounts and keeps Ely.by access/client tokens in a separate private credential file.
2. `ElyByAuthClient` implements username/password authentication, a conditional TOTP retry, refresh, response bounds/timeouts, HTTPS endpoint checks, and redacted error handling.
3. The Accounts page adds Ely.by account creation and masks password/TOTP text in the launcher's own entry dialog.
4. `AccountSessions` dispatches refresh to the correct provider. Ely.by does not satisfy the Microsoft ownership check and is not treated as offline.
5. `LaunchPreparation` checks the selected runtime's `release` file for `java.instrument` before preparing an Ely.by launch; without it, Play fails immediately with a clear message. When supported, it downloads authlib-injector metadata and the JAR, verifies SHA-256, and injects `ely.by` only for an Ely.by launch.
6. Host account-store tests cover persistence, token rotation, removal, and provider separation.

Still required before calling this stable:
- Execute the complete Java build and test suite with the pinned PS4 toolchain.
- Verify the Ely.by two-factor error response against the live API, including a real account with 2FA enabled.
- Build and publish an Orbis runtime that actually includes `java.instrument`, then confirm the Java instrumentation agent and test authlib-injector against the Minecraft versions this launcher offers. Until then, Ely.by online launch is blocked by the runtime.
- Verify Ely.by-compatible multiplayer and profile/skin lookup on a real PS4.
- Produce and validate the final PKG, then test installation and launch on the console.

## Existing repository constraints

- `AccountStore` currently recognizes Microsoft and offline account kinds; offline profiles are explicitly gated by a saved Microsoft-owned Java Edition account.
- `MicrosoftAuthClient` currently owns Microsoft device-code, Xbox, Minecraft Services, and refresh logic. Do not weaken its ownership checks as a shortcut for adding Ely.by.
- The current release workflow requires `ORBIS_MSA_CLIENT_ID` and the package also depends on pinned Orbis JDK/native-library artifacts. A first-party Ely.by login does not itself eliminate build dependencies or produce a PKG.
- Keep the work on a feature branch. Do not change the original upstream repository.

## Acceptance criteria

- A fresh install can add an Ely.by account without a Microsoft account or Microsoft client ID (implemented; pending live test).
- A valid Ely.by account can launch with its Yggdrasil session routed through authlib-injector (implemented; pending Orbis runtime and console test).
- Ely.by-compatible servers accept the session and the player profile/skin resolves (not yet verified on console).
- Microsoft account flow remains provider-specific and unchanged by the Ely.by session routing.
- No passwords or tokens are intentionally logged or committed.
- A validated PS4 PKG and real-console test are still required before announcing a downloadable build.
