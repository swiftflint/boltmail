#pragma once
#include "bridge.h"
#include <errno.h>
#include <spawn.h>
#include <unistd.h>

extern char **environ;

// Don't forward optional API credentials, MCP grants or the desktop OAuth
// configuration to a browser, a file picker, or a credential utility.
static inline int bm_launch(pid_t *pid, const char *path, char **args, posix_spawn_file_actions_t *actions) {
    size_t count = 0;
    while (environ[count]) count++;
    char **env = calloc(count + 1, sizeof *env);
    if (!env) return ENOMEM;
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        char *entry = environ[i];
        if (!strncmp(entry, "BOLTMAIL_", 9) && strncmp(entry, "BOLTMAIL_HOME=", 14)) continue;
        env[used++] = entry;
    }
    int rc = 0;
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 34)
    rc = posix_spawn_file_actions_addclosefrom_np(actions, 3);
#endif
#endif
    if (!rc) {
        if (*path == '/') rc = posix_spawn(pid, path, actions, NULL, args, env);
        else rc = posix_spawnp(pid, path, actions, NULL, args, env);
    }
    free(env);
    return rc;
}
