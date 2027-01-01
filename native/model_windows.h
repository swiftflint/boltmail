#pragma once
#include "network.h"

struct ModelPipe { HANDLE process, input, output, group; ULONGLONG deadline; };

// Match CommandLineToArgvW quoting, including empty args and a trailing
// backslash. CreateProcess also receives an explicit absolute executable.
static wchar_t *model_command(char **args) {
    wchar_t *cmd = calloc(32768, sizeof(wchar_t));
    if (!cmd) return NULL;
    size_t pos = 0;
    for (size_t i = 0; args[i]; ++i) {
        wchar_t *word = wide(args[i], -1);
        if (!word || pos + wcslen(word) * 2 + 4 >= 32767) { free(word); free(cmd); return NULL; }
        if (pos) cmd[pos++] = L' ';
        cmd[pos++] = L'"';
        size_t slashes = 0;
        for (const wchar_t *s = word; ; ++s) {
            if (*s == L'\\') { ++slashes; continue; }
            if (!*s || *s == L'"') slashes *= 2;
            if (*s == L'"') ++slashes;
            for (; slashes; --slashes) cmd[pos++] = L'\\';
            if (!*s) break;
            cmd[pos++] = *s;
        }
        cmd[pos++] = L'"';
        free(word);
    }
    return cmd;
}

static wchar_t *model_environment(void) {
    static const wchar_t *const names[] = {L"APPDATA", L"CLAUDE_CONFIG_DIR", L"CODEX_HOME", L"HOME", L"HOMEDRIVE", L"HOMEPATH", L"LOCALAPPDATA",
        L"NO_COLOR", L"PATH", L"PATHEXT", L"PI_CODING_AGENT_DIR", L"PRIME_HOME", L"ProgramData", L"ProgramFiles", L"SystemRoot", L"TEMP", L"TMP",
        L"USERDOMAIN", L"USERNAME", L"USERPROFILE", L"WINDIR"};
    wchar_t *block = calloc(32768, sizeof(wchar_t));
    if (!block) return NULL;
    size_t used = 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
        const wchar_t *v = !wcscmp(names[i], L"NO_COLOR") ? L"1" : _wgetenv(names[i]);
        if (!v || !*v) continue;
        size_t n = wcslen(names[i]) + 1 + wcslen(v) + 1;
        if (used + n >= 32768 || swprintf(block + used, n, L"%ls=%ls", names[i], v) <= 0) {
            free(block);
            return NULL;
        }
        used += n;
    }
    return block;
}

static void model_release(struct ModelPipe *p) {
    if (p->group) CloseHandle(p->group);
    if (p->process) CloseHandle(p->process);
    if (p->input) CloseHandle(p->input);
    if (p->output) CloseHandle(p->output);
    *p = (struct ModelPipe){0};
}

static bool pipe_spawn(struct ModelPipe *p, char **args, int timeout) {
    if (p->process || !args || !args[0] || !program_path(args[0])) return false;
    bool ok = false, attrs = false;
    wchar_t *exe = wide(args[0], -1), *cmd = model_command(args), *env = model_environment();
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    STARTUPINFOEXW si = {0};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    HANDLE child[3] = {0};
    PROCESS_INFORMATION process = {0};
    SIZE_T size = 0;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    wchar_t root[MAX_PATH];
    UINT length = GetWindowsDirectoryW(root, MAX_PATH);
    if (!exe || !cmd || !env || !length || length >= MAX_PATH) goto done;
    // The total input for one task is bounded below this capacity.
    if (!CreatePipe(&child[0], &p->input, &sa, 131072) || !CreatePipe(&p->output, &child[1], &sa, 65536) ||
        !SetHandleInformation(p->input, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(p->output, HANDLE_FLAG_INHERIT, 0)) goto done;
    child[2] = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (child[2] == INVALID_HANDLE_VALUE) goto done;
    si.StartupInfo.hStdInput = child[0];
    si.StartupInfo.hStdOutput = child[1];
    si.StartupInfo.hStdError = child[2];
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    si.lpAttributeList = malloc(size);
    if (!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) goto done;
    attrs = true;
    if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, child,
                                   sizeof child, NULL, NULL)) goto done;
    p->group = CreateJobObjectW(NULL, NULL);
    if (!p->group || !SetInformationJobObject(p->group, JobObjectExtendedLimitInformation, &limits, sizeof limits)) goto done;
    if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW |
                        CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, env, root, &si.StartupInfo, &process)) goto done;
    p->process = process.hProcess;
    if (!AssignProcessToJobObject(p->group, p->process) || ResumeThread(process.hThread) == (DWORD)-1) {
        TerminateProcess(p->process, 1);
    } else {
        p->deadline = GetTickCount64() + timeout;
        ok = true;
    }
    CloseHandle(process.hThread);
done:
    for (size_t i = 0; i < 3; ++i) if (child[i] && child[i] != INVALID_HANDLE_VALUE) CloseHandle(child[i]);
    if (attrs) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    free(exe); free(cmd); free(env);
    if (!ok) model_release(p);
    return ok;
}

static bool pipe_write(const struct ModelPipe *p, const struct Job *j) {
    DWORD written = 0;
    return !atomic_load(&j->cancelled) && GetTickCount64() < p->deadline &&
           (!j->body_len || (WriteFile(p->input, j->body, (DWORD)j->body_len, &written, NULL) && written == j->body_len));
}
static bool pipe_eof(struct ModelPipe *p) {
    CloseHandle(p->input);
    p->input = NULL;
    return true;
}
static bool pipe_read_bytes(const struct ModelPipe *p, struct Job *j, bool line) {
    char buffer[8192];
    bool complete = false;
    while (!atomic_load(&j->cancelled) && GetTickCount64() < p->deadline) {
        DWORD n = 0, got = 0;
        if (!PeekNamedPipe(p->output, buffer, sizeof buffer, &n, NULL, NULL)) {
            complete = !line && GetLastError() == ERROR_BROKEN_PIPE;
            break;
        }
        if (!n) { Sleep(15); continue; }
        const char *end = line ? memchr(buffer, '\n', n) : NULL;
        if (end) n = (DWORD)(end - buffer) + 1;
        if (!ReadFile(p->output, buffer, n, &got, NULL) || !got || !bm_append(j, buffer, got)) break;
        if (end && got == n) { complete = true; break; }
    }
    wipe(buffer, sizeof buffer);
    return complete;
}
static bool pipe_close(struct ModelPipe *p, struct Job *j, bool success) {
    if (!p->process) return false;
    DWORD status = 1;
    while (success && !atomic_load(&j->cancelled) && GetTickCount64() < p->deadline) {
        DWORD state = WaitForSingleObject(p->process, 40);
        if (state == WAIT_TIMEOUT) continue;
        if (state == WAIT_OBJECT_0) GetExitCodeProcess(p->process, &status);
        break;
    }
    model_release(p);
    return status == 0;
}
