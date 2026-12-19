"""First-start settings are exclusive; installed libraries follow the selected JDK."""
import ctypes
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Config(ctypes.Structure):
    _fields_ = [(name, ctypes.c_char * 512) for name in (
        'java_home', 'jar', 'working_directory', 'output_log', 'temporary_directory',
        'desktop_bundle', 'graphics_bundle', 'version_metadata', 'libraries')]
    _fields_ += [('debug', ctypes.c_int), ('display', ctypes.c_int), ('input_diagnostics', ctypes.c_int)]


with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    library = tmp / 'config.so'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    str(ROOT / 'tools/runner_config.c'), '-o', str(library)], check=True)
    api = ctypes.CDLL(str(library))
    error = ctypes.create_string_buffer(1024)
    api.runner_config_seed_defaults.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
    api.runner_config_repair_installed.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                                                   ctypes.c_char_p, ctypes.c_size_t]
    defaults, writable = tmp / 'defaults', tmp / 'data/runner'
    defaults.mkdir()
    (defaults / 'runner.conf').write_bytes(b'display=gpu\n')
    (defaults / 'jvm-options.txt').write_bytes(b'-Xmx1024m\n')
    assert api.runner_config_seed_defaults(str(defaults).encode(), str(writable).encode(), error, len(error)) == 0, error.value
    assert (writable / 'runner.conf').read_bytes() == b'display=gpu\n'
    (writable / 'runner.conf').write_bytes(b'user configuration\n')
    assert api.runner_config_seed_defaults(str(defaults).encode(), str(writable).encode(), error, len(error)) == 0
    assert (writable / 'runner.conf').read_bytes() == b'user configuration\n'
    (defaults / 'jvm-options.txt').unlink()
    (writable / 'jvm-options.txt').unlink()
    assert api.runner_config_seed_defaults(str(defaults).encode(), str(writable).encode(), error, len(error)) < 0
    assert not (writable / 'jvm-options.txt').exists(), 'failed copy left a partial settings file'
    for version in (17, 21, 25):
        # JDK 17 is packaged; 21 and 25 are downloaded. Earlier packages' paths move onto these.
        home = (b'/app0/runtimes/jdk17' if version == 17 else f'/data/orbis-jdk/runtimes/jdk{version}'.encode())
        for configured in (f'/data/orbis-jdk/jdk{version}/release-desktop/', f'/app0/runtimes/jdk{version}',
                           f'/data/orbis-jdk/runtimes/jdk{version}'):
            config = Config()
            config.java_home = configured.encode()
            config.graphics_bundle = b'/data/orbis-jdk/graphics'
            config.jar = f'/app0/runtimes/jdk{version}/lib/orbis/graphics/lib/orbis-launcher.jar'.encode()
            assert api.runner_config_installed(ctypes.byref(config), error, len(error)) == 0, error.value
            assert config.java_home == home, (configured, config.java_home)
            assert config.graphics_bundle == b'/app0/orbis/graphics'
            assert config.desktop_bundle == b'/app0/orbis/desktop'
            assert config.jar == b'/app0/orbis/graphics/lib/orbis-launcher.jar'
    config.jar = b'/data/orbis-jdk/launcher/versions/1.21.1/client.jar'
    config.java_home = b'/data/orbis-jdk/runtimes/jdk21'
    assert api.runner_config_installed(ctypes.byref(config), error, len(error)) == 0
    assert config.jar == b'/data/orbis-jdk/launcher/versions/1.21.1/client.jar', 'a game JAR is kept'
    config.java_home = b'/data/orbis-jdk/runtimes/jdk18'
    assert api.runner_config_installed(ctypes.byref(config), error, len(error)) < 0
    config.java_home = b'/unknown/runtime'
    assert api.runner_config_installed(ctypes.byref(config), error, len(error)) < 0

    # A cold start repairs stale probe/game state but never user data or a pending launch.
    repair_defaults = tmp / 'repair-defaults'
    repair_defaults.mkdir()
    default_conf = (b'java_home=/app0/runtimes/jdk17\n'
                    b'jar=/app0/orbis/graphics/lib/orbis-launcher.jar\n'
                    b'version_metadata=/app0/manifests/launcher.json\n'
                    b'display=gpu\n')
    default_options = b'-Xmx1024m\n-Dorbis.graphics.arenaMib=1536\n'
    (repair_defaults / 'runner.conf').write_bytes(default_conf)
    (repair_defaults / 'jvm-options.txt').write_bytes(default_options)
    stale_conf = (b'java_home=/data/orbis-jdk/runtimes/jdk18\n'
                  b'jar=/data/orbis-jdk/runner/target.jar\n'
                  b'version_metadata=/data/orbis-jdk/runner/version.json\n'
                  b'graphics_bundle=/data/orbis-jdk/graphics\n'
                  b'display=gpu\n')
    stale_options = b'-Djava.home=/data/orbis-jdk/runtimes/jdk18\n-Xmx1024m\n'

    def prepare_stale(home_name):
        runner = tmp / home_name / 'runner'
        launcher = tmp / home_name / 'launcher'
        runner.mkdir(parents=True)
        launcher.mkdir()
        for name in ('runner.conf', 'jvm-options.txt', 'main-class.txt', 'app-args.txt',
                     'target.jar', 'version.json'):
            (runner / name).write_bytes(stale_conf if name == 'runner.conf' else
                                        stale_options if name == 'jvm-options.txt' else b'stale\n')
        return runner, launcher

    runner, launcher = prepare_stale('repair-cold')
    for name, payload in (('accounts.json', b'elyby account\n'),
                          ('instances.json', b'instance\n'),
                          ('licenses.json', b'verified license\n')):
        (runner.parent / name).write_bytes(payload)
    (runner / 'downloads').mkdir()
    (runner / 'downloads' / 'client.jar').write_bytes(b'download\n')
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) > 0, error.value
    repaired = (runner / 'runner.conf').read_bytes()
    assert b'java_home=/app0/runtimes/jdk17\n' in repaired
    assert b'jar=/app0/orbis/graphics/lib/orbis-launcher.jar\n' in repaired
    assert b'version_metadata=/app0/manifests/launcher.json\n' in repaired
    assert b'graphics_bundle=/app0/orbis/graphics\n' in repaired
    assert b'display=gpu\n' in repaired, 'unrelated settings are preserved'
    assert (runner / 'runner.conf.stale').read_bytes() == stale_conf
    assert (runner / 'jvm-options.txt').read_bytes() == default_options
    assert (runner / 'jvm-options.txt.stale').read_bytes() == stale_options
    for name in ('main-class.txt', 'app-args.txt', 'target.jar', 'version.json'):
        assert not (runner / name).exists(), name
        assert (runner / (name + '.stale')).exists(), name
    for name, payload in (('accounts.json', b'elyby account\n'),
                          ('instances.json', b'instance\n'),
                          ('licenses.json', b'verified license\n')):
        assert (runner.parent / name).read_bytes() == payload, name
    assert (runner / 'downloads' / 'client.jar').read_bytes() == b'download\n'

    import json
    import time

    def write_launch_transaction(launcher, age_ms=0):
        preparation = '12345678-1234-1234-1234-123456789abc'
        request = {'schema_version': 1, 'instance_id': 'instance_1', 'account_id': 'offline_1',
                   'created_at': int(time.time() * 1000) - age_ms, 'preparation_id': preparation}
        encoded_request = json.dumps(request, separators=(',', ':')) + '\n'
        (launcher / 'next-start').write_text(encoded_request)
        journal = {'schema': 1, 'preparation_id': preparation, 'request': encoded_request,
                   'options_original': 'A' * 20_000, 'options_prepared': '',
                   'conf_original': '', 'conf_prepared': ''}
        (launcher / 'launch-preparation.json').write_text(json.dumps(journal, separators=(',', ':')))

    runner, launcher = prepare_stale('repair-pending-fresh')
    write_launch_transaction(launcher, age_ms=29_000)
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) == 0, error.value
    assert (runner / 'runner.conf').read_bytes() == stale_conf, 'a fresh prepared game launch is untouched'
    assert (launcher / 'next-start').exists() and (launcher / 'launch-preparation.json').exists()
    assert (runner / 'target.jar').exists(), 'a fresh prepared game launch keeps its target JAR'

    runner, launcher = prepare_stale('repair-installer-fresh')
    install_intent = '12345678-1234-1234-1234-123456789abc'
    (launcher / 'launch-preparation.json').write_text(json.dumps(
        {'schema': 1, 'preparation_id': install_intent, 'request': 'installer'}, separators=(',', ':')))
    (launcher / 'install-continuation.json').write_text(json.dumps(
        {'schema': 2, 'intent': install_intent, 'createdAt': int(time.time() * 1000)}, separators=(',', ':')))
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) == 0, error.value
    assert (runner / 'runner.conf').read_bytes() == stale_conf, 'a fresh installer runtime switch is untouched'
    assert (launcher / 'launch-preparation.json').exists() and (launcher / 'install-continuation.json').exists()

    runner, launcher = prepare_stale('repair-pending-stale')
    preserved = runner.parent / 'launcher'
    for name in ('accounts', 'instances', 'downloads', 'licenses', 'saves'):
        directory = preserved / name
        directory.mkdir(parents=True, exist_ok=True)
        (directory / 'sentinel').write_bytes((name + '-preserved').encode())
    game_file = preserved / 'instances/instance_1/versions/client.jar'
    game_file.parent.mkdir(parents=True)
    game_file.write_bytes(b'game-preserved')
    write_launch_transaction(launcher, age_ms=31_000)
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) > 0, error.value
    assert (runner / 'runner.conf').read_bytes() == default_conf, 'stale launch restores canonical runner defaults'
    assert (runner / 'jvm-options.txt').read_bytes() == default_options
    assert (runner / 'runner.conf.stale').read_bytes() == stale_conf, 'prepared runner.conf is backed up'
    assert (runner / 'jvm-options.txt.stale').read_bytes() == stale_options, 'prepared JVM options are backed up'
    assert not (launcher / 'next-start').exists() and not (launcher / 'launch-preparation.json').exists()
    assert (launcher / 'next-start.stale').exists() and (launcher / 'launch-preparation.json.stale').exists()
    assert (launcher / 'logs/startup-error').exists(), 'recovery writes credential-free startup evidence'
    for name in ('main-class.txt', 'app-args.txt', 'target.jar', 'version.json'):
        assert (runner / name).read_bytes() == b'stale\n', name + ' game/runner payload must be preserved'
    for name in ('accounts', 'instances', 'downloads', 'licenses', 'saves'):
        assert (preserved / name / 'sentinel').read_bytes() == (name + '-preserved').encode(), name
    assert game_file.read_bytes() == b'game-preserved'

    runner, launcher = prepare_stale('repair-pending-invalid')
    (launcher / 'next-start').write_text('{invalid')
    (launcher / 'launch-preparation.json').write_text('{}')
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) > 0, error.value
    assert (runner / 'runner.conf').read_bytes() == default_conf, 'invalid transaction restores defaults'
    assert (launcher / 'next-start.stale').exists() and (launcher / 'launch-preparation.json.stale').exists()

    runner, launcher = prepare_stale('repair-native-failed')
    write_launch_transaction(launcher, age_ms=2_000)
    (runner / 'startup-error.txt').write_text('stage=jvm-options-file result=-1 time=0\\n')
    assert api.runner_config_repair_installed(str(repair_defaults).encode(), str(runner).encode(),
                                              str(launcher).encode(), error, len(error)) > 0, error.value
    assert (runner / 'runner.conf').read_bytes() == default_conf, 'native startup failure recovers prepared state'
    assert (runner / 'startup-error.txt').exists(), 'native failure evidence remains for the Java launcher'
# The SDK libc's lstat (via fstatat) and link are ENOSYS stubs; first start then failed on the console.
import re
source = (ROOT / 'tools/runner_config.c').read_text()
assert not re.search(r'\b(lstat|fstatat|stat|link|linkat)\s*\(', source), 'runner_config.c must not use stat or link calls the Orbis libc stubs out'
launcher_source = (ROOT / 'launcher.c').read_text()
assert ('runner_config_repair_installed("/app0/defaults", RUNNER_ROOT, RUNNER_LAUNCH_HOME,'
        in launcher_source), 'native launcher must supply the launch transaction home'
header = (ROOT / 'tools/runner_config.h').read_text()
assert 'const char *launch_home' in header, 'repair declaration must match the launcher call'
print('Installed runtime selection, stale-state repair and data preservation passed')
