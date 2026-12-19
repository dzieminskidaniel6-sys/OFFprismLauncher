#define _POSIX_C_SOURCE 200809L
#include "runner_config.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int fail(char *error, size_t size, const char *format, ...) {
    va_list args;
    va_start(args, format);
    if (size) vsnprintf(error, size, format, args);
    va_end(args);
    return -1;
}
int runner_config_seed_defaults(const char *defaults, const char *root, char *error, size_t size) {
    char directory[RUNNER_PATH_CAPACITY];
    if (*root != '/' || strlen(root) >= sizeof(directory)) return fail(error, size, "invalid runner directory");
    strcpy(directory, root);
    for (char *part = directory + 1; ; ++part) {
        if (*part == '/' || !*part) {
            char saved = *part; *part = 0;
            if (mkdir(directory, 0777) < 0 && errno != EEXIST)
                return fail(error, size, "cannot create %s: %s", directory, strerror(errno));
            *part = saved;
            if (!saved) break;
        }
    }
    const char *names[] = {"runner.conf", "jvm-options.txt"};
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        char source[1024], target[1024], temporary[1100], buffer[4096];
        if (snprintf(source, sizeof(source), "%s/%s", defaults, names[i]) >= (int)sizeof(source) ||
            snprintf(target, sizeof(target), "%s/%s", root, names[i]) >= (int)sizeof(target))
            return fail(error, size, "runner defaults path too long");
        // Probe by opening: the SDK's lstat is musl's fstatat wrapper, which Orbis lacks (ENOSYS).
        int present = open(target, O_RDONLY);
        if (present >= 0) { close(present); continue; }
        if (errno != ENOENT) return fail(error, size, "cannot inspect %s: %s", target, strerror(errno));
        snprintf(temporary, sizeof(temporary), "%s.seed-XXXXXX", target);
        int out = mkstemp(temporary);
        if (out < 0) return fail(error, size, "cannot initialize %s: %s", target, strerror(errno));
        // mkstemp is owner-only; installed settings must remain visible and replaceable over FTP.
        if (fchmod(out, 0666) < 0) {
            int saved = errno;
            close(out);
            unlink(temporary);
            return fail(error, size, "cannot set permissions on %s: %s", target, strerror(saved));
        }
        int in = open(source, O_RDONLY), saved_errno = 0;
        if (in < 0) saved_errno = errno;
        while (!saved_errno) {
            ssize_t count = read(in, buffer, sizeof(buffer));
            if (count < 0) { if (errno == EINTR) continue; saved_errno = errno; break; }
            if (!count) break;
            ssize_t written = 0;
            while (written < count) {
                ssize_t result = write(out, buffer + written, (size_t)(count - written));
                if (result < 0 && errno == EINTR) continue;
                if (result <= 0) { saved_errno = result < 0 ? errno : EIO; break; }
                written += result;
            }
        }
        if (in >= 0 && close(in) < 0 && !saved_errno) saved_errno = errno;
        if (!saved_errno && fsync(out) < 0) saved_errno = errno;
        if (close(out) < 0 && !saved_errno) saved_errno = errno;
        if (saved_errno) {
            unlink(temporary);
            return fail(error, size, "cannot initialize %s: %s", target, strerror(saved_errno));
        }
        // The SDK libc's link is an ENOSYS stub; libkernel's rename is atomic. The probe above
        // skipped existing user settings, and only the runner writes them at first start.
        if (rename(temporary, target) < 0) {
            saved_errno = errno;
            unlink(temporary);
            return fail(error, size, "cannot publish %s: %s", target, strerror(saved_errno));
        }
    }
    return 0;
}

/* Cold-start repair of installed state. Earlier packages and graphics probes left runner JARs,
 * metadata and main-class overrides in /data/orbis-jdk/runner. The installed app keeps that writable
 * tree, so those overrides survived updates and could start an old target before the new launcher
 * loaded. A pending launch transaction is the only time those fields are intentional. */
static int file_present(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd >= 0) { close(fd); return 1; }
    if (errno == ENOENT) return 0;
    return -1;
}

static int read_file(const char *path, char *buffer, size_t capacity, size_t *length,
                     char *error, size_t size) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        if (errno == ENOENT) return 0;
        return fail(error, size, "cannot inspect %s: %s", path, strerror(errno));
    }
    size_t used = 0;
    for (;;) {
        if (used + 1 >= capacity) { close(fd); return fail(error, size, "%s is too large to repair", path); }
        ssize_t count = read(fd, buffer + used, capacity - used - 1);
        if (count < 0) {
            if (errno == EINTR) continue;
            int saved = errno; close(fd);
            return fail(error, size, "cannot read %s: %s", path, strerror(saved));
        }
        if (!count) break;
        used += (size_t)count;
    }
    if (close(fd) < 0) return fail(error, size, "cannot close %s: %s", path, strerror(errno));
    buffer[used] = 0;
    *length = used;
    return 1;
}

