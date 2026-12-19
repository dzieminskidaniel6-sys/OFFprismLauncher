# OFFprism Launcher — progress ledger

## Baseline (2026-12-18)

- Branch: `feature/elyby-yggdrasil-auth`, HEAD `c399b43`, clean working tree at start.
- Origin: `dzieminskidaniel6-sys/OFFprismLauncher`; upstream docs/brands this codebase as Cyrene Launcher.
- Existing PR: #1 (draft, "Implement Ely.by authentication and PS4 session routing") — do not merge without explicit approval.
- Existing published release: `elyby-v01.06-c399b43`. Its title falsely said "verified on ps4 fat 12xx" while its own notes said no console test happened; must be corrected.
- Prior CI succeeded (`checks`, `assets`, `package`; `pkg_validate --verbose` passed) and produced a real PKG asset (241,696,768 B, `sha256:52a4fe…14125`). Structural validation is not console verification.
- Baseline host tests:
  - `python3 -m unittest discover -s tools/tests -v`: 25 passed, 3 skipped, 1 error (`test_package_prerequisites_do_not_require_boot_jdk21`: host Python 3.14 vs pinned 3.12). Pre-existing environment mismatch.
  - Full pytest discovery over all suites: blocked by absent SDK/toolchain, pinned component checkouts, LWJGL jars and Python 3.12. No code failures observed before collection stopped.
  - `python3 graphics-probe/tests/test_launcher.py`: blocked because pinned component checkouts are absent (`../mesa-orbis` etc.; run `orbis bootstrap`).
- No launcher.log, runner log, crash report, thread dump or launch journal exists in the checkout, so P0 diagnosis is source/CI-evidence based, not a reproduced device log.

## Evidence gathered

- `docs/superpowers/reports/2026-10-10-forge-neoforge-validation.md`: the packaged Java 17 image omits `java.instrument`; Java-agent mods are unsupported.
- Downloaded `jre17`, `jre21` and `jre25` release files from the public `CyreneLauncher/orbis-openjdk` `download` release; all three `MODULES=` lists omit `java.instrument`.
- `ElyByAuthClient.authlibInjectorOptions()` returns `-javaagent:<jar>=ely.by`; `LaunchPreparation` previously added it for every Ely.by launch.
- `launcher.c` parked forever on `JNI_CreateJavaVM` and other fatal startup failures. With `display=gpu`, the last "Starting Minecraft..." frame remains on screen: matches the reported ~5-minute freeze.
- Audit of downloads: real SHA-1/SHA-256 verification, HTTP range resume, `206 Content-Range` checking, `.part` identity sidecars and atomic promote exist.
- Audit of input: USB keyboard/mouse via `sceKeyboard*`/`sceMouse*` exists, but mouse motion is exposed as absolute X/Y; no relative-delta API and no controller/Pad API were found.
- Audit of CI: genuine package path uses OpenOrbis SDK, pinned LibOrbisPkg, `create-fself`, `PkgTool.Core pkg_build` and `pkg_validate --verbose`; no fake PKG step. Console compatibility is explicitly not validated by CI.

## Status classification

| Requirement | Status | Evidence |
| --- | --- | --- |
| Genuine PS4 PKG from hosted CI | VERIFIED_FEASIBLE | Successful Actions run; `pkg_validate --verbose` passed. Structure only. |
| Actual Minecraft launch on PS4 hardware | NEEDS_HARDWARE_TEST | No PS4/console logs available here. |
| Ely.by online auth end-to-end | BLOCKED_BY_PLATFORM | All shipped Orbis runtimes omit `java.instrument`; `-javaagent` cannot work. Launch now fails early with an actionable message instead of freezing. |
| Offline/local profiles | IMPLEMENTED_NOT_FULLY_TESTED | Code and host tests exist; still needs console verification. |
| Downloads with SHA1/SHA256 + resume | IMPLEMENTED_NOT_FULLY_TESTED | Real hash checks and resume logic in `DownloadCache.java`; needs console test. |
| USB keyboard/mouse in launcher | PARTIALLY_IMPLEMENTED; NEEDS_HARDWARE_TEST | Mouse ABI inferred, not hardware verified. |
| USB mouse relative camera in Minecraft | PARTIALLY_IMPLEMENTED; NEEDS_HARDWARE_TEST | Absolute X/Y packets only; no relative-delta Java API. |
| Controller support | NOT_IMPLEMENTED | No Pad/UserService gamepad reads found. |
| Vulkan default | BLOCKED by policy | OpenGL remains default; Vulkan experimental until console verification. |
| Publish corrected release | user authorized | Must state "CI build, not console-tested"; never claim hardware verification. |

