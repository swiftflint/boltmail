// Local IPC only. The worker moves bounded frames between one connected
// peer and the main thread. All permissions and tool logic live in Blood.
#include "network.h"

#define MAX_CALL 67584u
#define MAX_REPLY 262144u
#define WAIT_MS 12000
static bool started, stopping, taken;
static char *pending, *answer;
static size_t pending_size, answer_size;
static uint64_t serial, claimed;

#ifdef _WIN32
#include <sddl.h>
#include <aclapi.h>
#include <io.h>
#include <fcntl.h>
typedef HANDLE Channel;
static HANDLE quit, worker, listener;
static SRWLOCK mutex = SRWLOCK_INIT;
static CONDITION_VARIABLE ready = CONDITION_VARIABLE_INIT;
static void lock(void) { AcquireSRWLockExclusive(&mutex); }
static void unlock(void) { ReleaseSRWLockExclusive(&mutex); }
static void resume_worker(void) { WakeConditionVariable(&ready); }
static bool wait_for_app(void) {
    return SleepConditionVariableSRW(&ready, &mutex, WAIT_MS, 0) != FALSE;
}

// Restrict the pipe to this logon user. Check the owner before the relay
// supplies any application-level credentials to the server.
static bool pipe_name(wchar_t *name, wchar_t *access, PSID owner) {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    union { TOKEN_USER u; BYTE data[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } user;
    DWORD size = 0;
    BOOL ok = GetTokenInformation(token, TokenUser, &user, sizeof(user), &size);
    CloseHandle(token);
    LPWSTR sid = NULL;
    if (!ok || !CopySid(SECURITY_MAX_SID_SIZE, owner, user.u.User.Sid) ||
        !ConvertSidToStringSidW(owner, &sid)) return false;
    ok = swprintf(name, 256, L"\\\\.\\pipe\\Boltmail.MCP.%ls", sid) > 0;
    if (access) ok = ok && swprintf(access, 256, L"O:%lsD:P(A;;GA;;;%ls)", sid, sid) > 0;
    LocalFree(sid);
    return ok;
}

static bool wait_io(HANDLE pipe, OVERLAPPED *op, DWORD *size, bool server, DWORD timeout) {
    HANDLE events[] = { op->hEvent, quit };
    if (WaitForMultipleObjects(server ? 2 : 1, events, FALSE, timeout) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, op);
        GetOverlappedResult(pipe, op, size, TRUE);
        return false;
    }
    return GetOverlappedResult(pipe, op, size, TRUE) != 0;
}

static bool transfer(Channel pipe, void *buf, size_t n, bool writing, bool server) {
    OVERLAPPED op = {0};
    op.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!op.hEvent) return false;
    while (n && (!server || WaitForSingleObject(quit, 0) == WAIT_TIMEOUT)) {
        ResetEvent(op.hEvent);
        DWORD done = 0;
        BOOL ok = writing ? WriteFile(pipe, buf, (DWORD)n, &done, &op)
                          : ReadFile(pipe, buf, (DWORD)n, &done, &op);
        if (!ok && (GetLastError() != ERROR_IO_PENDING || !wait_io(pipe, &op, &done, server, WAIT_MS))) break;
        if (!done || done > n) break;
        n -= done;
        buf = (char *)buf + done;
    }
    CloseHandle(op.hEvent);
    return n == 0;
}

static Channel connect_local(void) {
    wchar_t name[256];
    BYTE owner[SECURITY_MAX_SID_SIZE];
    if (!pipe_name(name, NULL, owner)) return INVALID_HANDLE_VALUE;
    HANDLE c = CreateFileW(name, GENERIC_READ | GENERIC_WRITE | READ_CONTROL, 0, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (c == INVALID_HANDLE_VALUE) return c;
    PSECURITY_DESCRIPTOR sd = NULL;
    PSID sid = NULL;
    bool ok = GetSecurityInfo(c, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &sid,
                              NULL, NULL, NULL, &sd) == ERROR_SUCCESS && EqualSid(sid, owner);
    if (sd) LocalFree(sd);
    if (!ok) { CloseHandle(c); return INVALID_HANDLE_VALUE; }
    return c;
}
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
typedef int Channel;
static int listener = -1, stop_fd[2] = {-1, -1}, file_lock = -1;
static struct sockaddr_un endpoint;
static pthread_t worker;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&mutex); }
static void unlock(void) { pthread_mutex_unlock(&mutex); }
static void resume_worker(void) { pthread_cond_signal(&ready); }
static bool wait_for_app(void) {
    struct timespec limit;
    clock_gettime(CLOCK_REALTIME, &limit);
    limit.tv_sec += WAIT_MS / 1000;
    return pthread_cond_timedwait(&ready, &mutex, &limit) == 0;
}

extern bool bm_agent_path(bool lock, char *out, size_t cap);
static bool address(struct sockaddr_un *a) {
    memset(a, 0, sizeof(*a));
    a->sun_family = AF_UNIX;
#ifdef __APPLE__
    a->sun_len = sizeof(*a);
#endif
    return bm_agent_path(false, a->sun_path, sizeof(a->sun_path));
}

