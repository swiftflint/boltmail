// Only linked in a --keyring replay. Require the exact disposable bus
// selected by the test. Record the client's own peak while reaping it.
#include <sys/resource.h>
#include <sys/wait.h>
#include "bridge.h"

static pid_t measure_wait(pid_t pid, int *status, int options) {
    struct rusage usage = {0};
    pid_t rc = wait4(pid, status, options, &usage);
    if (rc > 0) {
        char path[4096];
        int n = snprintf(path, sizeof path, "%s/helper-peak", getenv("BOLTMAIL_HOME"));
        if (n > 0 && n < (int)sizeof path) {
            FILE *f = fopen(path, "a");
            if (f) { fprintf(f, "%ld\n", usage.ru_maxrss * 1024L); fclose(f); }
        }
    }
    return rc;
}

#define waitpid measure_wait
#define bm_vault isolated_vault
#include "keyring_impl.c"
#undef bm_vault
#undef waitpid

int64_t bm_vault(int32_t op, SLICE(data), BUFFER(out)) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    const char *bus = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!runtime || !bus || strncmp(runtime, "/tmp/bm-kr-", 11)) return -1;
    char expected[256];
    int n = snprintf(expected, sizeof expected, "unix:path=%s/bus,", runtime);
    if (n <= 0 || n >= (int)sizeof expected || strncmp(bus, expected, (size_t)n)) return -1;
    return isolated_vault(op, data, data_len, out, out_len);
}