static int read_prefix(const char *path, char *buffer, size_t capacity) {
    char chunk[4096];
    const size_t max_journal_bytes = 1500000;
    if (!capacity) return -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    size_t used = 0, total = 0;
    unsigned char last = 0;
    for (;;) {
        ssize_t count = read(fd, chunk, sizeof(chunk));
        if (count < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -1;
        }
        if (!count) break;
        if (total + (size_t)count > max_journal_bytes) { close(fd); return -1; }
        for (ssize_t i = 0; i < count; ++i)
            if (chunk[i] != ' ' && chunk[i] != '\t' && chunk[i] != '\r' && chunk[i] != '\n')
                last = (unsigned char)chunk[i];
        size_t copy = (size_t)count;
        if (copy > capacity - used - 1) copy = capacity - used - 1;
        if (copy) { memcpy(buffer + used, chunk, copy); used += copy; }
        total += (size_t)count;
    }
    buffer[used] = 0;
    if (close(fd) < 0 || last != '}') return -1;
    return 1;
}

static int write_repaired(const char *target, const char *data, size_t length,
                          char *error, size_t size) {
    char temporary[1100];
    if (snprintf(temporary, sizeof(temporary), "%s.repair-XXXXXX", target) >= (int)sizeof(temporary))
        return fail(error, size, "repair path too long for %s", target);
    int out = mkstemp(temporary);
    if (out < 0) return fail(error, size, "cannot prepare repair for %s: %s", target, strerror(errno));
    if (fchmod(out, 0666) < 0) {
        int saved = errno; close(out); unlink(temporary);
        return fail(error, size, "cannot set permissions on %s: %s", target, strerror(saved));
    }
    size_t written = 0;
    while (written < length) {
        ssize_t result = write(out, data + written, length - written);
        if (result < 0 && errno == EINTR) continue;
        if (result <= 0) {
            int saved = result < 0 ? errno : EIO;
            close(out); unlink(temporary);
            return fail(error, size, "cannot write repair for %s: %s", target, strerror(saved));
        }
        written += (size_t)result;
    }
    if (fsync(out) < 0 || close(out) < 0) {
        int saved = errno; unlink(temporary);
        return fail(error, size, "cannot finish repair for %s: %s", target, strerror(saved));
    }
    if (rename(temporary, target) < 0) {
        int saved = errno; unlink(temporary);
        return fail(error, size, "cannot publish repair for %s: %s", target, strerror(saved));
    }
    return 0;
}

static int move_aside(const char *path, char *error, size_t size) {
    int present = file_present(path);
    if (present <= 0) return present;
    char backup[1100];
    for (unsigned i = 0; ; ++i) {
        int written = i ? snprintf(backup, sizeof(backup), "%s.stale-%u", path, i)
                        : snprintf(backup, sizeof(backup), "%s.stale", path);
        if (written < 0 || (size_t)written >= sizeof(backup))
            return fail(error, size, "backup path too long for %s", path);
        int occupied = file_present(backup);
        if (occupied < 0) return fail(error, size, "cannot inspect backup %s", backup);
        if (!occupied) break;
        if (i == 99) return fail(error, size, "too many stale backups for %s", path);
    }
    // Old probe files can be read-only from FTP; make the rename possible when the app owns them.
    (void)chmod(path, 0666);
    if (rename(path, backup) < 0)
        return fail(error, size, "cannot preserve %s: %s", path, strerror(errno));
    return 1;
}

static void trim_range(const char **first, const char **last) {
    while (*first < *last && (**first == ' ' || **first == '\t' || **first == '\r')) ++*first;
    while (*last > *first && ((*last)[-1] == ' ' || (*last)[-1] == '\t' || (*last)[-1] == '\r')) --*last;
}

static int trimmed_equal(const char *first, const char *last, const char *expected) {
    size_t length = strlen(expected);
    return (size_t)(last - first) == length && !strncmp(first, expected, length);
}

static int installed_java_home(const char *first, const char *last) {
    if (trimmed_equal(first, last, "/app0/runtimes/jdk17") ||
        trimmed_equal(first, last, RUNNER_DOWNLOADED_RUNTIMES "/jdk21") ||
        trimmed_equal(first, last, RUNNER_DOWNLOADED_RUNTIMES "/jdk25")) return 1;
    /* Earlier portable paths are migrated in memory by runner_config_installed. */
    return trimmed_equal(first, last, "/data/orbis-jdk/jdk17") ||
           trimmed_equal(first, last, "/data/orbis-jdk/jdk21") ||
           trimmed_equal(first, last, "/data/orbis-jdk/jdk25") ||
           trimmed_equal(first, last, "/data/orbis-jdk/jdk");
}