static bool local_peer(int c) {
    if (fcntl(c, F_SETFD, FD_CLOEXEC) < 0 || fcntl(c, F_SETFL, O_NONBLOCK) < 0) return false;
#ifdef __APPLE__
    int value = 1;
    uid_t uid;
    gid_t gid;
    return !setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &value, sizeof(value)) &&
           !getpeereid(c, &uid, &gid) && uid == geteuid();
#else
    struct ucred info;
    socklen_t len = sizeof(info);
    return getsockopt(c, SOL_SOCKET, SO_PEERCRED, &info, &len) == 0 && info.uid == geteuid();
#endif
}

static bool available(int fd, short events, bool server, int ms) {
    struct pollfd fds[] = {{fd, events, 0}, {server ? stop_fd[0] : -1, POLLIN, 0}};
    int result;
    do { result = poll(fds, 2, ms); } while (result < 0 && errno == EINTR);
    return result > 0 && !fds[1].revents && (fds[0].revents & events);
}

static bool transfer(Channel c, void *buf, size_t n, bool writing, bool server) {
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    int ms = server ? 3000 : WAIT_MS + 1000;
    while (n) {
        if (!available(c, writing ? POLLOUT : POLLIN, server, ms)) return false;
        ssize_t done = writing ? send(c, buf, n, flags) : recv(c, buf, n, 0);
        if (done < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (done <= 0) return false;
        n -= (size_t)done;
        buf = (char *)buf + done;
    }
    return true;
}

static Channel connect_local(void) {
    struct sockaddr_un a;
    if (!address(&a)) return -1;
    int c = socket(AF_UNIX, SOCK_STREAM, 0);
    if (c < 0) return -1;
    if (fcntl(c, F_SETFL, O_NONBLOCK) || connect(c, (struct sockaddr *)&a, sizeof(a)) || !local_peer(c)) {
        close(c);
        return -1;
    }
    return c;
}
#endif

#include "agent_peer.h"
static uint32_t peer;

int32_t bm_agent_origin(SLICE(client), int32_t pi_grant) {
    if (!started || !client_len || client_len >= APP_PATH || memchr(client, 0, client_len)) return 0;
    AppPath file;
    memcpy(file, client, client_len);
    file[client_len] = 0;
    lock();
    uint32_t pid = taken && !stopping && pending && claimed == serial ? peer : 0;
    unlock();
    return pid && launched_by(pid, file, pi_grant == 1);
}

static void destroy(char *s, size_t n) {
    if (s) { wipe(s, n); free(s); }
}

static void serve(Channel c) {
    uint32_t n = 0;
    if (!transfer(c, &n, sizeof(n), false, true) || !n || n > MAX_CALL) return;
    char *buf = malloc(n);
    if (!buf || !transfer(c, buf, n, false, true)) { destroy(buf, n); return; }
    lock();
    if (stopping) { unlock(); destroy(buf, n); return; }
    serial++;
    peer = peer_process(c);
    pending = buf;
    pending_size = n;
    taken = false;
    bm_signal_window();
    while (!stopping && !answer && wait_for_app()) {}
    char *result = answer;
    uint32_t len = (uint32_t)answer_size;
    bool send_result = !stopping && result && len;
    answer = pending = NULL;
    answer_size = pending_size = 0;
    unlock();
    destroy(buf, n);
    if (send_result && transfer(c, &len, sizeof(len), true, true) && transfer(c, result, len, true, true)) {
        unsigned char ack;
        (void)transfer(c, &ack, 1, false, true);
    }
    destroy(result, len);
}

size_t bm_agent_size(void) {
    if (!started) return 0;
    lock();
    size_t n = !stopping && !taken && pending ? pending_size : 0;
    unlock();
    return n;
}

size_t bm_agent_take(BUFFER(out)) {
    if (!started) return 0;
    lock();
    size_t n = 0;
    if (!stopping && !taken && pending && pending_size <= out_len) {
        n = copy_out(out, out_len, pending, pending_size);
        taken = true;
        claimed = serial;
    }
    unlock();
    return n;
}

void bm_agent_answer(SLICE(text)) {
    lock();
    if (pending && taken && !answer && serial == claimed) {
        answer_size = text_len > MAX_REPLY ? 0 : text_len;
        answer = copy_bytes(text, answer_size);
        resume_worker();
    }
    unlock();
}

size_t bm_agent_call(SLICE(input), BUFFER(output)) {
    if (!input_len || input_len > MAX_CALL) return 0;
    Channel c = connect_local();
#ifdef _WIN32
    if (c == INVALID_HANDLE_VALUE) return 0;
#else
    if (c < 0) return 0;
#endif
    uint32_t n = (uint32_t)input_len, len = 0;
    bool ok = transfer(c, &n, sizeof(n), true, false) && transfer(c, (void *)input, n, true, false) &&
              transfer(c, &len, sizeof(len), false, false) && len && len <= output_len &&
              transfer(c, output, len, false, false);
    unsigned char ack = 1;
    if (ok) (void)transfer(c, &ack, 1, true, false);
#ifdef _WIN32
    CloseHandle(c);
#else
    close(c);
#endif
    return ok ? len : 0;
}

#ifdef _WIN32
static DWORD WINAPI run_server(void *unused) {
    (void)unused;
    while (WaitForSingleObject(quit, 0) == WAIT_TIMEOUT) {
        OVERLAPPED op = {0};
        op.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!op.hEvent) break;
        BOOL ok = ConnectNamedPipe(listener, &op);
        if (!ok) {
            DWORD error = GetLastError(), n = 0;
            ok = error == ERROR_PIPE_CONNECTED ||
                 (error == ERROR_IO_PENDING && wait_io(listener, &op, &n, true, INFINITE));
        }
        CloseHandle(op.hEvent);
        if (ok) serve(listener);
        DisconnectNamedPipe(listener);
    }
    return 0;
}

