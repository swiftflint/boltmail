#include "bridge.h"

// Operations 0..2 read, replace and delete the Google login. 3..5
// address an independent, token-free key for signed-out mail indexes.
// 6..8 store the user's desktop client independently of any mailbox.
#ifdef __APPLE__
#include <Security/Security.h>

int64_t bm_vault(int32_t op, SLICE(data), BUFFER(out)) {
    if (op < 0 || op > 8) return -1;
    const void *keys[] = { kSecClass, kSecAttrService, kSecAttrAccount };
    const void *values[] = { kSecClassGenericPassword, CFSTR("com.boltmail.desktop"),
                             op >= 6 ? CFSTR("Google desktop client") :
                             op >= 3 ? CFSTR("Offline mail") : CFSTR("Google") };
    op %= 3;
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    for (int i = 0; i < 3; i++) CFDictionarySetValue(query, keys[i], values[i]);
    int64_t result = -1;
    if (op == 0) {
        CFDataRef found = NULL;
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        OSStatus status = SecItemCopyMatching(query, (CFTypeRef *)&found);
        if (status == errSecItemNotFound) result = 0;
        if (status == errSecSuccess && found) {
            result = (int64_t)copy_out(out, out_len, CFDataGetBytePtr(found), (size_t)CFDataGetLength(found));
            CFRelease(found);
        }
    } else if (op == 1) {
        CFDataRef blob = CFDataCreate(NULL, data, (CFIndex)data_len);
        // A scope upgrade only changes the secret. Preserve the existing
        // item's access controls, including those from previous builds.
        const void *attributes[] = { kSecValueData };
        const void *contents[] = { blob };
        CFDictionaryRef update = CFDictionaryCreate(NULL, attributes, contents, 1,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        OSStatus status = SecItemUpdate(query, update);
        if (status == errSecItemNotFound) {
            CFDictionarySetValue(query, kSecValueData, blob);
            CFDictionarySetValue(query, kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly);
            status = SecItemAdd(query, NULL);
        }
        if (status == errSecSuccess) result = 1;
        CFRelease(update);
        CFRelease(blob);
    } else if (op == 2) {
        OSStatus status = SecItemDelete(query);
        if (status == errSecSuccess || status == errSecItemNotFound) result = 1;
    }
    CFRelease(query);
    return result;
}

#elif defined(_WIN32)
#include <wincred.h>
int64_t bm_vault(int32_t op, SLICE(data), BUFFER(out)) {
    if (op < 0 || op > 8) return -1;
    wchar_t *target = op >= 6 ? L"Boltmail:Google desktop client" :
                      op >= 3 ? L"Boltmail:Offline mail" : L"Boltmail:Google";
    op %= 3;
    if (op == 0) {
        PCREDENTIALW item;
        if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &item)) return GetLastError() == ERROR_NOT_FOUND ? 0 : -1;
        size_t n = copy_out(out, out_len, item->CredentialBlob, item->CredentialBlobSize);
        CredFree(item);
        return (int64_t)n;
    }
    if (op == 1 && data_len <= CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        CREDENTIALW item = {0};
        item.Type = CRED_TYPE_GENERIC;
        item.TargetName = target;
        item.UserName = L"Google";
        item.Persist = CRED_PERSIST_LOCAL_MACHINE;
        item.CredentialBlob = (LPBYTE)data;
        item.CredentialBlobSize = (DWORD)data_len;
        return CredWriteW(&item, 0) ? 1 : -1;
    }
    if (op == 2) return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND ? 1 : -1;
    return -1;
}
#else
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <fcntl.h>
#include "launch.h"

