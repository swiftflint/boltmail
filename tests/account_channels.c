// Hold a foreground request inside curl while the background mailbox refreshes.
// Keep the real worker, handle setup, cancellation and collection. No sockets.
#include "../native/network.c"
#include "../native/https.c"
#include <assert.h>

static atomic_bool blocked;
static CURL *foreground, *background;

static CURLcode intercept(CURL *handle) {
    if (atomic_load(&blocked)) {
        assert(handle != foreground && "background request reused an in-flight foreground handle");
        if (background) assert(handle == background);
        background = handle;
    } else {
        if (foreground) assert(handle == foreground);
        foreground = handle;
        atomic_store(&blocked, true);
        while (atomic_load(&blocked)) usleep(1000);
    }
    return CURLE_COULDNT_CONNECT;
}

#define STR(s) (Bytes)(s), sizeof(s) - 1
#define MAIL STR("GET"), STR("https://gmail.googleapis.com/gmail/v1/users/me/profile"), STR(""), STR("fixture")
#define REFRESH STR("POST"), STR("https://oauth2.googleapis.com/token"), STR("fixture"), STR("")

// Pretend three accounts are writing at once. Let the middle account
// finish first, reuse its lane and cancel just one of the original jobs.
static CURL *seen[4];
static atomic_uint started, released;

static CURLcode overlap(CURL *handle) {
    unsigned i = atomic_fetch_add(&started, 1);
    assert(i < 4);
    seen[i] = handle;
    while (!(atomic_load(&released) & (1u << i))) usleep(1000);
    return CURLE_COULDNT_CONNECT;
}

static void finish_lane(int lane, unsigned n, int expected) {
    assert(bm_mail_lane(lane));
    atomic_fetch_or(&released, 1u << n);
    while (!bm_status()) usleep(1000);
    assert(bm_status() == expected);
    bm_collect(NULL, 0);
}

static void switching_while_writing(void) {
    api.perform = overlap;
    for (unsigned i = 0; i < 3; ++i) {
        assert(bm_mail_lane(i));
        assert(bm_submit(TOKEN_FORM, REFRESH, STR("")));
        while (atomic_load(&started) == i) usleep(1000);
    }
    assert(!bm_mail_lane(-1) && !bm_mail_lane(5));
    assert(!bm_status());
    finish_lane(1, 1, -1);
    assert(bm_submit(GOOGLE, MAIL, STR("")));
    while (atomic_load(&started) != 4) usleep(1000);
    assert(bm_mail_lane(2));
    bm_cancel();
    finish_lane(0, 0, -1);
    finish_lane(2, 2, -2);
    finish_lane(1, 3, -1);
    assert(seen[0] == foreground && seen[1] == seen[3]);
    assert(seen[0] != seen[1] && seen[1] != seen[2] && seen[0] != seen[2]);
    for (unsigned i = 0; i < 3; ++i) assert(seen[i] != background);
}

// Block the two TLS handshakes at once. Cancelling an inactive range
// must leave the foreground worker, socket and reply channel alone.
static void concurrent_imap(void) {
    atomic_store(&started, 0);
    atomic_store(&released, 0);
    api.perform = overlap;
    for (int i = 0; i < 2; ++i) {
        bm_imap_background(i);
        assert(bm_submit(GMAIL_IMAP, STR("LIST"), STR("imaps://imap.gmail.com:993"),
                         STR(""), STR("dummy"), STR("1234567890123456789012345678901234567890123")));
        while (atomic_load(&started) == (unsigned)i) usleep(1000);
    }
    bm_imap_cancel();
    atomic_store(&released, 2);
    while (!bm_imap_status()) usleep(1000);
    assert(bm_imap_status() == -2);
    bm_imap_collect(NULL, 0);
    bm_imap_background(0);
    assert(!bm_imap_status());
    atomic_store(&released, 3);
    while (!bm_imap_status()) usleep(1000);
    assert(bm_imap_status() == -1);
    bm_imap_collect(NULL, 0);
    assert(seen[0] != seen[1]);
}

int main(void) {
    alarm(10);
    pthread_once(&curl_once, load_curl);
    assert(api.perform);
    api.perform = intercept;
    for (int i = 0; i < 4; ++i) {
        assert(i & 1 ? bm_submit(TOKEN_FORM, REFRESH, STR("")) : bm_submit(GOOGLE, MAIL, STR("")));
        while (!atomic_load(&blocked)) usleep(1000);
        assert(i & 1 ? bm_standby_submit(GOOGLE, MAIL) : bm_standby_submit(TOKEN_FORM, REFRESH));
        while (!bm_standby_status()) usleep(1000);
        assert(bm_standby_status() == -1 && !bm_status());
        bm_standby_collect(NULL, 0);
        bm_cancel();
        atomic_store(&blocked, false);
        while (!bm_status()) usleep(1000);
        assert(bm_status() == -2);
        bm_collect(NULL, 0);
    }
    assert(foreground && background);
    switching_while_writing();
    concurrent_imap();
}