static bool start_server(void) {
    wchar_t name[256], acl[256];
    BYTE owner[SECURITY_MAX_SID_SIZE];
    PSECURITY_DESCRIPTOR desc;
    if (!pipe_name(name, acl, owner) ||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(acl, SDDL_REVISION_1, &desc, NULL)) return false;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), desc, FALSE};
    listener = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 8192, 8192, 0, &sa);
    LocalFree(desc);
    if (listener == INVALID_HANDLE_VALUE) return false;
    quit = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (quit && (worker = CreateThread(NULL, 0, run_server, NULL, 0, NULL))) return true;
    if (quit) CloseHandle(quit);
    CloseHandle(listener);
    return false;
}

static void stop_server(void) {
    SetEvent(quit);
    WaitForSingleObject(worker, INFINITE);
    CloseHandle(worker);
    CloseHandle(listener);
    CloseHandle(quit);
}
#else
static void *run_server(void *unused) {
    (void)unused;
    while (available(listener, POLLIN, true, -1)) {
        int c = accept(listener, NULL, NULL);
        if (c < 0) { if (errno == EINTR || errno == EAGAIN) continue; break; }
        if (local_peer(c)) serve(c);
        close(c);
    }
    return NULL;
}

static void close_server(void) {
    if (listener >= 0) close(listener);
    if (stop_fd[0] >= 0) close(stop_fd[0]);
    if (stop_fd[1] >= 0) close(stop_fd[1]);
    if (file_lock >= 0) { unlink(endpoint.sun_path); close(file_lock); }
    listener = file_lock = stop_fd[0] = stop_fd[1] = -1;
}

static bool start_server(void) {
    char path[2048];
    if (!address(&endpoint) || !bm_agent_path(true, path, sizeof(path))) return false;
    file_lock = open(path, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (file_lock < 0) return false;
    if (flock(file_lock, LOCK_EX | LOCK_NB)) { close(file_lock); file_lock = -1; return false; }
    unlink(endpoint.sun_path);
    listener = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listener < 0 || fcntl(listener, F_SETFD, FD_CLOEXEC) || fcntl(listener, F_SETFL, O_NONBLOCK) ||
        bind(listener, (struct sockaddr *)&endpoint, sizeof(endpoint)) || chmod(endpoint.sun_path, 0600) ||
        listen(listener, 4) || pipe(stop_fd) || fcntl(stop_fd[0], F_SETFD, FD_CLOEXEC) ||
        fcntl(stop_fd[1], F_SETFD, FD_CLOEXEC) || pthread_create(&worker, NULL, run_server, NULL)) {
        close_server();
        return false;
    }
    return true;
}

static void stop_server(void) {
    char byte = 0;
    (void)write(stop_fd[1], &byte, 1);
    pthread_join(worker, NULL);
    close_server();
}
#endif

int32_t bm_agent_enable(int32_t enabled) {
    if (started == (enabled != 0)) return 1;
    if (enabled) {
        stopping = false;
        started = start_server();
        return started;
    }
    lock();
    stopping = true;
    resume_worker();
    unlock();
    stop_server();
    started = false;
    return 1;
}

// One UTF-8 JSON object per line. Consume an overlong line entirely so
// its suffix can never be interpreted as a second command.
int64_t bm_rpc_read(BUFFER(out)) {
#ifdef _WIN32
    static bool binary;
    if (!binary) {
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
        binary = true;
    }
#endif
    size_t n = 0;
    int c;
    bool oversized = false;
    while ((c = fgetc(stdin)) != EOF && c != '\n') {
        if (n < out_len) out[n++] = (uint8_t)c;
        else oversized = true;
    }
    if (c == EOF && n == 0) return -1;
    if (n && out[n-1] == '\r') n--;
    return oversized ? -2 : (int64_t)n;
}

int32_t bm_rpc_write(SLICE(input)) {
    return fwrite(input, 1, input_len, stdout) == input_len && fputc('\n', stdout) != EOF && !fflush(stdout);
}