// Use the system libsecret client for the rare sign-in, unlock and logout
// operations. An anonymous socket is the only channel for secret bytes.
// Never pass a password through argv, the environment or a temporary file.
static const char secret_tool[] = "/usr/bin/secret-tool";
static const char *vault_entry(int op) {
    return op >= 6 ? "Google desktop client" : op >= 3 ? "Offline mail" : "Google";
}
static const char *vault_label(int op) {
    return op >= 6 ? "Boltmail · Google desktop client" : op >= 3 ? "Boltmail · Offline mail" : "Boltmail · Google";
}
static int64_t keyring_client(int op, SLICE(data), BUFFER(out)) {
    const char *entry = vault_entry(op);
    char label[80];
    snprintf(label, sizeof label, "--label=%s", vault_label(op));
    op %= 3;
    char *args[9];
    int n = 0;
    args[n++] = "secret-tool";
    args[n++] = op == 0 ? "lookup" : op == 1 ? "store" : "clear";
    if (op == 1) args[n++] = label;
    args[n++] = "xdg:schema"; args[n++] = "com.boltmail.desktop";
    args[n++] = "provider"; args[n++] = (char *)entry; args[n] = NULL;
    int fd[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd)) return -1;
    pid_t pid;
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (!rc) {
        rc = posix_spawn_file_actions_adddup2(&actions, fd[1], STDIN_FILENO);
        if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, fd[1], STDOUT_FILENO);
        if (!rc) rc = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        if (!rc) rc = bm_launch(&pid, secret_tool, args, &actions);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(fd[1]);
    if (rc) { close(fd[0]); return -1; }
    size_t sent = 0, received = 0;
    while (sent < data_len) {
        ssize_t wrote = send(fd[0], data + sent, data_len - sent, MSG_NOSIGNAL);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) break;
        sent += (size_t)wrote;
    }
    shutdown(fd[0], SHUT_WR);
    bool ok = sent == data_len;
    if (op == 0) {
        for (;;) {
            uint8_t extra;
            bool full = received == out_len;
            ssize_t got = recv(fd[0], full ? &extra : out + received, full ? 1 : out_len - received, 0);
            if (got < 0 && errno == EINTR) continue;
            if (!got) break;
            if (got < 0 || full) { ok = false; break; }
            received += (size_t)got;
        }
    }
    close(fd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) { if (errno != EINTR) return -1; }
    if (!ok || !WIFEXITED(status) || WEXITSTATUS(status)) {
        if (received) wipe((char *)out, received);
        return -1;
    }
    return op == 0 ? (int64_t)received : 1;
}

// The in-process libsecret fallback uses the same schema and attributes.
// Don't unload it once used, as GLib owns worker threads.
static int64_t library_vault(int32_t op, SLICE(data), BUFFER(out)) {
    const char *entry = vault_entry(op);
    const char *label = vault_label(op);
    op %= 3;
    static void *lib;
    if (!lib) lib = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return -1;
    void *(*make)(const char *, int, ...) = dlsym(lib, "secret_schema_new");
    void (*drop)(void *) = dlsym(lib, "secret_schema_unref");
    char *(*lookup)(void *, void *, void *, ...) = dlsym(lib, "secret_password_lookup_sync");
    int (*store)(void *, const char *, const char *, const char *, void *, void *, ...) = dlsym(lib, "secret_password_store_sync");
    int (*clear)(void *, void *, void *, ...) = dlsym(lib, "secret_password_clear_sync");
    void (*release)(char *) = dlsym(lib, "secret_password_free");
    if (!make || !drop || !lookup || !store || !clear || !release) return -1;
    void *schema = make("com.boltmail.desktop", 0, "provider", 0, NULL);
    if (!schema) return -1;
    int64_t result = -1;
    if (op == 0) {
        char *found = lookup(schema, NULL, NULL, "provider", entry, NULL);
        result = found ? (int64_t)copy_out(out, out_len, found, strlen(found)) : 0;
        if (found) release(found);
    } else if (op == 1) {
        char *s = copy_bytes(data, data_len);
        if (s) {
            if (store(schema, NULL, label,
                               s, NULL, NULL, "provider", entry, NULL)) result = 1;
            wipe(s, data_len);
            free(s);
        }
    } else if (op == 2) {
        if (clear(schema, NULL, NULL, "provider", entry, NULL)) result = 1;
    }
    drop(schema);
    return result;
}

int64_t bm_vault(int32_t op, SLICE(data), BUFFER(out)) {
    if (op < 0 || op > 8 || (op % 3 != 1 && data_len) || data_len > 8192 ||
        (op % 3 == 1 && (!data_len || memchr(data, 0, data_len)))) return -1;
    if (access(secret_tool, X_OK) == 0) return keyring_client(op, data, data_len, out, out_len);
    return library_vault(op, data, data_len, out, out_len);
}
#endif