static int repair_conf(const char *root, char *error, size_t size) {
    char path[1024], source[8192], result[8192];
    if (snprintf(path, sizeof(path), "%s/runner.conf", root) >= (int)sizeof(path))
        return fail(error, size, "runner configuration path too long");
    size_t length = 0;
    int present = read_file(path, source, sizeof(source), &length, error, size);
    if (present <= 0) return present;
    size_t used = 0;
    int changed = 0;
    for (char *cursor = source; cursor < source + length; ) {
        char *end = strchr(cursor, '\n');
        if (!end) end = source + length;
        char *next = end < source + length ? end + 1 : end;
        const char *first = cursor, *last = end;
        trim_range(&first, &last);
        const char *replacement = NULL;
        if (last - first >= 10 && !strncmp(first, "java_home=", 10)) {
            const char *value = first + 10;
            trim_range(&value, &last);
            if (!installed_java_home(value, last)) replacement = "/app0/runtimes/jdk17";
        } else if (last - first >= 4 && !strncmp(first, "jar=", 4)) {
            const char *value = first + 4;
            trim_range(&value, &last);
            if (!trimmed_equal(value, last, RUNNER_LAUNCHER_JAR)) replacement = RUNNER_LAUNCHER_JAR;
        } else if (last - first >= 17 && !strncmp(first, "version_metadata=", 17)) {
            const char *value = first + 17;
            trim_range(&value, &last);
            if (!trimmed_equal(value, last, "/app0/manifests/launcher.json"))
                replacement = "/app0/manifests/launcher.json";
        } else if (last - first >= 16 && !strncmp(first, "graphics_bundle=", 16)) {
            const char *value = first + 16;
            trim_range(&value, &last);
            if (!trimmed_equal(value, last, RUNNER_GRAPHICS_BUNDLE)) replacement = RUNNER_GRAPHICS_BUNDLE;
        } else if (last - first >= 15 && !strncmp(first, "desktop_bundle=", 15)) {
            const char *value = first + 15;
            trim_range(&value, &last);
            if (!trimmed_equal(value, last, RUNNER_DESKTOP_BUNDLE)) replacement = RUNNER_DESKTOP_BUNDLE;
        }
        size_t line_length = (size_t)(next - cursor);
        if (replacement) {
            size_t key_length = strcspn(cursor, "=") + 1;
            if (key_length + strlen(replacement) + 2 >= sizeof(result) - used)
                return fail(error, size, "repaired configuration is too long");
            memcpy(result + used, cursor, key_length); used += key_length;
            used += (size_t)snprintf(result + used, sizeof(result) - used, "%s", replacement);
            result[used++] = '\n';
            changed = 1;
        } else {
            if (used + line_length >= sizeof(result))
                return fail(error, size, "repaired configuration is too long");
            memcpy(result + used, cursor, line_length); used += line_length;
        }
        cursor = next;
    }
    if (!changed) return 0;
    int moved = move_aside(path, error, size);
    if (moved < 0) return moved;
    int written = write_repaired(path, result, used, error, size);
    return written < 0 ? written : 1;
}

static int repair_options(const char *defaults, const char *root, char *error, size_t size) {
    char path[1024], source[RUNNER_VM_OPTION_CAPACITY + 4096], fallback[RUNNER_VM_OPTION_CAPACITY + 4096];
    if (snprintf(path, sizeof(path), "%s/jvm-options.txt", root) >= (int)sizeof(path))
        return fail(error, size, "JVM options path too long");
    size_t length = 0;
    int present = read_file(path, source, sizeof(source), &length, error, size);
    if (present <= 0) return present;
    int bad = 0;
    for (char *cursor = source; cursor < source + length; ) {
        char *end = strchr(cursor, '\n');
        if (!end) end = source + length;
        char saved = *end; *end = 0;
        const char *first = cursor, *last = end;
        trim_range(&first, &last);
        if (last > first && *first != '#' && runner_option_reserved(first)) bad = 1;
        *end = saved;
        cursor = end < source + length ? end + 1 : end;
    }
    if (!bad) return 0;
    char default_path[1024];
    if (snprintf(default_path, sizeof(default_path), "%s/jvm-options.txt", defaults) >= (int)sizeof(default_path))
        return fail(error, size, "default JVM options path too long");
    size_t fallback_length = 0;
    int available = read_file(default_path, fallback, sizeof(fallback), &fallback_length, error, size);
    if (available <= 0) return available ? available : fail(error, size, "default JVM options are missing");
    int moved = move_aside(path, error, size);
    if (moved < 0) return moved;
    int written = write_repaired(path, fallback, fallback_length, error, size);
    return written < 0 ? written : 1;
}

