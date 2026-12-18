#!/usr/bin/env python3
"""Contract checks for bounded native startup failures and the next-launch error note."""

from pathlib import Path

root = Path(__file__).resolve().parents[1]
launcher = (root / "launcher.c").read_text()
readme = (root / "tools/runner-files-README.txt").read_text()
lines = launcher.splitlines()

for token in (
    "STARTUP_ERROR_REPORT",
    "PARK_ON_ERROR_CONTROL",
    "STARTUP_ERROR_DISPLAY_SECONDS",
    "write_startup_error",
    "park_indefinitely",
    "stage=%s result=%d time=%lld",
    'write_startup_error("jni-create-vm", (int)result)',
    "time(NULL) >= deadline",
):
    assert token in launcher, token

assert "startup-error.txt" in readme
assert "park-on-error" in readme
assert "clear_startup_error" not in launcher, "the Java launcher, not the native runner, consumes the note"

# Every fatal park must be followed by an exit. Otherwise the bounded park falls through into
# code that dereferences a NULL VM or an uninitialised JNI environment.
parks = [index for index, line in enumerate(lines) if "park_after_error();" in line]
assert len(parks) == 9, parks
for index in parks:
    assert any("return 3;" in line for line in lines[index + 1:index + 4]), index

# The old indefinite loop remains available only as an explicit diagnostic mode.
assert "if (park) park_indefinitely();" in launcher
assert "if (indefinite) park_indefinitely();" in launcher

print("Startup error report contract passed")
