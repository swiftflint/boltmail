#pragma once
#include "bridge.h"
#include <stdatomic.h>

enum Transport { GOOGLE, TOKEN_FORM, GMAIL_BATCH, SHIPPO, UNSUBSCRIBE, LOOPBACK, MAIL_UPLOAD, MAIL_DOWNLOAD,
                 PUBSUB_PULL, PUBSUB_ACK, OPEN_RECEIPTS, GMAIL_IMAP, PROVIDER, PROVIDER_UPLOAD, PROVIDER_DOWNLOAD, PROVIDER_CONTACTS,
                 PHOTO_DIRECTORY = 16, PHOTO_PERSON, PHOTO_BRAND, MAIL_IMAGE, LOCAL_IMAGE,
                 STAGED_PREVIEW, BYTE_PREVIEW, MODEL_OPENAI, MODEL_ANTHROPIC, MODEL_LOCAL, MODEL_GEMINI, CLIENT_SETUP };

extern atomic_uint bm_classifier_pid;

// A channel retains its own connection pool between joined jobs.
struct HttpSession { void *easy; };

struct Job {
    struct HttpSession *http;
    int kind;
    char *method, *url, *body, *token, *etag;
    size_t body_len, wire_len;
    struct Upload *upload;
    struct Download *download;
    struct Response *head, *tail;
    struct ModelStream *stream;
    uint8_t *pixels;
    unsigned width, height, image_budget;
    size_t length;
    int64_t retry_after;
    bool background_imap;
    atomic_bool cancelled, inbox_hint;
#ifdef _WIN32
    void *idle_stop;
#else
    int stop_read, stop_write;
#endif
    atomic_int status;
};

bool bm_prepare_download(struct Job *j);
bool bm_download_chunk(struct Job *j, const uint8_t *bytes, size_t count);
int bm_finish_download(struct Job *j, int status);
bool bm_append(struct Job *j, const void *bytes, size_t n);
size_t bm_drain(struct Job *j, BUFFER(out));
void bm_discard(struct Job *j);
bool bm_public_v4(uint32_t ip);
const char *bm_content_type(int kind);
int bm_perform(struct Job *j);
void bm_set_waker(void (*wake)(void));
void bm_cancel(void);
void bm_signal_window(void);
