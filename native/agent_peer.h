#pragma once
#include "agent_apps.h"

// Desktop registrations have no mailbox key. The server independently
// checks the connected process and its launcher. The client name supplied
// on stdin/argv is never by itself proof of a pairing.
#ifdef _WIN32
#include <tlhelp32.h>
static DWORD peer_process(Channel c) {
    ULONG pid = 0;
    return GetNamedPipeClientProcessId(c, &pid) ? pid : 0;
}

static bool program_for(DWORD pid, AppPath out) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return false;
    wchar_t file[APP_PATH];
    DWORD n = APP_PATH;
    bool ok = QueryFullProcessImageNameW(p, 0, file, &n) && n < APP_PATH && app_utf8(file, out);
    CloseHandle(p);
    return ok;
}

// The Antigravity app and its CLI read the same server list. The app starts
// servers from its own language server, so accept that installed file too.
static bool antigravity_app(const char *caller, const char *path) {
    const char *base = strrchr(path, '\\');
    if (!base || _stricmp(base, "\\agy.exe")) return false;
    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    wchar_t dir[APP_PATH];
    AppPath server;
    int n = local ? swprintf(dir, APP_PATH, L"%ls\\Programs\\antigravity\\resources\\bin", local) : 0;
    return n > 0 && agent_at(dir, n, "language_server", server) && !_stricmp(caller, server);
}

// The Claude desktop app runs its own copy of Claude Code, which reads the
// same server list as the CLI. Its folder is named after the version and build,
// so accept only claude.exe exactly two folders below the app's own directory.
static bool claude_app(const char *caller, const char *path) {
    const char *base = strrchr(path, '\\');
    if (!base || _stricmp(base, "\\claude.exe")) return false;
    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    wchar_t dir[APP_PATH];
    AppPath root;
    int n = local && *local ? swprintf(dir, APP_PATH, L"%ls\\Claude-Data\\claude_pzs8sxrjxfjjc\\claude-code\\", local) : 0;
    if (n <= 0 || !app_utf8(dir, root)) return false;
    size_t len = strlen(root);
    if (_strnicmp(caller, root, len)) return false;
    const char *version = caller + len, *build = strchr(version, '\\');
    if (!build || build == version || *version == '.') return false;
    const char *file = strchr(++build, '\\');
    return file && file != build && *build != '.' && !_stricmp(file, "\\claude.exe");
}

static bool launched_by(DWORD pid, const char *path, bool pi_grant) {
    (void)pi_grant;
    AppPath own, other;
    if (!pid || !own_program(own) || !program_for(pid, other) || _stricmp(own, other)) return false;
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    DWORD parent = 0;
    PROCESSENTRY32W e = { .dwSize = sizeof e };
    for (BOOL has = Process32FirstW(all, &e); has; has = Process32NextW(all, &e)) {
        if (e.th32ProcessID == pid) { parent = e.th32ParentProcessID; break; }
    }
    CloseHandle(all);
    return parent && parent != atomic_load(&bm_classifier_pid) && program_for(parent, other) &&
        (!_stricmp(path, other) || antigravity_app(other, path) || claude_app(other, path));
}
#else
#include <fcntl.h>
#ifdef __APPLE__
#include <libproc.h>
#include <sys/sysctl.h>
static uint32_t peer_process(Channel c) {
    pid_t pid;
    socklen_t len = sizeof pid;
    return !getsockopt(c, SOL_LOCAL, LOCAL_PEERPID, &pid, &len) && pid > 1 ? (uint32_t)pid : 0;
}
static bool program_for(uint32_t pid, AppPath out) {
    return proc_pidpath((int)pid, out, APP_PATH) > 0;
}
static uint32_t parent_process(uint32_t pid) {
    struct proc_bsdinfo info;
    return proc_pidinfo((int)pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) == sizeof info ? info.pbi_ppid : 0;
}
#else
static uint32_t peer_process(Channel c) {
    struct ucred info;
    socklen_t len = sizeof info;
    return !getsockopt(c, SOL_SOCKET, SO_PEERCRED, &info, &len) && info.pid > 1 ? (uint32_t)info.pid : 0;
}
static bool program_for(uint32_t pid, AppPath out) {
    char link[64];
    snprintf(link, sizeof link, "/proc/%u/exe", pid);
    ssize_t n = readlink(link, out, APP_PATH - 1);
    if (n <= 0 || n >= APP_PATH - 1) return false;
    out[n] = 0;
    return true;
}
static uint32_t parent_process(uint32_t pid) {
    char name[64], record[1024];
    snprintf(name, sizeof name, "/proc/%u/stat", pid);
    int fd = open(name, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, record, sizeof record - 1);
    close(fd);
    if (n <= 0) return 0;
    record[n] = 0;
    char *tail = strrchr(record, ')');
    unsigned parent;
    return tail && sscanf(tail, ") %*c %u", &parent) == 1 ? parent : 0;
}
#endif

