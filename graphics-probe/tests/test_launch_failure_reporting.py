#!/usr/bin/env python3
"""Source contract for visible, credential-free launch failure reporting."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
preparation = (ROOT / "launcher/java/orbis/launcher/LaunchPreparation.java").read_text()
launcher = (ROOT / "launcher/java/orbis/launcher/Launcher.java").read_text()
stage = (ROOT / "launcher/java/orbis/launcher/LaunchStage.java").read_text()

agent_check = preparation.index("JavaAgentSupport.requireJavaAgents")
injector = preparation.index("ElyByAuthClient.authlibInjectorOptions")
assert agent_check < injector, "Ely.by must check java.instrument before downloading a Java agent"
assert "launchRuntime != null ? launchRuntime : config.runtimes.fallback" in preparation, \
    "the default runner must be checked too"
assert "LaunchStage.enter(\"java-agent-capability-check\")" in preparation

assert "readStartupError(config.runnerRoot.resolve(\"startup-error.txt\"))" in launcher
assert "catch (Throwable failed)" in launcher, "all launch errors must reach the UI"
assert "Cannot start at \" + LaunchStage.last()" in launcher
assert "Files.deleteIfExists(file)" in launcher, "startup notes are one-shot"
assert "stage=unsupported-java-agent" in launcher, "agent startup failure has an actionable UI message"
assert "stage=jni-create-vm" in launcher, "JNI startup failure has an actionable UI message"
assert "A-Za-z0-9=" in launcher and "text.matches(" in launcher, "startup notes are allowlisted before display"
assert "Instant.now()" in stage and "credential-free" in stage

print("Launch failure reporting contract passed")
