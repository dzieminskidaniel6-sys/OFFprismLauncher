# Fresh install and upgrade guide (OFFprismLauncher)

Use only the newest validated PKG. Older releases remain available for history and
rollback, but they are not the recommended install.

## Which file to download

- Newest published release at the time of writing:
  `offprism-black-screen-fix-245b6df`.
- Download `Cyrene-Launcher-01.06.pkg` and `SHA256SUMS` from that release page.
- The next validated build will be `01.07`. Install it over an older PKG without
  uninstalling; the title ID and content ID are unchanged and the version is
  higher. Do not install two different PKGs side by side.

Release page: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases

## Verify before copying

On a computer, put the PKG and `SHA256SUMS` in the same folder and run:

```sh
sha256sum -c SHA256SUMS
```

Every listed file must report `OK`. If the PKG hash does not match, delete the
download and get it again. Do not install an unverified or renamed PKG.

## Install on the PS4

1. Copy the verified `.pkg` to a USB drive in a folder the console's package
   installer can read.
2. On the jailbroken PS4, open the package installer and select the PKG.
3. Install it. For an upgrade, install the newer PKG directly over the older
   one; do not delete the existing application data.
4. Launch `Cyrene Launcher` from the home screen.
5. On first start, the runner creates settings under `/data/orbis-jdk/runner`
   from `/app0/defaults`. Wait for the launcher screen; a cold start can take a
   little time while files are seeded.

## What is preserved on an upgrade

The installed package keeps settings in `/data/orbis-jdk`, while code and
defaults live in `/app0`. Accounts, instances, downloaded game files, license
records, saves and launcher logs must be preserved across updates. `01.07` adds
a guarded cold-start repair: when there is no valid fresh launch transaction, it moves stale
`main-class.txt`, `app-args.txt`, `target.jar` and `version.json` to `.stale`
names, restores reserved JVM options and installed launcher paths, and makes
settings writable. Before recovery, prepared `runner.conf` and
`jvm-options.txt` are backed up and stale launch markers are quarantined. A
valid fresh `next-start` or install continuation is left untouched so a real
launch is not interrupted. Accounts, instances, downloads, licenses and saves
are outside this repair and are preserved.

## Before downloading games or using Ely.by

- Ely.by sign-in is supported, but it is not proof of Minecraft ownership. New
  game downloads and offline profiles need a previously verified legacy
  Minecraft license record in the launcher data.
- The shipped Orbis runtimes do not declare `java.instrument`. Ely.by online
  play uses Authlib Injector as a Java agent, so online launch is blocked until
  a runtime with real Java-agent support is built, packaged and tested.
- An unsupported agent launch fails with a visible error instead of silently
  returning to a black screen on newer builds.

## If an older build black-screens

Use `01.07` or newer first; it automates the repair below. On an older build,
close the application and, after backing them up, move aside stale files under
`/data/orbis-jdk/runner`:

- `main-class.txt`
- `app-args.txt`
- `target.jar`
- `version.json`
- `runner.conf` and `jvm-options.txt` if they still point outside the installed
  package

Also remove a stale `/data/orbis-jdk/launcher/next-start` or
`launch-preparation.json` only if no launch is actually pending. Do not delete
accounts, instances, downloads, licenses or saves.

## Hardware status

PKG assembly, checksums and structural validation are real, but installation,
boot, display, controller/keyboard input, gameplay and live Ely.by login are
not verified by the build pipeline. Record console results and logs before
calling a release stable.