static bool same_program(const char *a, const char *b) {
    struct stat s, t;
    return a[0] == '/' && b[0] == '/' && !stat(a, &s) && !stat(b, &t) &&
           s.st_dev == t.st_dev && s.st_ino == t.st_ino && S_ISREG(s.st_mode);
}

// Follow the installer's bin launcher, including a symlink from ~/.local/bin.
// Only an executable in that same installation can stand in for the launcher.
static bool install_root(const char *path, const char *suffix, AppPath root) {
    if (!realpath(path, root)) return false;
    size_t n = strlen(root), len = strlen(suffix);
    if (n <= len || strcmp(root + n - len, suffix)) return false;
    root[n - len] = 0;
    return true;
}

static bool prime_payload(const char *caller, const char *path) {
    AppPath root, entry;
    return install_root(path, "/bin/prime-agent", root) &&
           agent_at(root, strlen(root), "share/prime-agent/prime-agent", entry) && same_program(caller, entry);
}

// Managed Pi execs the active release's npm entry point. Resolve it each
// time so an in-place update does not require another Connect.
static bool pi_entry(const char *script, const char *path) {
    AppPath root, file, entry;
    if (!install_root(path, "/bin/pi", root)) return false;
    int n = snprintf(file, sizeof file, "%s/install/current-version", root);
    if (n <= 0 || n >= APP_PATH) return false;
    int fd = open(file, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st;
    char version[128];
    ssize_t count = !fstat(fd, &st) && S_ISREG(st.st_mode) && !(st.st_mode & S_IWOTH) &&
        st.st_size > 0 && st.st_size < (off_t)sizeof version ? read(fd, version, sizeof version) : -1;
    close(fd);
    if (count <= 0 || count != st.st_size || count >= (ssize_t)sizeof version) return false;
    if (version[count - 1] == '\n') --count;
    version[count] = 0;
    if (!count || !strcmp(version, ".") || !strcmp(version, "..") ||
        strspn(version, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._+-") != (size_t)count) return false;
    n = snprintf(file, sizeof file, "%s/install/releases/%s/node_modules/.bin", root, version);
    return n > 0 && n < APP_PATH && agent_at(file, (size_t)n, "pi", entry) && same_program(script, entry);
}

static bool pi_runtime(const char *program) {
    const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    AppPath node;
    if (data && data[0] == '/')
        return agent_at(data, strlen(data), "pi-node/current/bin/node", node) && same_program(program, node);
    return home && agent_at(home, strlen(home), ".local/share/pi-node/current/bin/node", node) && same_program(program, node);
}

// npm installs can launch through a JS runtime. Check the actual runtime
// and exact installed entry point, in addition to the desktop registration.
static bool js_launcher(uint32_t pid, const char *program, const char *path, bool pi_grant) {
    AppPath node;
    const char *base = strrchr(path, '/');
    const bool pi = base && !strcmp(base, "/pi");
    if ((!find_program("node", node) || !same_program(program, node)) &&
        (!find_program("bun", node) || !same_program(program, node)) &&
        !(pi && pi_runtime(program))) return false;
    char args[16384];
    size_t n = 0, i = 0;
    bool matches = false;
#ifdef __APPLE__
    int mib[] = {CTL_KERN, KERN_PROCARGS2, (int)pid};
    n = sizeof args;
    int argc;
    if (sysctl(mib, 3, args, &n, NULL, 0) || n < sizeof argc) goto done;
    memcpy(&argc, args, sizeof argc);
    if (argc < 1) goto done;
    i = sizeof argc;
    while (i < n && args[i]) ++i;
    while (i < n && !args[i]) ++i;
#else
    char proc[64];
    snprintf(proc, sizeof proc, "/proc/%u/cmdline", pid);
    int fd = open(proc, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t count = read(fd, args, sizeof args);
    close(fd);
    if (count < 2) goto done;
    n = (size_t)count;
#endif
    // Pi sets process.title and erases its script path. Only the directly
    // connected relay with a matching, separately issued Pi grant qualifies.
    // Still require the installed runtime, launcher, and exact process title.
    if (pi && pi_grant && n - i >= 3 && !memcmp(args + i, "pi\0", 3) &&
        (n - i == 3 || !args[i + 3]) && !access(path, X_OK)) {
        matches = true;
        goto done;
    }
    while (i < n && args[i]) ++i;
    if (++i < n && args[i] == '/' && memchr(args + i, 0, n - i))
        matches = same_program(args + i, path) || (pi && pi_entry(args + i, path));
done:
    wipe(args, sizeof args);
    return matches;
}

// The CLI writes the MCP configuration, but an already-running Codex
// app server spawns the relay directly, without the npm wrapper.
static bool codex_server(const char *caller, const char *path) {
    const char *base = strrchr(path, '/');
    if (!base || strcmp(base, "/codex")) return false;
    AppPath server;
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        const char *suffixes[] = {
            ".codex/packages/app-server-daemon/current/bin",
            ".codex/packages/standalone/current/bin",
#ifdef __APPLE__
            "Applications/Codex.app/Contents/Resources",
#endif
        };
        for (size_t i = 0; i < sizeof suffixes / sizeof *suffixes; ++i) {
            AppPath dir;
            int n = snprintf(dir, sizeof dir, "%s/%s", home, suffixes[i]);
            if (n > 0 && n < APP_PATH && agent_at(dir, n, "codex", server) && same_program(caller, server)) return true;
        }
    }
#ifdef __APPLE__
    // ChatGPT's bin/codex launcher execs the nested CodexCLI app.
    const char *dirs[] = {
        "/Applications/Codex.app/Contents/Resources",
        "/Applications/ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS",
    };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; ++i) {
        if (agent_at(dirs[i], strlen(dirs[i]), "codex", server) && same_program(caller, server)) return true;
    }
#endif
    return false;
}

static bool launched_by(uint32_t pid, const char *path, bool pi_grant) {
    AppPath own, relay, caller;
    if (!pid || !own_program(own) || !program_for(pid, relay) || !same_program(own, relay)) return false;
    uint32_t parent = parent_process(pid);
    uint32_t classifier = atomic_load(&bm_classifier_pid);
    if (classifier && (parent == classifier || getpgid((pid_t)parent) == (pid_t)classifier)) return false;
    if (parent <= 1 || !program_for(parent, caller)) return false;
    if (same_program(caller, path) || js_launcher(parent, caller, path, pi_grant)) return true;
    // Some npm shims keep a JS process around their native child. Require
    // both the paired entry point and a child for that same client.
    const char *base = strrchr(path, '/'), *child = strrchr(caller, '/');
    if (!base || !child || !preset(base + 1) || strcmp(base, child)) return false;
    if (codex_server(caller, path) || (!strcmp(base, "/prime-agent") && prime_payload(caller, path))) return true;
    uint32_t wrapper = parent_process(parent);
    return wrapper > 1 && wrapper != classifier && program_for(wrapper, caller) && js_launcher(wrapper, caller, path, false);
}
#endif