static const char *json_field(const char *json, const char *name) {
    char key[96];
    if (snprintf(key, sizeof(key), "\"%s\"", name) >= (int)sizeof(key)) return NULL;
    const char *cursor = strstr(json, key);
    if (!cursor) return NULL;
    cursor += strlen(key);
    while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') ++cursor;
    if (*cursor++ != ':') return NULL;
    while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') ++cursor;
    return cursor;
}

static int json_number(const char *json, const char *name, long long *value) {
    const char *cursor = json_field(json, name);
    if (!cursor || (*cursor != '-' && (*cursor < '0' || *cursor > '9'))) return -1;
    char *end = NULL;
    errno = 0;
    long long parsed = strtoll(cursor, &end, 10);
    if (errno || end == cursor || (*end != ',' && *end != '}' && *end != ' ' && *end != '\n')) return -1;
    *value = parsed;
    return 0;
}

static int json_string(const char *json, const char *name, char *output, size_t capacity) {
    const char *cursor = json_field(json, name);
    if (!cursor || *cursor++ != '"' || !capacity) return -1;
    size_t used = 0;
    while (*cursor && *cursor != '"') {
        unsigned char value = (unsigned char)*cursor++;
        if (value == '\\') {
            value = (unsigned char)*cursor++;
            if (!value) return -1;
            if (value == 'n') value = '\n';
            else if (value == 'r') value = '\r';
            else if (value == 't') value = '\t';
            else if (value != '"' && value != '\\' && value != '/') return -1;
        }
        if (used + 1 >= capacity) return -1;
        output[used++] = (char)value;
    }
    if (*cursor != '"') return -1;
    output[used] = 0;
    return 0;
}

