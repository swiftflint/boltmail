// Narrow OS boundary. Only fixed slot names are accepted for application data.
// OAuth refresh tokens take a separate path through the platform keyring.
#include "bridge.h"
#include "zones.h"
#include <errno.h>
#include <limits.h>
#ifdef _WIN32
#include <bcrypt.h>
#include <wincred.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <iconv.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#include <Security/Security.h>
#else
#include <sodium.h>
#include <sys/random.h>
#endif
#endif

int64_t bm_decode_charset(SLICE(charset), SLICE(input), BUFFER(out)) {
    if (!charset || !charset_len || charset_len >= 64 || !out || !out_len) return -1;
    if (!input_len) return 0;
    char name[64];
    for (size_t i = 0; i < charset_len; ++i) {
        unsigned char c = charset[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '-' || c == '_' || c == '.' || c == ':'))
            return -1;
        name[i] = (char)c;
    }
    name[charset_len] = 0;
#ifdef _WIN32
    UINT cp = 0;
    if (!_stricmp(name, "iso-8859-1") || !_stricmp(name, "latin1") || !_stricmp(name, "windows-1252") || !_stricmp(name, "cp1252")) cp = 1252;
    else if (!_stricmp(name, "iso-8859-2") || !_stricmp(name, "latin2")) cp = 28592;
    else if (!_stricmp(name, "iso-8859-15") || !_stricmp(name, "latin9")) cp = 28605;
    else if (!_stricmp(name, "windows-1250") || !_stricmp(name, "cp1250")) cp = 1250;
    else if (!_stricmp(name, "windows-1251") || !_stricmp(name, "cp1251")) cp = 1251;
    else if (!_stricmp(name, "koi8-r")) cp = 20866;
    else if (!_stricmp(name, "koi8-u")) cp = 21866;
    else if (!_stricmp(name, "shift_jis") || !_stricmp(name, "shift-jis") || !_stricmp(name, "sjis") || !_stricmp(name, "cp932") || !_stricmp(name, "windows-31j")) cp = 932;
    else if (!_stricmp(name, "euc-jp")) cp = 20932;
    else if (!_stricmp(name, "iso-2022-jp")) cp = 50220;
    else if (!_stricmp(name, "gbk") || !_stricmp(name, "gb2312") || !_stricmp(name, "cp936")) cp = 936;
    else if (!_stricmp(name, "gb18030")) cp = 54936;
    else if (!_stricmp(name, "big5") || !_stricmp(name, "cp950")) cp = 950;
    else if (!_stricmp(name, "euc-kr") || !_stricmp(name, "ks_c_5601-1987") || !_stricmp(name, "cp949")) cp = 949;
    else if (!_stricmp(name, "iso-8859-3")) cp = 28593;
    else if (!_stricmp(name, "iso-8859-4")) cp = 28594;
    else if (!_stricmp(name, "iso-8859-5")) cp = 28595;
    else if (!_stricmp(name, "iso-8859-6")) cp = 28596;
    else if (!_stricmp(name, "iso-8859-7")) cp = 28597;
    else if (!_stricmp(name, "iso-8859-8")) cp = 28598;
    else if (!_stricmp(name, "iso-8859-9")) cp = 28599;
    else if (!_stricmp(name, "windows-1253")) cp = 1253;
    else if (!_stricmp(name, "windows-1254")) cp = 1254;
    else if (!_stricmp(name, "windows-1255")) cp = 1255;
    else if (!_stricmp(name, "windows-1256")) cp = 1256;
    else if (!_stricmp(name, "windows-1257")) cp = 1257;
    else if (!_stricmp(name, "windows-1258")) cp = 1258;
    else return -1;
    int wlen = MultiByteToWideChar(cp, 0, (const char *)input, (int)input_len, NULL, 0);
    if (wlen <= 0) return -1;
    wchar_t *wide = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wide) return -1;
    MultiByteToWideChar(cp, 0, (const char *)input, (int)input_len, wide, wlen);
    int u8len = WideCharToMultiByte(CP_UTF8, 0, wide, wlen, (char *)out, (int)out_len, NULL, NULL);
    free(wide);
    return u8len > 0 ? (int64_t)u8len : -1;
