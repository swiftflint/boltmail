// An isolated stand-in for an installed MCP client. The setup command
// records its argument vector without acting on any user configuration.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    // Act as a JS runtime with an absolute entry point in argv[1].
    if (argc >= 4 && (!*argv[1] || argv[1][0] == '/') && !strcmp(argv[2], "relay")) {
        ++argv;
        --argc;
    }
    if (argc >= 4 && !strcmp(argv[1], "mcp")) {
        const char *home = getenv("HOME");
        if (!home || home[0] != '/' || getenv("BOLTMAIL_CLIENT_SECRET") ||
            getenv("BOLTMAIL_MCP_KEY") || getenv("OPENAI_API_KEY")) return 2;
        char path[4096];
        if (snprintf(path, sizeof path, "%s/registration", home) >= (int)sizeof path) return 3;
        FILE *f = fopen(path, "w");
        if (!f) return 4;
        for (int i = 0; i < argc; ++i) fprintf(f, "%s\n", argv[i]);
        fclose(f);
        return 0;
    }
    if (argc < 3 || strcmp(argv[1], "relay")) return 5;
    pid_t pid = fork();
    if (pid == 0) { execv(argv[2], &argv[2]); _exit(6); }
    int status;
    return pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) ? WEXITSTATUS(status) : 7;
}
