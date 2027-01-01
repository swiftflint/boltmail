#pragma once
#include "bridge.h"

// Only explicit desktop settings can start one of these programs. Never
// search a project's working directory, invoke a shell or open a URL.
#define APP_PATH 4096
typedef char AppPath[APP_PATH];

static inline bool preset(const char *id) {
    return !strcmp(id, "claude") || !strcmp(id, "codex") || !strcmp(id, "pi") || !strcmp(id, "agy") ||
           !strcmp(id, "grok") || !strcmp(id, "prime-agent");
}

#ifdef _WIN32
#include <wchar.h>

static inline bool app_utf8(const wchar_t *path, AppPath out) {
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, out, APP_PATH, NULL, NULL) > 1;
}

static inline bool own_program(AppPath out) {
    wchar_t path[APP_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, APP_PATH);
    return n && n < APP_PATH && app_utf8(path, out);
}

static inline bool agent_at(const wchar_t *dir, int len, const char *name, AppPath out) {
    if (len < 3 || len > APP_PATH - 32 || dir[1] != ':' || dir[2] != L'\\') return false;
    wchar_t path[APP_PATH];
    if (swprintf(path, APP_PATH, L"%.*ls\\%hs.exe", len, dir, name) <= 0) return false;
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY) && app_utf8(path, out);
}

// npm puts only a .cmd shim on PATH. The native program that runs Codex, and
// later starts our relay, sits inside the package beside that shim.
static inline bool npm_codex(const wchar_t *dir, int len, AppPath out) {
    static const wchar_t *const places[] = {
        L"codex\\node_modules\\@openai\\codex-win32-x64\\vendor\\x86_64-pc-windows-msvc\\bin",
        L"codex-win32-x64\\vendor\\x86_64-pc-windows-msvc\\bin",
        L"codex\\vendor\\x86_64-pc-windows-msvc\\codex",
    };
    wchar_t at[APP_PATH];
    for (unsigned i = 0; i < sizeof places / sizeof *places; ++i) {
        int n = swprintf(at, APP_PATH, L"%.*ls\\node_modules\\@openai\\%ls", len, dir, places[i]);
        if (n > 0 && agent_at(at, n, "codex", out)) return true;
    }
    return false;
}

static inline bool find_program(const char *name, AppPath out) {
    const bool codex = !strcmp(name, "codex");
    const wchar_t *path = _wgetenv(L"PATH");
    while (path && *path) {
        size_t n = wcscspn(path, L";");
        if (n && agent_at(path, (int)n, name, out)) return true;
        if (n && codex && npm_codex(path, (int)n, out)) return true;
        path = path[n] ? path + n + 1 : NULL;
    }
    const wchar_t *data = codex ? _wgetenv(L"APPDATA") : NULL;
    if (data) {
        wchar_t dir[APP_PATH];
        int n = swprintf(dir, APP_PATH, L"%ls\\npm", data);
        if (n > 0 && npm_codex(dir, n, out)) return true;
    }
    const wchar_t *home = _wgetenv(L"USERPROFILE");
    if (home) {
        wchar_t dir[APP_PATH];
        int n = swprintf(dir, APP_PATH, L"%ls\\.local\\bin", home);
        if (n > 0 && agent_at(dir, n, name, out)) return true;
        if (!strcmp(name, "grok")) {
            n = swprintf(dir, APP_PATH, L"%ls\\.grok\\bin", home);
            if (n > 0 && agent_at(dir, n, name, out)) return true;
        }
        if (!strcmp(name, "agy")) {
            const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
            n = local ? swprintf(dir, APP_PATH, L"%ls\\agy\\bin", local) : 0;
            if (n > 0 && agent_at(dir, n, name, out)) return true;
        }
        // The installer puts a .cmd shim on PATH. Start the native
        // payload directly so setup and relay verification use one file.
        if (!strcmp(name, "prime-agent")) {
            const wchar_t *prefix = _wgetenv(L"PRIME_AGENT_RUST_PREFIX");
            n = prefix && *prefix ? swprintf(dir, APP_PATH, L"%ls\\share\\prime-agent", prefix) :
                                   swprintf(dir, APP_PATH, L"%ls\\.local\\share\\prime-agent", home);
            if (n > 0 && agent_at(dir, n, name, out)) return true;
        }
    }
    return false;
}

static inline bool program_path(const char *path) {
    size_t n = strlen(path);
    return n > 7 && n < APP_PATH && path[1] == ':' && path[2] == '\\' && !_stricmp(path + n - 4, ".exe")
        && !strpbrk(path, "\n\r\"");
}
#else
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static inline bool own_program(AppPath out) {
#ifdef __APPLE__
    char path[PATH_MAX];
    uint32_t n = sizeof path;
    return !_NSGetExecutablePath(path, &n) && realpath(path, out);
#else
    ssize_t n = readlink("/proc/self/exe", out, APP_PATH - 1);
    if (n <= 0 || n >= APP_PATH - 1) return false;
    out[n] = 0;
    return true;
#endif
}

static inline bool program_path(const char *path) {
    return path[0] == '/' && strlen(path) < APP_PATH && !strpbrk(path, "\r\n");
}

static inline bool agent_at(const char *dir, size_t len, const char *name, AppPath out) {
    if (dir[0] != '/' || len > APP_PATH - 32) return false;
    int n = snprintf(out, APP_PATH, "%.*s/%s", (int)len, dir, name);
    struct stat s;
    return n > 0 && n < APP_PATH && program_path(out) && !stat(out, &s) && S_ISREG(s.st_mode) &&
           !(s.st_mode & S_IWOTH) && !access(out, X_OK);
}

static inline bool find_program(const char *name, AppPath out) {
    const char *path = getenv("PATH");
    while (path && *path) {
        size_t n = strcspn(path, ":");
        if (n && agent_at(path, n, name, out)) return true;
        path = path[n] ? path + n + 1 : NULL;
    }
    // Finder-launched applications typically inherit a minimal PATH.
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        const char *suffix[] = {".local/bin", ".bun/bin", ".npm-global/bin", ".cargo/bin", ".volta/bin", ".grok/bin"};
        for (size_t i = 0; i < sizeof suffix / sizeof *suffix; ++i) {
            AppPath dir;
            int n = snprintf(dir, APP_PATH, "%s/%s", home, suffix[i]);
            if (n > 0 && n < APP_PATH && agent_at(dir, (size_t)n, name, out)) return true;
        }
        if (!strcmp(name, "pi") && agent_at(home, strlen(home), ".pi/agent/bin/pi", out)) return true;
    }
    const char *common[] = {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/bin"};
    for (size_t i = 0; i < sizeof common / sizeof *common; ++i)
        if (agent_at(common[i], strlen(common[i]), name, out)) return true;
    return false;
}
#endif