## Current milestone

P0 — launch failures are observable and bounded; unsupported Ely.by Java-agent launches are rejected before restart. Code complete; hosted rebuild and release publication are pending.

## Modified files

- `graphics-probe/launcher/java/orbis/launcher/JavaAgentSupport.java` (new): checks `release` for `java.instrument` and fails with an actionable message.
- `graphics-probe/launcher/java/orbis/launcher/LaunchStage.java` (new): timestamped, credential-free stage markers.
- `graphics-probe/launcher/java/orbis/launcher/LaunchPreparation.java`: stages, capability gate before authlib-injector download, effective-runtime fallback.
- `graphics-probe/launcher/java/orbis/launcher/Launcher.java`: reads one-shot native startup error, stages, catches `Throwable` so all failures reach the UI, full stack trace in `launcher.log`.
- `orbis-java-app/launcher.c`: bounded fatal park, `startup-error.txt`, `park-on-error` diagnostic override, explicit return after each fatal startup path.
- `orbis-java-app/tools/runner-files-README.txt`: documents the new error note and control file.
- `orbis-java-app/tests/test_startup_error_report.py` (new), `orbis-java-app/tests/test_runner_startup_watchdog.py`: native startup contract checks.
- `graphics-probe/tests/test_java_agent_support.py`, `test_launch_safety.py`, `test_launch_failure_reporting.py` (new): host checks for the gate, intent expiry/JVM validation, and reporting wiring.
- `README.md`, `docs/ELYBY-INTEGRATION.md`: honest platform limitations and next steps.
- `OFFPRISM_PROGRESS.md` (this file).

## Tests and results (after changes)

| Command | Result |
| --- | --- |
| `git diff --check` | PASS |
| `python3 graphics-probe/tests/test_java_agent_support.py` | PASS |
| `python3 graphics-probe/tests/test_launch_safety.py` | PASS |
| `python3 graphics-probe/tests/test_launch_failure_reporting.py` | PASS |
| `python3 orbis-java-app/tests/test_startup_error_report.py` | PASS |
| `python3 orbis-java-app/tests/test_runner_startup_watchdog.py` | PASS |
| `javac --release 17 -Xlint:all -Werror -encoding UTF-8 -cp <gson>:<xz> -sourcepath graphics-probe/launcher/java -d /tmp/opencode/javac-check graphics-probe/launcher/java/orbis/launcher/LaunchPreparation.java` | PASS |
| `python3 -m unittest discover -s tools/tests -v` | Still 25 passed, 3 skipped, 1 error (pre-existing Python 3.12 prerequisite) |
| Full host pytest / `test_launcher.py` / SDK native tests | Still blocked by the same missing pinned repositories, jars, SDK/toolchain and Python version; not a regression from these changes |
| Real PS4 install, launch, auth, input, gameplay | NOT RUN — no hardware/logs available |

## Known bugs and limitations

