#pragma once
#include "network.h"

#include "model_pipe.h"
#ifdef __APPLE__
#include <mach-o/dyld.h>

// Only the signed helper next to this executable qualifies. Never resolve
// the default on-device model through user preferences or the search path.
static int apple_model(struct Job *j) {
    if (__builtin_available(macOS 26.0, *)) {
        char binary[PATH_MAX], path[PATH_MAX];
        uint32_t n = sizeof binary;
        if (_NSGetExecutablePath(binary, &n) || !realpath(binary, path)) return -4;
        char *base = strrchr(path, '/');
        const char part[] = "/MacOS";
        if (!base || base - path < (ptrdiff_t)(sizeof part - 1)) return -4;
        base -= sizeof part - 1;
        if (strncmp(base, part, sizeof part - 1)) return -4;
        const char helper[] = "/Helpers/BoltmailIntelligence";
        if (base - path > (ptrdiff_t)(sizeof path - sizeof helper)) return -4;
        memcpy(base, helper, sizeof helper);
        const bool probe = !strcmp(j->method, "PROBE");
        char *args[] = {path, probe ? "--probe" : NULL, NULL};
        return pipe_command(j, args, probe ? 12000 : 45000);
    }
    return -4;
}
#endif

static bool client_setup_allowed(const struct Job *j) {
    const bool pi = !strcmp(j->url, "pi");
    const bool remove = !strcmp(j->method, "REMOVE");
    // Legacy Pi registrations have a public 22-character ID. Revocation
    // must still remove the original server name.
    if (j->body_len != (pi ? 43u : 22u) && !(pi && remove && j->body_len == 22)) return false;
    return !*j->token && !*j->etag && preset(j->url) &&
        (!strcmp(j->method, "REGISTER") || remove) &&
        strspn(j->body, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == j->body_len;
}

// A unique config name avoids overwriting or removing a hand-configured
// server. The public registration ID cannot authorize a different launcher.
static int client_setup(struct Job *j) {
    AppPath program, self;
    if (!find_program(j->url, program) || !own_program(self)) return -4;
    const bool add = !strcmp(j->method, "REGISTER");
    const bool claude = !strcmp(j->url, "claude");
    const bool pi = !strcmp(j->url, "pi");
    char name[32], registration[80];
    snprintf(name, sizeof name, "boltmail-%.8s", j->body);
    char *args[16] = {program, "mcp", add ? "add" : "remove"};
    int at = 3;
    if (claude) {
        args[at++] = "--scope"; args[at++] = "user";
        if (add) { args[at++] = "--transport"; args[at++] = "stdio"; }
    }
    args[at++] = name;
    if (add) {
        if (pi) {
            // Pi overwrites argv at startup. Give just this registration to
            // the relay via Pi's environment, never the manual mailbox key.
            snprintf(registration, sizeof registration, "BOLTMAIL_PI_REGISTRATION=%s", j->body);
            args[at++] = "--env"; args[at++] = registration;
            args[at++] = "--exposure"; args[at++] = "direct";
        } else snprintf(registration, sizeof registration, "--registration=%s", j->body);
        args[at++] = "--"; args[at++] = self;
        args[at++] = "--mcp"; args[at++] = pi ? "--pi-registration" : registration;
    }
    struct ModelPipe p = {0};
    bool spawned = pipe_spawn(&p, args, 18000);
    wipe(registration, sizeof registration);
    if (!spawned) return -4;
    bool done = pipe_eof(&p) && pipe_read_bytes(&p, j, false);
    bool ok = pipe_close(&p, j, done);
    // CLI logs can include private config. Return only the program path.
    bm_discard(j);
    return ok && bm_append(j, program, strlen(program)) ? 200 : -1;
}

// An intelligence job has a closed command line. Prompt text only travels
// over stdin. User-installed MCP servers take no arguments and must be
// picked by absolute path in Settings. No shell is involved.
static int run_assistant(struct Job *j) {
    AppPath app;
    if (!find_program(j->url, app)) return -4;
    if (!strcmp(j->url, "claude")) {
        char *args[] = {app, "--print", "--output-format", "text", "--tools", "", "--strict-mcp-config",
            "--safe-mode", "--no-session-persistence", "--disable-slash-commands", NULL};
        return pipe_command(j, args, 60000);
    }
    if (!strcmp(j->url, "codex")) {
        char *args[] = {app, "exec", "--ephemeral", "--ignore-user-config", "--skip-git-repo-check",
            "--sandbox", "read-only", "--no-subagents", "--disable", "shell_tool", "--disable", "unified_exec",
            "--disable", "apps", "--disable", "plugins", "--disable", "image_generation",
            "-c", "web_search=\"disabled\"", "-", NULL};
        return pipe_command(j, args, 60000);
    }
    if (!strcmp(j->url, "pi")) {
        char *args[] = {app, "--print", "--no-tools", "--no-extensions", "--no-skills", "--no-session",
            "--no-prompt-templates", "--no-context-files", "--no-mcp", NULL};
        return pipe_command(j, args, 60000);
    }
    return -4;
}

// The model channel owns one stdio exchange. Keep the same process and
// deadline between packets. The Blood state machine interprets every line.
static struct ModelPipe dialogue;
static bool in_dialogue;
static size_t input_bytes;

static void close_dialogue(void) {
    if (!in_dialogue) return;
    pipe_close(&dialogue, NULL, false);
    in_dialogue = false;
    mark_classifier(NULL);
}

static int rpc_packet(struct Job *j) {
    if (strcmp(j->method, "RPC")) {
        close_dialogue();
        AppPath grok;
        char *server[] = {j->url, NULL};
        char *acp[] = {grok, "--no-auto-update", "--tools", "", "--deny", "MCPTool", "--sandbox", "strict",
                       "--no-memory", "--no-subagents", "--disable-web-search", "agent", "stdio", NULL};
        const bool use_acp = !strcmp(j->method, "GROK");
        if (use_acp && !find_program("grok", grok)) return -4;
        if (!pipe_spawn(&dialogue, use_acp ? acp : server, 60000)) return -4;
        mark_classifier(&dialogue);
        in_dialogue = true;
        input_bytes = 0;
    }
    if (!in_dialogue) return -1;
    input_bytes += j->body_len;
    if (input_bytes <= 65536 && pipe_write(&dialogue, j)) {
        // Older stdio servers can stay silent until an initialize request.
        // Leave the original overall deadline in force across fallback.
        bool probe = !strcmp(j->method, "MCP");
        if (probe) dialogue.deadline -= 57000;
        bool received = pipe_read_bytes(&dialogue, j, true);
        if (probe) dialogue.deadline += 57000;
        if (received) return 200;
        if (probe && !j->length && !atomic_load(&j->cancelled)) return 204;
    }
    close_dialogue();
    return -1;
}

static bool local_model_allowed(const struct Job *j) {
    if (*j->token || *j->etag || strlen(j->body) != j->body_len) return false;
    if (!strcmp(j->method, "AGENT")) {
        return j->body_len && (!strcmp(j->url, "claude") || !strcmp(j->url, "codex") || !strcmp(j->url, "pi"));
    }
    if (!strcmp(j->method, "MCP")) return program_path(j->url) && j->body_len && j->body[j->body_len-1] == '\n';
    if (*j->url) return false;
    if (!strcmp(j->method, "GROK")) return j->body_len && j->body[j->body_len-1] == '\n';
    if (!strcmp(j->method, "RPC")) return !j->body_len || j->body[j->body_len-1] == '\n';
    return (!strcmp(j->method, "PROBE") && !j->body_len) ||
           (!strcmp(j->method, "APPLE") && j->body_len > 0);
}

static int local_model(struct Job *j) {
    if (!strcmp(j->method, "AGENT")) return run_assistant(j);
    if (!strcmp(j->method, "MCP") || !strcmp(j->method, "GROK") || !strcmp(j->method, "RPC")) return rpc_packet(j);
#ifdef __APPLE__
    return apple_model(j);
#else
    return -4;
#endif
}