#else
    iconv_t cd = iconv_open("UTF-8", name);
    if (cd == (iconv_t)-1) return -1;
    char *in_p = (char *)input;
    size_t in_left = input_len;
    char *out_p = (char *)out;
    size_t out_left = out_len;
    while (in_left > 0) {
        size_t rc = iconv(cd, &in_p, &in_left, &out_p, &out_left);
        if (rc == (size_t)-1) {
            if (errno == EILSEQ || errno == EINVAL) {
                if (out_left < 3) { iconv_close(cd); return -1; }
                out_p[0] = (char)0xEF; out_p[1] = (char)0xBF; out_p[2] = (char)0xBD;
                out_p += 3; out_left -= 3;
                in_p += 1; in_left -= 1;
                continue;
            }
            iconv_close(cd);
            return -1;
        }
    }
    iconv_close(cd);
    return (int64_t)(out_len - out_left);
#endif
}

int64_t bm_now(void) { return (int64_t)time(NULL); }

int64_t bm_wall_ms(void) {
#ifdef _WIN32
    FILETIME stamp;
    ULARGE_INTEGER ticks;
    GetSystemTimeAsFileTime(&stamp);
    ticks.LowPart = stamp.dwLowDateTime;
    ticks.HighPart = stamp.dwHighDateTime;
    return (int64_t)(ticks.QuadPart / 10000ULL) - 11644473600000LL;
#else
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}

int64_t bm_millis(void) {
#ifdef _WIN32
    LARGE_INTEGER ticks, hz;
    if (!QueryPerformanceFrequency(&hz) || !QueryPerformanceCounter(&ticks) || hz.QuadPart <= 0)
        return (int64_t)GetTickCount64();
    return ticks.QuadPart / hz.QuadPart * 1000 + (ticks.QuadPart % hz.QuadPart) * 1000 / hz.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}

// Process time across all app threads. Read only when the indexer has
// work. A platform without accounting can still make forward progress.
int64_t bm_cpu_micros(void) {
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1;
    ULARGE_INTEGER k = {.LowPart = kernel.dwLowDateTime, .HighPart = kernel.dwHighDateTime};
    ULARGE_INTEGER u = {.LowPart = user.dwLowDateTime, .HighPart = user.dwHighDateTime};
    return (int64_t)((k.QuadPart + u.QuadPart) / 10);
#elif defined(CLOCK_PROCESS_CPUTIME_ID)
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t)) return -1;
    return t.tv_sec * 1000000 + t.tv_nsec / 1000;
#else
    return -1;
#endif
}

int64_t bm_offset(int64_t seconds) {
    time_t instant = (time_t)seconds;
    struct tm tm;
#ifdef _WIN32
    if (localtime_s(&tm, &instant)) return 0;
    return (_mkgmtime64(&tm) - seconds) / 60;
#else
    if (!localtime_r(&instant, &tm)) return 0;
    return tm.tm_gmtoff / 60;
#endif
}

size_t bm_zone(BUFFER(out)) {
    const char *name = NULL;
#ifdef _WIN32
    // Windows 10 ships ICU with the Windows-to-IANA zone name mapping.
    HMODULE icu = LoadLibraryExW(L"icu.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (icu) {
        typedef int32_t (*Convert)(const wchar_t *, int32_t, const char *, wchar_t *, int32_t, int32_t *);
        Convert convert = (Convert)(uintptr_t)GetProcAddress(icu, "ucal_getTimeZoneIDForWindowsID");
        DYNAMIC_TIME_ZONE_INFORMATION info;
        wchar_t result[256]; int32_t error = 0;
        if (convert && GetDynamicTimeZoneInformation(&info) != TIME_ZONE_ID_INVALID) {
            int32_t len = convert(info.TimeZoneKeyName, -1, NULL, result, 256, &error);
            if (len > 0 && len < 256 && error <= 0) {
                int n = WideCharToMultiByte(CP_UTF8, 0, result, len, (char *)out, (int)out_len, NULL, NULL);
                FreeLibrary(icu);
                return (size_t)n;
            }
        }
        FreeLibrary(icu);
    }
#else
    char path[PATH_MAX];
    const char *tz = getenv("TZ");
    if (tz && strchr(tz, '/') && tz[0] != ':' && tz[0] != '/') name = tz;
    if (!name && realpath("/etc/localtime", path)) {
        const char *pos = strstr(path, "/zoneinfo/");
        if (pos) name = pos + strlen("/zoneinfo/");
    }
#endif
    if (!name || !*name) name = "Etc/UTC";
    return copy_out(out, out_len, name, strlen(name));
}