1. Ely.by online play is blocked until an Orbis runtime with `java.instrument` is built and verified; the launcher now fails fast rather than freezing.
2. Native startup failures are reported only on the *next* launcher start via `startup-error.txt`; a fatal launch still shows its last frame for ~12 s before exiting.
3. No real PS4 hardware or console logs: gameplay, camera/input and renderer claims remain unverified.
4. Mouse input exposes absolute X/Y, not reliable relative deltas; controller input is not implemented.
5. No inter-process lock around `.part`/`.part-id` downloads.
6. `VersionStore.ensure()` reads whole files into memory for hash checks (risk on 4 GB target).
7. New preflight depends on the runtime `release` file; if a future runtime includes the module but omits it from `MODULES=`, the check is conservative and rejects.

## Release (published)

- New release: `elyby-v01.06-d4e7935` — https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases/tag/elyby-v01.06-d4e7935
- Published `2026-12-18T13:00:37Z` as a **prerelease** (published, not a draft), targeting code commit `d4e7935`.
- PKG asset: `Cyrene-Launcher-01.06.pkg`, 241,696,768 bytes, `sha256:13bf8922c138e85f775edb4c21dd8956f352951193b7fb0e963cc6cce19acb2e`.
- CI run: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/actions/runs/50296849129 — `checks`, `assets`, `package` passed; `pkg_validate --verbose` reported `[OK]` for every digest/signature check and no `[FAIL]` entries.
- Downloaded artifact passed `sha256sum -c SHA256SUMS` locally.
- Old misleading release `elyby-v01.06-c399b43` was corrected to "CI build, not console-tested; superseded" and marked prerelease.

## Completed release tasks

- [x] Review final diff, commit `d4e7935`, and push normally to `origin/feature/elyby-yggdrasil-auth`.
- [x] Confirm `checks`, `assets`, `package` pass in Actions run 50296849129.
- [x] Download/verify the `cyrene-release-01.06` artifact and `SHA256SUMS`.
- [x] Correct the false hardware-verification title/body on `elyby-v01.06-c399b43`.
- [x] Publish `elyby-v01.06-d4e7935` with honest notes: CI-built, `pkg_validate` passed, not installed/tested on PS4, Ely.by online launch blocked by missing `java.instrument`.
- [x] Record the final release URL, tag and PKG checksum.

## Next exact actions (require PS4 hardware)

1. Install the PKG on the target CUH-12xx / FW 14.04 console and record whether installation succeeds.
2. Open the launcher offline; capture `launcher.log`, `orbis-runner.log`, `runner-debug.log` and any `startup-error.txt`.
3. Confirm USB keyboard/mouse behavior in the launcher, then test an offline single-player instance.
4. To enable Ely.by online play, build an Orbis runtime that includes `java.instrument`, publish it, update the runtime pin, and repeat authlib-injector testing on console.
5. Only after console evidence exists, promote a release out of prerelease and remove the "not console-tested" warning.

## In-place upgrade repair branch

- Branch: `fix/upgrade-without-uninstall`, based on `feature/elyby-yggdrasil-auth` at `94f0e81`.
- Owner's Cyrene PKG report: a black screen was fixed by deleting stale files under `/data/orbis-jdk` and making the remaining files writable. OFFprism shares this installed-state layout, so the same failure mode applies to older OFFprism installations.
- The native runner now performs a guarded cold-start repair: stale `main-class.txt`, `app-args.txt`, `target.jar` and `version.json` are renamed to `.stale`; reserved JVM options and installed launcher JAR/metadata/bundle values are restored from `/app0/defaults`; settings are made writable; every overwritten file is backed up. `next-start` and `launch-preparation.json` transactions suppress repair so a prepared game launch is never altered. Accounts, instances, downloads, licenses and saves are untouched.
- The package keeps `TITLE_ID=OJDK00003` and the same content ID. Default console version moves from `01.06` to `01.07`, so the new PKG installs over an older PKG without uninstalling it.
- Release `checks` now compile the native config module and run installed-runner startup/repair tests.
- Existing four releases and their tags are not edited, moved, deleted or republished. Any new release must be a deliberate, separately validated `01.07` release.
- Console upgrade behavior remains unverified until the owner installs `01.07` over the old version on CUH-1216B and reports the result.
