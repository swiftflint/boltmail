#include "network.h"
#include <assert.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
typedef int Channel;
#include "agent_peer.h"
#include "model_process.h"

atomic_uint bm_classifier_pid;

bool bm_append(struct Job *j, const void *bytes, size_t n) {
    j->length += n;
    return true;
}
void bm_discard(struct Job *j) { j->length = 0; }

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "setup")) {
        struct Job j = { .url = argv[2], .method = argv[3], .token = "", .etag = "",
            .body = "abcdefghijklmnopqrstuv", .body_len = 22 };
        if (!strcmp(j.url, "pi")) {
            assert(client_setup_allowed(&j) == !strcmp(j.method, "REMOVE"));
            j.body = "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFG";
            j.body_len = strlen(j.body);
        }
        assert(client_setup_allowed(&j));
        assert(client_setup(&j) == 200 && j.length > 0);
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "retitled")) {
        assert(!launched_by(getpid(), argv[2], false));
        assert(launched_by(getpid(), argv[2], true));
        assert(!launched_by(getpid(), argv[3], true));
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "reject")) {
        assert(!launched_by(getpid(), argv[2], false));
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "verify")) {
        assert(launched_by(getpid(), argv[2], false));
        assert(!launched_by(getpid(), argv[3], false));
        atomic_store(&bm_classifier_pid, getppid());
        assert(!launched_by(getpid(), argv[2], false));
        return 0;
    }
    assert(argc == 3);
    assert(codex_server(argv[1], "/opt/homebrew/bin/codex"));
    assert(!codex_server(argv[1], "/opt/homebrew/bin/claude"));
    assert(!codex_server(argv[2], "/opt/homebrew/bin/codex"));
    assert(!launched_by(getpid(), "/unregistered", false));
}