int32_t bm_random(BUFFER(out)) {
    if (out_len != 32) return 0;
#ifdef _WIN32
    return BCryptGenRandom(NULL, out, (ULONG)out_len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
#elif defined(__APPLE__)
    return SecRandomCopyBytes(kSecRandomDefault, out_len, out) == errSecSuccess;
#else
    ssize_t n;
    do { n = getrandom(out, out_len, 0); } while (n < 0 && errno == EINTR);
    return n == (ssize_t)out_len;
#endif
}

int32_t bm_sha256(SLICE(data), BUFFER(out)) {
    if (out_len != 32 || data_len > 4096) return 0;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return 0;
    NTSTATUS status = BCryptHash(alg, NULL, 0, (PUCHAR)data, (ULONG)data_len, out, 32);
    BCryptCloseAlgorithmProvider(alg, 0);
    return status >= 0;
#elif defined(__APPLE__)
    return CC_SHA256(data, (CC_LONG)data_len, out) != NULL;
#else
    // The encrypted store already links libsodium. Keep PKCE on that same
    // implementation instead of initializing another library just for login.
    return sodium_init() >= 0 && crypto_hash_sha256(out, data, data_len) == 0;
#endif
}

static const char *const slots[] = {
    "preferences.bm", NULL, "mailbox.bm", "pending.bm",
    "agent.sock", "agent.lock", "draft.bm", "audit.bm", "session", "calendar.bm", "portraits.bm"
};

// The index and each bounded thumbnail are independent encrypted files.
static const char *slot_name(int slot, char name[32]) {
    if (slot == 2048) return "intelligence.bm";
    if (slot == 2049) return "highlights.bm";
    if (slot == 2050) return "receipts.bm";
    if (slot == 2051) return "relay.bm";
    if (slot == 2052) return "renewal.bm";
    if (slot == 2053) return "indexes.bm";
    if (slot == 2054) return "accounts.bm";
    if (slot == 2057) return "interaction-sounds";
    if (slot == 2058) return "release.pending";
    if (slot == 2059) return "release.install";
    if (slot == 2060) return "release.previous";
    if (slot == 2055) return "desktop-client"; // Presence only, no ID or secret.
    if (slot >= 4608 && slot < 4608 + 83) {
        snprintf(name, 32, "calendar-%02d.bm", slot - 4608);
        return name;
    }
    if (slot >= 8192 && slot < 65536) {
        snprintf(name, 32, "contacts-%05d.bm", slot - 8192);
        return name;
    }
    if (slot >= 4096 && slot < 4608) {
        snprintf(name, 32, "highlights-%03d.bm", slot - 4096);
        return name;
    }
    if (slot >= 0 && (size_t)slot < sizeof(slots)/sizeof(slots[0])) return slots[slot];
    if (slot >= 65536) {
        snprintf(name, 32, "mail-%010d.bm", slot);
        return name;
    }
    if (slot < 11 || slot >= 11 + 1024) return NULL;
    snprintf(name, 32, "portrait-%04d.bm", slot - 11);
    return name;
}

// Signed-out indexes can be reused after verification. Drafts, credentials
// and preferences have an independent lifetime. Empty selectors preserve
// the original single-account layout without moving the index on upgrade.
static char mailbox[23], profile[23];
static int32_t select_location(char dest[23], SLICE(name)) {
    if (name_len && name_len != 22) return 0;
    for (size_t i = 0; i < name_len; i++) {
        unsigned char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
    }
    if (name_len) memcpy(dest, name, name_len);
    dest[name_len] = 0;
    return 1;
}

int32_t bm_mailbox(SLICE(name)) { return select_location(mailbox, name, name_len); }

// Restoring a validated selector must be possible even when storage became
// unavailable during a read. Let the next I/O fail in its own directory.
int32_t bm_restore_profile(SLICE(name)) { return select_location(profile, name, name_len); }

static const char *location(int slot) {
    // The local agent socket, lock, login marker and catalogs belong to the
    // installation. Neither a profile change nor a logout relocates them.
    if (slot == 4 || slot == 5 || slot == 8 || slot == 2053 || slot == 2054 || slot == 2055 || (slot >= 2056 && slot <= 2060)) return "";
    return slot >= 65536 ? mailbox : profile;
}

#ifdef _WIN32
typedef wchar_t Path[4096];
static bool path_for(int slot, Path out, bool temporary) {
    char name[32];
    const char *file = slot_name(slot, name);
    if (!file) return false;
    const wchar_t *dir = _wgetenv(L"BOLTMAIL_HOME");
    const wchar_t *default_dir = _wgetenv(L"LOCALAPPDATA");
    if (!dir && !default_dir) return false;
    if (swprintf(out, 4000, L"%ls%ls", dir ? dir : default_dir, dir ? L"" : L"\\Boltmail") <= 0) return false;
    if (_wmkdir(out) && errno != EEXIST) return false;
    size_t n = wcslen(out);
    const char *folder = location(slot);
    if (*folder) {
        if (swprintf(out + n, 4096 - n, slot >= 65536 ? L"\\index-%hs" : L"\\local-%hs", folder) <= 0 ||
            (_wmkdir(out) && errno != EEXIST)) return false;
        DWORD attrs = GetFileAttributesW(out);
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return false;
        n = wcslen(out);
    }
    return swprintf(out + n, 4096 - n, L"\\%hs%ls", file, temporary ? L".new" : L"") > 0;
}
#else
typedef char Path[PATH_MAX];
static bool path_for(int slot, Path out, bool temporary) {
    char name[32];
    const char *file = slot_name(slot, name);
    if (!file) return false;
    const char *dir = getenv("BOLTMAIL_HOME");
    const char *home = getenv("HOME");
    if (!dir && !home) return false;
#ifdef __APPLE__
    const char *suffix = "/Library/Application Support/Boltmail";
#else
    const char *suffix = "/.config/boltmail";
    const char *config = getenv("XDG_CONFIG_HOME");
    if (!dir && config && config[0] == '/') { home = config; suffix = "/boltmail"; }
#endif
    int len = snprintf(out, PATH_MAX, "%s%s", dir ? dir : home, dir ? "" : suffix);
    if (len <= 0 || len >= PATH_MAX - 104 || out[0] != '/') return false;
    if (mkdir(out, 0700) && errno != EEXIST) {
        if (errno != ENOENT) return false;
        char *slash = strrchr(out, '/');
        if (!slash) return false;
        *slash = 0;
        int ok = !mkdir(out, 0700) || errno == EEXIST;
        *slash = '/';
        if (!ok || (mkdir(out, 0700) && errno != EEXIST)) return false;
    }
    struct stat s;
    if (lstat(out, &s) || !S_ISDIR(s.st_mode) || s.st_uid != geteuid()) return false;
    if (s.st_mode & 077) return false;
    const char *folder = location(slot);
    if (*folder) {
        int added = snprintf(out + len, PATH_MAX - (size_t)len, slot >= 65536 ? "/index-%s" : "/local-%s", folder);
        if (added != 29 || (mkdir(out, 0700) && errno != EEXIST)) return false;
        if (lstat(out, &s) || !S_ISDIR(s.st_mode) || s.st_uid != geteuid() || (s.st_mode & 077)) return false;
        len += added;
    }
    snprintf(out + len, PATH_MAX - (size_t)len, "/%s%s", file, temporary ? ".new" : "");
    return true;
}

bool bm_agent_path(bool lock, char *out, size_t cap) {
    Path path;
    if (!path_for(lock ? 5 : 4, path, false) || strlen(path) >= cap) return false;
    strcpy(out, path);
    return true;
}
#endif

// Match only numbered files from the selected account. Include the
// temporary files left by interrupted atomic writes.
static bool cache_suffix(const char *suffix) {
    return !strcmp(suffix, ".bm") || !strcmp(suffix, ".bm.new") ||
        (!strncmp(suffix, ".bm.new.", 8) && strlen(suffix + 8) == 6);
}

static bool cache_file(const char *name, int source, int first) {
    if (source < 0) {
        if (strncmp(name, "mail-", 5)) return false;
        for (int i = 5; i < 15; ++i) if (name[i] < '0' || name[i] > '9') return false;
        return cache_suffix(name + 15);
    }
    if (strncmp(name, "contacts-", 9)) return false;
    int page = 0;
    for (int i = 9; i < 14; ++i) {
        if (name[i] < '0' || name[i] > '9') return false;
        page = 10 * page + (name[i] - '0');
    }
    return page < 65536 - 8192 && (source == 2 || page % 2 == source) &&
           page / 2 >= first && cache_suffix(name + 14);
}

int32_t bm_profile(SLICE(name)) {
    char old[sizeof profile];
    Path path;
    memcpy(old, profile, sizeof old);
    if (!select_location(profile, name, name_len)) return 0;
    if (!*profile || path_for(0, path, false)) return 1;
    memcpy(profile, old, sizeof profile);
    return 0;
}

static int32_t clear_numbered_cache(int source, int first) {
    Path root;
    if (!path_for(source < 0 ? 65536 : 8192, root, false)) return 0;
    bool ok = true;
#ifdef _WIN32
    wchar_t *tail = wcsrchr(root, L'\\') + 1;
    wcscpy(tail, source < 0 ? L"mail-*" : L"contacts-*");
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(root, &f);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        char name[32];
        size_t n = wcstombs(name, f.cFileName, sizeof name);
        if (n >= sizeof name || !cache_file(name, source, first) || (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        wcscpy(tail, f.cFileName);
        if (!DeleteFileW(root) && GetLastError() != ERROR_FILE_NOT_FOUND) ok = false;
    } while (FindNextFileW(h, &f));
    if (GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(h);
#else
    *strrchr(root, '/') = 0;
    DIR *dir = opendir(root);
    if (!dir) return 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) { if (errno) ok = false; break; }
        if (cache_file(entry->d_name, source, first) && unlinkat(dirfd(dir), entry->d_name, 0) && errno != ENOENT) ok = false;
    }
    closedir(dir);
#endif
    return ok;
}

int32_t bm_clear_mail(void) { return clear_numbered_cache(-1, 0); }

int32_t bm_clear_contacts(int32_t source, int32_t first) {
    if (source < 0 || source > 2 || first < 0 || first > 28672) return 0;
    return clear_numbered_cache(source, first);
}

bool bm_pending_path(Path out) { return path_for(2058, out, false); }

int64_t bm_read(int32_t slot, BUFFER(out)) {
    Path path;
    if (!path_for(slot, path, false)) return -1;
#ifdef _WIN32
    FILE *f = _wfopen(path, L"rb");
#else
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid()) { close(fd); return -1; }
    FILE *f = fdopen(fd, "rb");
    if (!f) close(fd);
#endif
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return -1; }
    long n = ftell(f);
    if (n < 0 || n > 16 * 1024 * 1024) { fclose(f); return -1; }
    if (out_len) {
        rewind(f);
        if ((size_t)n > out_len || fread(out, 1, (size_t)n, f) != (size_t)n) n = -1;
    }
    fclose(f);
    return n;
}

