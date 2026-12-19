# Version and release timeline

Oldest to newest. This is documentation only: the four existing GitHub releases
and tags are not edited, moved, deleted or republished. All published PKGs use
the internal application version `01.06`; their tags identify different source
commits and fixes. There are no published `01.00`–`01.05` GitHub releases in this
repository, so none are invented here.

## 1. `elyby-v01.06-c399b43`

- Published: 2026-12-17 23:38 UTC.
- Source: commit `c399b43`.
- PKG SHA-256: `52a4fe52369c599f57fb24f3c7b44b91ab2525e6d558e9a4e895ff494ab14125`.
- What it was: first Ely.by-only CI build after removing Microsoft sign-in
  implementation and build-secret requirements.
- Status: superseded. Its old title incorrectly claimed PS4 hardware
  verification; the release was later corrected and marked prerelease. It did
  not prove console launch or Ely.by online play.
- Release: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases/tag/elyby-v01.06-c399b43

## 2. `elyby-v01.06-d4e7935`

- Published: 2026-12-18 13:00 UTC.
- Source: commit `d4e7935`.
- PKG SHA-256: `13bf8922c138e85f775edb4c21dd8956f352951193b7fb0e963cc6cce19acb2e`.
- What changed: visible bounded startup errors, actionable unsupported Java
  agent failure before JNI VM creation, and broader JVM error reporting.
- Validation: Actions `50296849129` passed `checks`, `assets` and `package`;
  `pkg_validate --verbose` reported no failures.
- Status: prerelease, not console-tested.
- Release: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases/tag/elyby-v01.06-d4e7935

## 3. `offprism-ps4fat-v01.06-66b3779`

- Published: 2026-12-18 15:25 UTC.
- Source: commit `66b3779` on `fix/early-launcher-diagnostics`.
- PKG SHA-256: `afddf44c8afed9f006550dc20f4bdef821efe767c97a5ceece147ce4fe87bfe5`.
- What changed: centralized append-only diagnostics at
  `/data/orbis-jdk/logs/offprism.log` and removal of Microsoft build-secret
  dependencies.
- Validation: Actions `50318416056` passed `checks`, `assets` and `package`;
  `pkg_validate --verbose` passed with standard PS4 Fat attributes.
- Status: prerelease, not console-tested.
- Release: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases/tag/offprism-ps4fat-v01.06-66b3779

## 4. `offprism-black-screen-fix-245b6df`

- Published: 2026-12-18 16:50 UTC.
- Source: commit `245b6df` on `fix/early-launcher-diagnostics`.
- PKG SHA-256: `0b7a688aac74c91c8e0f2c527893eff440b030cbc92734d07287220c06c19d8d`.
- What changed: native preflight rejects unsupported `-javaagent` JVM options
  before `JNI_CreateJavaVM`, turning a silent JNI failure/black frame into a
  visible credential-free error. Launcher startup-stage mapping was updated.
- Validation: Actions `50332233509` passed `checks`, `assets` and `package`.
- Status: newest published prerelease; not console-tested.
- Release: https://github.com/dzieminskidaniel6-sys/OFFprismLauncher/releases/tag/offprism-black-screen-fix-245b6df

## 5. Pending `01.07` — `fix/upgrade-without-uninstall`

- Source branch: `fix/upgrade-without-uninstall`.
- Internal version: `01.07`; title ID and content ID are unchanged so the PKG
  installs over an older version without uninstalling it.
- What changed: guarded cold-start repair for stale installed runner state,
  automatic permission repair, CI coverage for the repair, and regression tests
  locking the upgrade version and package identity.
- Status: not published. Publish only after a fresh Actions run passes and the
  PKG checksum is verified. Do not overwrite any older release or tag.
