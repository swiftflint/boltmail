#pragma once
#include "agent_apps.h"
#ifdef _WIN32
#include "model_windows.h"
#else
#include "model_posix.h"
#endif

static inline void mark_classifier(const struct ModelPipe *p) {
#ifdef _WIN32
    atomic_store(&bm_classifier_pid, p ? GetProcessId(p->process) : 0);
#else
    atomic_store(&bm_classifier_pid, p ? (uint32_t)p->pid : 0);
#endif
}

static inline int pipe_command(struct Job *j, char **args, int timeout) {
    struct ModelPipe p = {0};
    if (!pipe_spawn(&p, args, timeout)) return -4;
    mark_classifier(&p);
    bool done = pipe_write(&p, j) && pipe_eof(&p) && pipe_read_bytes(&p, j, false);
    bool ok = pipe_close(&p, j, done);
    mark_classifier(NULL);
    return ok && j->length ? 200 : -1;
}
