// Windows launcher checks. Build and run from the repository root:
// clang -std=c23 -DUNICODE -D_UNICODE -Inative tests/agent_peer_windows.c -o build/agent-peer.exe -ladvapi32
#include "network.h"
#include <stdio.h>
#undef NDEBUG
#include <assert.h>
typedef HANDLE Channel;
#include "agent_peer.h"

atomic_uint bm_classifier_pid;

#define APP "C:\\Users\\me\\AppData\\Local\\Claude-Data\\claude_pzs8sxrjxfjjc\\claude-code\\"
#define CLI "C:\\Users\\me\\.local\\bin\\claude.exe"

int main(int argc, char **argv) {
    // Run again as a child, so the parent is a known program.
    if (argc == 3) return launched_by(GetCurrentProcessId(), argv[1], false) == (argv[2][0] == '1') ? 0 : 1;

    _wputenv_s(L"LOCALAPPDATA", L"C:\\Users\\me\\AppData\\Local");
    assert(claude_app(APP "2.1.358\\30b9c0b19dc4\\claude.exe", CLI));
    assert(claude_app(APP "3.0.0\\abcdef\\CLAUDE.EXE", CLI));
    // Only a Claude pairing qualifies.
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\claude.exe", "C:\\bin\\codex.exe"));
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\claude.exe", "C:\\bin\\notclaude.exe"));
    // Other files, depths and folders do not.
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\node.exe", CLI));
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\claude.exe.exe", CLI));
    assert(!claude_app(APP "2.1.358\\claude.exe", CLI));
    assert(!claude_app(APP "claude.exe", CLI));
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\deep\\claude.exe", CLI));
    assert(!claude_app(APP "..\\evil\\claude.exe", CLI));
    assert(!claude_app(APP "2.1.358\\..\\claude.exe", CLI));
    assert(!claude_app(APP "\\\\claude.exe", CLI));
    assert(!claude_app("C:\\Users\\me\\AppData\\Local\\Claude-Data\\claude_other\\claude-code\\1\\2\\claude.exe", CLI));
    assert(!claude_app("C:\\Temp\\claude-code\\1\\2\\claude.exe", CLI));
    assert(!claude_app("", CLI) && !claude_app(CLI, CLI));
    _wputenv_s(L"LOCALAPPDATA", L"");
    assert(!claude_app(APP "2.1.358\\30b9c0b19dc4\\claude.exe", CLI));

    AppPath self;
    assert(own_program(self));
    char run[APP_PATH * 2 + 32];
    snprintf(run, sizeof run, "\"\"%s\" \"%s\" 0\"", self, "C:\\unregistered\\claude.exe");
    assert(system(run) == 0); // Rejected: cmd.exe is the parent, which is not paired
    puts("agent_peer_windows: ok");
}
