// Disposable stdio fixtures for desktop inference tests. Each program is
// copied into a temporary directory, alongside a synthetic request record.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static FILE *record;
static char packet[20000];
static const char answer[] = "{\"category\":\"reply\",\"summary\":\"Review the sample pages tomorrow.\"}";

static void receive(const char *method) {
    if (!fgets(packet, sizeof packet, stdin) || !strstr(packet, method)) exit(21);
    if (strstr(packet, "Design review") || strstr(packet, "Live arrival")) exit(22);
}

static void result(const char *text) {
    puts(text);
    fflush(stdout);
}

static void capture(const char *method) {
    if (!fgets(packet, sizeof packet, stdin) || !strstr(packet, method)) exit(23);
    fputs(packet, record);
    fclose(record);
}

static int mcp(int legacy) {
    receive("server/discover");
    if (legacy) {
        result("{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32601,\"message\":\"Legacy\"}}");
        receive("\"initialize\"");
        result("{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{}}}}");
        receive("notifications/initialized");
    } else {
        result("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"resultType\":\"complete\",\"capabilities\":{\"tools\":{}}}}");
    }
    receive("tools/list");
    if (!!strstr(packet, "clientCapabilities") == legacy) return 24;
    result("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"resultType\":\"complete\",\"tools\":["
           "{\"name\":\"unrelated\"},{\"name\":\"classify_mail\",\"inputSchema\":"
           "{\"type\":\"object\",\"properties\":{\"prompt\":{\"type\":\"string\"}}}}]}}");
    capture("tools/call");
    if (!strstr(packet, "\"classify_mail\"") || !strstr(packet, "\"prompt\"") || strstr(packet, "unrelated")) return 25;
    printf("{\"jsonrpc\":\"2.0\",\"id\":4,\"result\":{\"resultType\":\"complete\",\"structuredContent\":%s}}\n", answer);
    fflush(stdout);
    return 0;
}

static int acp(void) {
    receive("initialize");
    result("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":1,\"authMethods\":[{\"id\":\"cached_token\"}]}}");
    receive("cached_token");
    result("{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{}}");
    receive("session/new");
    result("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"sessionId\":\"case1\"}}");
    capture("session/prompt");
    // All three messages can arrive on the same read.
    fputs("{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"case1\",\"update\":"
          "{\"sessionUpdate\":\"agent_thought_chunk\",\"content\":{\"type\":\"text\",\"text\":\"ignore\"}}}}\n"
          "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"case1\",\"update\":"
          "{\"sessionUpdate\":\"agent_message_chunk\",\"content\":{\"type\":\"text\","
          "\"text\":\"{\\\"category\\\":\\\"reply\\\",\\\"summary\\\":\\\"Review the sample pages tomorrow.\\\"}\"}}}}\n"
          "{\"jsonrpc\":\"2.0\",\"id\":4,\"result\":{\"stopReason\":\"end_turn\"}}\n", stdout);
    fflush(stdout);
    return 0;
}

static int flag(int n, char **args, const char *name) {
    for (int i = 1; i < n; ++i) if (!strcmp(args[i], name)) return i;
    return 0;
}

int main(int argc, char **argv) {
    if (getenv("BOLTMAIL_HOME") || getenv("BOLTMAIL_MCP_KEY") || getenv("BOLTMAIL_CLIENT_SECRET") ||
        getenv("ANTHROPIC_API_KEY") || getenv("OPENAI_API_KEY") || getenv("PROVIDER_TEST_FD")) return 1;
    const char *app = strrchr(argv[0], '/');
    if (!app) return 2;
    ++app;
    for (int i = 0; i < argc; ++i)
        if (strstr(argv[i], "Design review") || strstr(argv[i], "Live arrival") || strstr(argv[i], "email data")) return 3;
    char log[4096];
    if (snprintf(log, sizeof log, "%s.input", argv[0]) >= (int)sizeof log) return 4;
    record = fopen(log, "a");
    if (!record) return 5;
    if (!strcmp(app, "model") || !strcmp(app, "legacy")) return argc == 1 ? mcp(!strcmp(app, "legacy")) : 6;
    if (!strcmp(app, "wait")) { sleep(12); return 7; }
    if (!strcmp(app, "grok")) {
        if (!flag(argc, argv, "stdio") || !flag(argc, argv, "--deny") || !flag(argc, argv, "--no-subagents")) return 8;
        return acp();
    }
    if (!strcmp(app, "codex")) {
        if (!flag(argc, argv, "exec") || !flag(argc, argv, "--ephemeral") || !flag(argc, argv, "read-only") ||
            !flag(argc, argv, "--ignore-user-config") || !flag(argc, argv, "shell_tool")) return 9;
    } else if (!strcmp(app, "claude")) {
        int i = flag(argc, argv, "--tools");
        if (!i || i + 1 >= argc || *argv[i+1] || !flag(argc, argv, "--strict-mcp-config") ||
            !flag(argc, argv, "--no-session-persistence") || !flag(argc, argv, "--safe-mode")) return 10;
    } else if (!strcmp(app, "pi")) {
        if (!flag(argc, argv, "--no-tools") || !flag(argc, argv, "--no-mcp") || !flag(argc, argv, "--no-session")) return 11;
    } else return 12;
    while (fgets(packet, sizeof packet, stdin)) fputs(packet, record);
    fclose(record);
    result(answer);
    return 0;
}