int32_t bm_save(int32_t slot, SLICE(data)) {
    Path dest, tmp;
    if (data_len > 16 * 1024 * 1024 || !path_for(slot, dest, false) || !path_for(slot, tmp, true)) return 0;
#ifdef _WIN32
    if (!data_len) return DeleteFileW(dest) || GetLastError() == ERROR_FILE_NOT_FOUND;
    FILE *f = _wfopen(tmp, L"wb");
    if (!f) return 0;
    bool ok = fwrite(data, 1, data_len, f) == data_len && !fflush(f) && !_commit(_fileno(f));
    ok = !fclose(f) && ok;
    if (ok && MoveFileExW(tmp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 1;
    DeleteFileW(tmp);
#else
    if (!data_len) return unlink(dest) == 0 || errno == ENOENT;
    size_t n = strlen(tmp);
    memcpy(tmp + n, ".XXXXXX", 8);
    int fd = mkstemp(tmp);
    if (fd < 0) return 0;
    size_t at = 0;
    while (at < data_len) {
        ssize_t wrote = write(fd, data + at, data_len - at);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) break;
        at += (size_t)wrote;
    }
    bool ok = at == data_len && !fsync(fd);
    ok = !close(fd) && ok;
    if (ok && !rename(tmp, dest)) return 1;
    unlink(tmp);
#endif
    return 0;
}

// Keep file selection separate from local attachment references. A provider
// response or a restored draft can never supply an arbitrary file path.
#include "attachments.h"

bool bm_part_id(Bytes id, size_t length) {
    if (!id || length != BM_PART_ID) return false;
    for (size_t i = 0; i < length; ++i) {
        uint8_t c = id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') || c == '-' || c == '_')) return false;
    }
    return true;
}

static bool part_path(Bytes id, Path path) {
    if (!bm_part_id(id, BM_PART_ID) || !path_for(6, path, false)) return false;
#ifdef _WIN32
    wchar_t *base = wcsrchr(path, L'\\');
    if (!base || base - path > 4020) return false;
    return swprintf(base + 1, 72, L"part-%.*hs.bm", BM_PART_ID, (const char *)id) == 51;
#else
    char *base = strrchr(path, '/');
    if (!base || base - path > PATH_MAX - 72) return false;
    return snprintf(base + 1, 71, "part-%.*s.bm", BM_PART_ID, (const char *)id) == 51;
#endif
}

#ifdef _WIN32
static FILE *open_part(const wchar_t *path, bool create, size_t *length) {
    HANDLE handle = CreateFileW(path, create ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        NULL, create ? CREATE_NEW : OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (handle == INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nFileSizeHigh || info.nFileSizeLow > 2 * BM_FILE_LIMIT) {
        CloseHandle(handle);
        return NULL;
    }
    int fd = _open_osfhandle((intptr_t)handle, (create ? _O_WRONLY : _O_RDONLY) | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) { CloseHandle(handle); return NULL; }
    FILE *f = _fdopen(fd, create ? "wb" : "rb");
    if (!f) _close(fd);
    if (length) *length = info.nFileSizeLow;
    return f;
}
#else
static FILE *open_part(const char *path, bool create, size_t *length) {
    int flags = create ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY;
    int fd = open(path, flags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return NULL;
    struct stat s;
    if (fstat(fd, &s) || !S_ISREG(s.st_mode) || s.st_size < 0 || s.st_size > 2 * BM_FILE_LIMIT ||
        (!length && (s.st_uid != geteuid() || (s.st_mode & 077)))) {
        close(fd);
        return NULL;
    }
    if (length) *length = (size_t)s.st_size;
    FILE *f = fdopen(fd, create ? "wb" : "rb");
    if (!f) close(fd);
    return f;
}
#endif

FILE *bm_chosen_file(SLICE(path), size_t *length) {
    if (!path_len || path_len > 32767 || memchr(path, 0, path_len)) return NULL;
#ifdef _WIN32
    wchar_t *name = wide((const char *)path, (int)path_len);
#else
    char *name = copy_bytes(path, path_len);
#endif
    if (!name) return NULL;
    FILE *f = open_part(name, false, length);
    free(name);
    return f;
}

// Read the user's Google download directly into a bounded buffer. Unlike
// mail attachments this file must never be copied into the outbox or cache.
int64_t bm_read_client_json(SLICE(path), BUFFER(out)) {
    size_t n = 0;
    FILE *f = bm_chosen_file(path, path_len, &n);
    if (!f) return -1;
    bool ok = n && n <= out_len && n <= 32768 && fread(out, 1, n, f) == n &&
              fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!ok) wipe((char *)out, out_len);
    return ok ? (int64_t)n : -1;
}

FILE *bm_attachment_open(Bytes id, bool create) {
    Path path;
    if (!part_path(id, path)) return NULL;
    return open_part(path, create, NULL);
}

int32_t bm_attachment_remove(SLICE(id)) {
    Path path;
    if (id_len != BM_PART_ID || !part_path(id, path)) return 0;
#ifdef _WIN32
    return DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND;
#else
    return unlink(path) == 0 || errno == ENOENT;
#endif
}

// Only the macOS host has a separate system menu bar.
#ifndef __APPLE__
// Other backends draw controls and overlays to one surface.
void bm_focus_layer(int64_t x, int64_t y) { (void)x; (void)y; }

void bm_menu_binding(int64_t key, int64_t mods, int64_t next, int64_t flags) {
    (void)key; (void)mods; (void)next; (void)flags;
}
#endif
