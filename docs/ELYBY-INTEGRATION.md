# Ely.by authentication integration

Status: implementation plan; this document does not claim that Ely.by login is implemented.

## Goal

Add Ely.by as a first-class account provider without requiring a Microsoft account. Keep Microsoft login as an optional provider unless a later product decision removes it. Ely.by accounts authenticate only with servers configured for Ely.by/Yggdrasil; this is not Microsoft/Mojang account federation.

## Protocol

Ely.by documents its Minecraft authentication service at `https://authserver.ely.by`.

Launcher authentication:
- `POST /auth/authenticate`: JSON containing `username`, `password`, a stable per-installation `clientToken`, and `requestUser: true`.
- Parse `accessToken`, `clientToken`, `selectedProfile.id`, and `selectedProfile.name`.
- Handle 2FA explicitly. Ely.by returns HTTP 401 with `errorMessage` indicating that the account is protected by two-factor authentication; retry only after asking the user for a TOTP code and append it to the password as `password:token`.
- `POST /auth/refresh` refreshes an access token; `POST /auth/validate` validates it; `POST /auth/invalidate` revokes the token.
- Never log passwords, TOTP codes, access tokens, or request bodies containing credentials. Store tokens in the launcher's private credential directory using the existing atomic-write and symlink protections.

Game session authentication:
- Ely.by uses `/session/join`, `/session/hasJoined`, and `/session/profile/{uuid}`.
- The game client's authlib session endpoints must be redirected to Ely.by for Ely.by sessions. Merely authenticating in the launcher is insufficient: without session-server routing, Ely.by multiplayer authentication and Ely.by skin/profile lookup will not work.
- Investigate the pinned authlib-injector approach or a compatible per-session authlib endpoint override. Do not globally redirect Microsoft sessions.
- Validate modern Minecraft versions and secure-profile/signature behavior against Ely.by's current documentation before claiming support.

## Required code changes

1. Add an account kind such as `elyby` to the account model; do not treat Ely.by as an offline account.
2. Add an Ely.by credential record containing the stable client token and refreshable access token. Keep secrets separate from account metadata.
3. Add an `ElyByAuthClient` with bounded HTTPS requests, response-size limits, timeouts, cancellation, strict JSON validation, and redacted diagnostics.
4. Implement add-account UI for username/email, password, and conditional TOTP prompt. Clear password/TOTP input buffers after use where practical.
5. Refresh Ely.by sessions before launch and return the selected Ely.by profile UUID/name and token.
6. Inject/configure the Ely.by session service for the launched game only. Preserve Microsoft behavior for Microsoft accounts.
7. Update account selection, removal, persistence migration, UI labels, troubleshooting, and tests.
8. Add mocked protocol tests for successful login, bad credentials, 2FA retry, malformed responses, refresh expiry, sign-out, credential-file permissions, and session endpoint selection.
9. Verify at least one Ely.by-compatible multiplayer server and skin lookup on a real PS4 before marking the feature stable.

## Existing repository constraints

- `AccountStore` currently recognizes Microsoft and offline account kinds; offline profiles are explicitly gated by a saved Microsoft-owned Java Edition account.
- `MicrosoftAuthClient` currently owns Microsoft device-code, Xbox, Minecraft Services, and refresh logic. Do not weaken its ownership checks as a shortcut for adding Ely.by.
- The current release workflow requires `ORBIS_MSA_CLIENT_ID` and the package also depends on pinned Orbis JDK/native-library artifacts. A first-party Ely.by login does not itself eliminate build dependencies or produce a PKG.
- Keep the work on a feature branch. Do not change the original upstream repository.

## Acceptance criteria

- A fresh install can add an Ely.by account without any Microsoft account or Microsoft client ID.
- A valid Ely.by account can install and launch a compatible Minecraft version.
- Ely.by-compatible servers accept the session and the player profile/skin resolves.
- Microsoft account flow continues to work unchanged when retained.
- No passwords or tokens appear in logs, crash reports, or Git history.
- CI tests pass and a signed/validated PS4 PKG is produced before announcing a downloadable build.