static int safe_request_id(const char *text, int uuid) {
    size_t length = strlen(text);
    if (uuid && length != 36) return 0;
    if (!length || length > 64) return 0;
    for (size_t i = 0; i < length; ++i) {
        char c = text[i];
        if (uuid) {
            if (i == 8 || i == 13 || i == 18 || i == 23) {
                if (c != '-') return 0;
            } else if (!((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'))) return 0;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int fresh_launch_transaction(const char *launch_home, const char *next_path,
                                   const char *journal_path, int next, int journal) {
    char request[4096], journal_text[16384], journal_request[4096], request_id[80], journal_id[80];
    char continuation_path[1100], continuation[32768], continuation_intent[80];
    size_t length = 0;
    struct timeval current_time;
    long long created = 0, schema = 0, now;
    if (gettimeofday(&current_time, NULL) < 0) return 0;
    now = (long long)current_time.tv_sec * 1000 + current_time.tv_usec / 1000;
    if (!journal) return 0;
    int read_result = read_prefix(journal_path, journal_text, sizeof(journal_text));
    if (read_result != 1 || json_number(journal_text, "schema", &schema) < 0 || schema != 1 ||
        json_string(journal_text, "preparation_id", journal_id, sizeof(journal_id)) < 0 ||
        !safe_request_id(journal_id, 1) || json_string(journal_text, "request", journal_request,
                                                       sizeof(journal_request)) < 0) return 0;
    if (!strcmp(journal_request, "installer")) {
        if (next) return 0;
        if (snprintf(continuation_path, sizeof(continuation_path), "%s/install-continuation.json", launch_home) >=
            (int)sizeof(continuation_path)) return 0;
        read_result = read_file(continuation_path, continuation, sizeof(continuation), &length, NULL, 0);
        if (read_result != 1 || json_number(continuation, "schema", &schema) < 0 || schema != 2 ||
            json_number(continuation, "createdAt", &created) < 0 ||
            json_string(continuation, "intent", continuation_intent, sizeof(continuation_intent)) < 0 ||
            strcmp(journal_id, continuation_intent)) return 0;
    } else {
        if (!next || read_file(next_path, request, sizeof(request), &length, NULL, 0) != 1 ||
            json_number(request, "schema_version", &schema) < 0 || schema != 1 ||
            json_number(request, "created_at", &created) < 0 ||
            json_string(request, "preparation_id", request_id, sizeof(request_id)) < 0 ||
            !safe_request_id(request_id, 1) || strcmp(request_id, journal_id) ||
            json_string(request, "instance_id", continuation_intent, sizeof(continuation_intent)) < 0 ||
            !safe_request_id(continuation_intent, 0) ||
            json_string(request, "account_id", continuation_intent, sizeof(continuation_intent)) < 0 ||
            !safe_request_id(continuation_intent, 0) || strcmp(journal_request, request)) return 0;
    }
    return created <= now + 5000 && created > now - 30000;
}

static int make_directories(const char *path) {
    char directory[1100];
    if (!path || *path != '/' || strlen(path) >= sizeof(directory)) return -1;
    strcpy(directory, path);
    for (char *part = directory + 1; ; ++part) {
        if (*part == '/' || !*part) {
            char saved = *part; *part = 0;
            if (*directory && mkdir(directory, 0777) < 0 && errno != EEXIST) return -1;
            *part = saved;
            if (!saved) break;
        }
    }
    return 0;
}

static void recovery_evidence(const char *launch_home, const char *reason) {
    char directory[1100], path[1200], line[256];
    if (snprintf(directory, sizeof(directory), "%s/logs", launch_home) >= (int)sizeof(directory) ||
        snprintf(path, sizeof(path), "%s/startup-error", directory) >= (int)sizeof(path) ||
        make_directories(directory) < 0) return;
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) return;
    int length = snprintf(line, sizeof(line), "time=%lld recovery=%s\n", (long long)time(NULL), reason);
    if (length > 0) {
        size_t remaining = (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1;
        const char *cursor = line;
        while (remaining) {
            ssize_t count = write(fd, cursor, remaining);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            cursor += count; remaining -= (size_t)count;
        }
    }
    close(fd);
}

static int restore_default_file(const char *defaults, const char *root, const char *name,
                                char *error, size_t size) {
    char source[1024], target[1024], data[RUNNER_VM_OPTION_CAPACITY + 4096];
    if (snprintf(source, sizeof(source), "%s/%s", defaults, name) >= (int)sizeof(source) ||
        snprintf(target, sizeof(target), "%s/%s", root, name) >= (int)sizeof(target))
        return fail(error, size, "default recovery path too long");
    size_t length = 0;
    int present = read_file(source, data, sizeof(data), &length, error, size);
    if (present <= 0) return present ? present : fail(error, size, "canonical runner default is missing");
    int moved = move_aside(target, error, size);
    if (moved < 0) return moved;
    return write_repaired(target, data, length, error, size) < 0 ? -1 : 1;
}

static int recover_failed_transaction(const char *defaults, const char *root, const char *launch_home,
                                      const char *next_path, const char *journal_path, const char *reason,
                                      char *error, size_t size) {
    char runner_conf[1024], options[1024];
    recovery_evidence(launch_home, reason);
    if (snprintf(runner_conf, sizeof(runner_conf), "%s/runner.conf", root) >= (int)sizeof(runner_conf) ||
        snprintf(options, sizeof(options), "%s/jvm-options.txt", root) >= (int)sizeof(options))
        return fail(error, size, "failed launch recovery path too long");
    /* Back up the prepared settings before quarantining the markers that explain them. */
    int result = move_aside(runner_conf, error, size);
    if (result < 0) return result;
    result = move_aside(options, error, size);
    if (result < 0) return result;
    result = move_aside(next_path, error, size);
    if (result < 0) return result;
    result = move_aside(journal_path, error, size);
    if (result < 0) return result;
    result = restore_default_file(defaults, root, "runner.conf", error, size);
    if (result < 0) return result;
    result = restore_default_file(defaults, root, "jvm-options.txt", error, size);
    if (result < 0) return result;
    /* Preserve startup-error.txt for Launcher.main to display and consume. */
    return 1;
}

int runner_config_repair_installed(const char *defaults, const char *root, const char *launch_home,
                                   char *error, size_t size) {
    char next_path[1100], journal_path[1100], startup_report[1100];
    if (snprintf(next_path, sizeof(next_path), "%s/%s", launch_home, RUNNER_LAUNCH_NEXT) >= (int)sizeof(next_path) ||
        snprintf(journal_path, sizeof(journal_path), "%s/%s", launch_home, RUNNER_LAUNCH_JOURNAL) >= (int)sizeof(journal_path) ||
        snprintf(startup_report, sizeof(startup_report), "%s/startup-error.txt", root) >= (int)sizeof(startup_report))
        return fail(error, size, "launch transaction path too long");
    int next = file_present(next_path), journal = file_present(journal_path);
    int native_failed = file_present(startup_report);
    if (next < 0 || journal < 0 || native_failed < 0)
        return fail(error, size, "cannot inspect launch transaction");
    if ((next || journal) && !native_failed && fresh_launch_transaction(launch_home, next_path, journal_path, next, journal))
        return 0;
    if (next || journal || native_failed) {
        const char *reason = native_failed ? "native-startup-failed" : "stale-or-invalid-launch-transaction";
        int recovered = recover_failed_transaction(defaults, root, launch_home, next_path, journal_path,
                                                  reason, error, size);
        if (recovered < 0) return recovered;
        return recovered;
    }
    int changed = 0, result = repair_conf(root, error, size);
    if (result < 0) return result;
    changed += result;
    result = repair_options(defaults, root, error, size);
    if (result < 0) return result;
    changed += result;
    const char *stale[] = {"main-class.txt", "app-args.txt", "target.jar", "version.json"};
    for (unsigned i = 0; i < sizeof(stale)/sizeof(stale[0]); ++i) {
        char path[1024];
        if (snprintf(path, sizeof(path), "%s/%s", root, stale[i]) >= (int)sizeof(path))
            return fail(error, size, "stale state path too long");
        result = move_aside(path, error, size);
        if (result < 0) return result;
        changed += result;
    }
    return changed;
}

/* The package carries JDK 17 and, once, the bundles every runtime uses; the launcher downloads JDK 21
 * and 25 into RUNNER_DOWNLOADED_RUNTIMES. Settings naming a runtime anywhere else, including the
 * per-JDK paths of earlier packages, are moved onto these. */
int runner_config_installed(RunnerConfig *config, char *error, size_t size) {
    const char *names[] = {"jdk17", "jdk21", "jdk25", "jdk"};
    const int features[] = {17, 21, 25, 17};
    size_t length = strlen(config->java_home);
    while (length > 1 && config->java_home[length - 1] == '/') config->java_home[--length] = 0;
    int feature = 0;
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        char legacy[128], packaged[128], downloaded[128];
        snprintf(legacy, sizeof(legacy), "/data/orbis-jdk/%s", names[i]);
        snprintf(packaged, sizeof(packaged), "/app0/runtimes/jdk%d", features[i]);
        snprintf(downloaded, sizeof(downloaded), RUNNER_DOWNLOADED_RUNTIMES "/jdk%d", features[i]);
        size_t n = strlen(legacy);
        if (!strcmp(config->java_home, packaged) || !strcmp(config->java_home, downloaded) ||
            (!strncmp(config->java_home, legacy, n) &&
             (!config->java_home[n] || !strcmp(config->java_home + n, "/release-desktop")))) {
            feature = features[i]; break;
        }
    }
    if (!feature) return fail(error, size, "select JDK 17, 21 or 25; unsupported java_home=%s", config->java_home);
    if (feature == 17) snprintf(config->java_home, sizeof(config->java_home), "/app0/runtimes/jdk17");
    else snprintf(config->java_home, sizeof(config->java_home), RUNNER_DOWNLOADED_RUNTIMES "/jdk%d", feature);
    snprintf(config->graphics_bundle, sizeof(config->graphics_bundle), "%s", RUNNER_GRAPHICS_BUNDLE);
    snprintf(config->desktop_bundle, sizeof(config->desktop_bundle), "%s", RUNNER_DESKTOP_BUNDLE);
    const char *old_jar = "/lib/orbis/graphics/lib/orbis-launcher.jar";
    size_t jar = strlen(config->jar), suffix = strlen(old_jar);
    if (!strncmp(config->jar, "/app0/runtimes/", 15) && jar > suffix && !strcmp(config->jar + jar - suffix, old_jar))
        snprintf(config->jar, sizeof(config->jar), "%s", RUNNER_LAUNCHER_JAR);
    return 0;
}
static int config_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static char *trim(char *text) {
    while (config_space((unsigned char)*text)) ++text;
    size_t n = strlen(text);
    while (n && config_space((unsigned char)text[n-1])) text[--n] = 0;
    return text;
}
static int debug_log_collision(const char *path) {
    char normalized[RUNNER_PATH_CAPACITY];
    size_t ends[RUNNER_PATH_CAPACITY], depth = 0, used = 1;
    normalized[0] = '/';
    while (*path) {
        while (*path == '/') ++path;
        const char *start = path;
        while (*path && *path != '/') ++path;
        size_t length = (size_t)(path - start);
        if (!length || (length == 1 && start[0] == '.')) continue;
        if (length == 2 && start[0] == '.' && start[1] == '.') {
            if (depth) used = ends[--depth];
            continue;
        }
        ends[depth++] = used;
        if (used > 1) normalized[used++] = '/';
        memcpy(normalized + used, start, length); used += length;
    }
    normalized[used] = 0;
    return !strcmp(normalized, RUNNER_ROOT "/runner-debug.log") ||
           !strcmp(normalized, RUNNER_ROOT "/runner-debug.log.1");
}
int runner_config_load(const char *path, RunnerConfig *config, char *error, size_t size) {
    RunnerConfig parsed = {"/app0/runtimes/jdk17", RUNNER_LAUNCHER_JAR,
        RUNNER_ROOT, RUNNER_ROOT "/runner-output.log", RUNNER_ROOT "/tmp",
        RUNNER_DESKTOP_BUNDLE, RUNNER_GRAPHICS_BUNDLE, "/app0/manifests/launcher.json",
        "/data/orbis-jdk/libraries", 0, RUNNER_DISPLAY_GPU, 0};
    const char *keys[] = {"java_home", "jar", "working_directory", "output_log", "temporary_directory", "debug", "display", "desktop_bundle", "graphics_bundle", "version_metadata", "libraries", "input_diagnostics"};
    char *values[] = {parsed.java_home, parsed.jar, parsed.working_directory, parsed.output_log, parsed.temporary_directory, NULL, NULL, parsed.desktop_bundle, parsed.graphics_bundle, parsed.version_metadata, parsed.libraries, NULL};
    unsigned seen = 0;
    if (size) error[0] = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        if (errno == ENOENT) { *config = parsed; return 0; }
        return fail(error, size, "cannot read configuration %s: %s", path, strerror(errno));
    }
    char line[1024];
    unsigned number = 0;
    int result = 0;
    for (;;) {
        size_t length = 0;
        int ch;
        while ((ch = (fgetc)(file)) != EOF && ch != '\n') {
            if (ch == 0 || length == sizeof(line)-1) {
                result = fail(error, size, "%s line %u: NUL byte or overlong line", path, number+1);
                goto done;
            }
            line[length++] = (char)ch;
        }
        if (ch == EOF && !length) break;
        line[length] = 0;
        ++number;
        char *key = trim(line);
        if (!*key || *key == '#') continue;
        char *equal = strchr(key, '=');
        if (!equal) { result = fail(error, size, "%s line %u: expected key=value", path, number); goto done; }
        *equal++ = 0;
        key = trim(key);
        char *value = trim(equal);
        unsigned i;
        for (i = 0; i < sizeof(keys)/sizeof(keys[0]) && strcmp(keys[i], key); ++i) {}
        if (i == sizeof(keys)/sizeof(keys[0]) || (seen & (1u << i))) {
            result = fail(error, size, "%s line %u: unknown or duplicate key %s", path, number, key); goto done;
        }
        if (i == 5) {
            if (!strcmp(value, "true")) parsed.debug = 1;
            else if (!strcmp(value, "false")) parsed.debug = 0;
            else { result = fail(error, size, "%s line %u: debug requires true or false", path, number); goto done; }
            seen |= 1u << i;
            continue;
        }
        if (i == 11) {
            if (!strcmp(value, "true")) parsed.input_diagnostics = 1;
            else if (!strcmp(value, "false")) parsed.input_diagnostics = 0;
            else { result = fail(error, size, "%s line %u: input_diagnostics requires true or false", path, number); goto done; }
            seen |= 1u << i;
            continue;
        }
        if (i == 6) {
            if (!strcmp(value, "console")) parsed.display = RUNNER_DISPLAY_CONSOLE;
            else if (!strcmp(value, "desktop")) parsed.display = RUNNER_DISPLAY_DESKTOP;
            else if (!strcmp(value, "gpu")) parsed.display = RUNNER_DISPLAY_GPU;
            else { result = fail(error, size, "%s line %u: display requires console, desktop or gpu", path, number); goto done; }
            seen |= 1u << i;
            continue;
        }
        if (*value != '/' || strlen(value) >= RUNNER_PATH_CAPACITY) {
            result = fail(error, size, "%s line %u: %s requires an absolute path shorter than %d bytes", path, number, key, RUNNER_PATH_CAPACITY); goto done;
        }
        strcpy(values[i], value);
        if ((i == 7 || i == 8) && strchr(value, ':')) {
            result = fail(error, size, "%s line %u: %s may not contain ':'", path, number, key); goto done;
        }
        seen |= 1u << i;
    }
    if ((ferror)(file)) result = fail(error, size, "cannot read configuration %s: %s", path, strerror(errno));
done:
    if (fclose(file) && !result) result = fail(error, size, "cannot close configuration %s: %s", path, strerror(errno));
    if (!result && parsed.debug &&
        (debug_log_collision(parsed.output_log) || debug_log_collision(parsed.jar)))
        result = fail(error, size, "debug log paths are reserved; jar/output_log must use separate files");
    if (!result) *config = parsed;
    return result;
}
int runner_option_reserved(const char *option) {
    static const char *properties[] = {"java.home", "java.class.path", "java.library.path", "java.io.tmpdir", "user.dir", "java.system.class.loader", "runner.display", "runner.desktop.bundle", "runner.graphics.bundle", "runner.gpu.metadata", "runner.gpu.libraries", "runner.jar", "runner.output.log", "runner.debug.log", "orbis.runner.root", "orbis.runner.screen.enabled", "orbis.console.mode", "orbis.module.finder.imageFallback", "orbis.module.names.file", "orbis.module.names.list", "jdk.module.path", "jdk.module.upgrade.path", "jdk.module.main", "jdk.module.addmods", "sun.boot.library.path", "sun.boot.class.path"};
    if (!strncmp(option, "-D", 2)) {
        const char *key = option + 2;
        size_t n = strcspn(key, "=");
        for (size_t i=0; i<sizeof(properties)/sizeof(properties[0]); ++i)
            if (strlen(properties[i]) == n && !strncmp(key, properties[i], n)) return 1;
        if (!strncmp(key, "jdk.module.", 11) || !strncmp(key, "orbis.module.", 13)) return 1;
    }
    static const char *flags[] = {"--module-path", "--upgrade-module-path", "--patch-module", "--limit-modules", "--add-modules", "-p", "-classpath", "-cp", "--class-path", "-Xbootclasspath"};
    for (size_t i=0; i<sizeof(flags)/sizeof(flags[0]); ++i) {
        size_t n = strlen(flags[i]);
        if (!strncmp(option, flags[i], n) && (option[n] == 0 || option[n] == '=' || option[n] == ':' || option[n] == '/' || option[n] == ' ')) return 1;
    }
    return 0;
}

int runner_loader_option(const char *option, char *output, size_t capacity, const char *libraries) {
    const char *prefix = "-Dorbis.loader.modulePath=";
    size_t length = strlen(prefix);
    if (!strncmp(option, prefix, length)) {
        const char *value = option + length;
        size_t root_length = strlen(libraries);
        if (libraries[0] != '/' || !*value || strlen(value) + strlen("--module-path=") >= capacity) return -1;
        const char *part = value;
        for (;;) {
            size_t n = strcspn(part, ":");
            if (n <= root_length + 1 || strncmp(part, libraries, root_length) || part[root_length] != '/') return -1;
            for (size_t i = 0; i < n; ++i) {
                if (part[i] == '\n' || part[i] == '\r' || part[i] == '\\') return -1;
                if (i + 1 < n && part[i] == '.' && part[i+1] == '.') return -1;
            }
            if (n < 4 || strncmp(part + n - 4, ".jar", 4)) return -1;
            if (!part[n]) break;
            part += n + 1;
        }
        int written = snprintf(output, capacity, "--module-path=%s", value);
        return written < 0 || (size_t)written >= capacity ? -1 : 1;
    }
    prefix = "-Dorbis.loader.addModules=";
    if (!strncmp(option, prefix, strlen(prefix))) {
        if (strcmp(option + strlen(prefix), "ALL-MODULE-PATH")) return -1;
        int written = snprintf(output, capacity, "--add-modules=ALL-MODULE-PATH");
        return written < 0 || (size_t)written >= capacity ? -1 : 1;
    }
    if (!strncmp(option, "-Dorbis.loader.", strlen("-Dorbis.loader."))) return -1;
    return 0;
}

static const char *const desktop_options[] = {
    "-Djava.awt.headless=false",
    "-Dcacio.managed.screensize=1280x720",
    "-Dorbis.awt.toolkit=com.github.caciocavallosilano.cacio.ctc.CTCToolkit",
    "-Dorbis.awt.graphicsenv=com.github.caciocavallosilano.cacio.ctc.CTCGraphicsEnvironment",
    "-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel",
    "--add-exports=java.desktop/sun.awt=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.awt.datatransfer=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.awt.event=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.awt.image=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.font=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.java2d=ALL-UNNAMED",
    "--add-exports=java.desktop/sun.java2d.pipe=ALL-UNNAMED",
    "--add-exports=java.desktop/java.awt.peer=ALL-UNNAMED",
    "--add-exports=java.desktop/java.awt.dnd.peer=ALL-UNNAMED",
    "--add-exports=java.base/sun.security.action=ALL-UNNAMED",
    "--add-opens=java.desktop/java.awt=ALL-UNNAMED"
};
size_t runner_desktop_option_count(void) { return sizeof(desktop_options)/sizeof(desktop_options[0]); }
const char *runner_desktop_option_at(size_t index) {
    return index < runner_desktop_option_count() ? desktop_options[index] : NULL;
}
static const char *const desktop_jars[] = {
    "cacio-shared.jar", "cacio-tta.jar", "orbis-desktop-adapter.jar"
};
size_t runner_desktop_jar_count(void) { return sizeof(desktop_jars)/sizeof(desktop_jars[0]); }
const char *runner_desktop_jar_at(size_t index) {
    return index < runner_desktop_jar_count() ? desktop_jars[index] : NULL;
}
