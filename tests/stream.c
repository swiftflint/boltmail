// Exercise the exact encrypted-file reader without opening a network socket.
#include "attachments.h"
#include "network.h"
#include "photo.h"
#include "model_pipe.h"

int run_model_fixture(char *path, char *input, int timeout, BUFFER(out)) {
    char *args[] = {path, NULL};
    struct Job j = {.kind = MODEL_LOCAL, .body = input, .body_len = strlen(input)};
    int status = pipe_command(&j, args, timeout);
    int n = status == 200 ? (int)bm_drain(&j, out, out_len) : status;
    bm_discard(&j);
    return n;
}

uint64_t finish_fixture_image(BUFFER(out)) {
    unsigned w = 0, h = 0;
    uint8_t *pixels = bm_take_picture(&w, &h);
    if (!pixels) return 0;
    if (out_len >= 4) memcpy(out, pixels + 4*((h/2)*w + w/2), 4);
    bm_free_image(pixels, w, h);
    return ((uint64_t)w << 32) | h;
}

uint64_t finish_fixture_preview(void) {
    unsigned w = 0, h = 0;
    uint8_t *pixels = bm_take_preview(&w, &h);
    if (!pixels) return 0;
    bm_free_image(pixels, w, h);
    return ((uint64_t)w << 32) | h;
}

int64_t read_fixture(SLICE(body), size_t step, BUFFER(output)) {
    if (!step || !output_len) return -1;
    struct Job j = {.body=(char *)body, .body_len=body_len};
    int64_t result = -1;
    if (!bm_prepare_upload(&j) || j.wire_len >= output_len) goto done;
    size_t written = 0;
    while (written < output_len) {
        size_t left = output_len - written;
        size_t count = bm_upload_read(&j, output + written, left < step ? left : step);
        if (count > left || count > step) goto done;
        if (!count) {
            if (written == j.wire_len) result = (int64_t)written;
            break;
        }
        written += count;
    }
done:
    bm_finish_upload(&j);
    return result;
}

int save_fixture(SLICE(path), SLICE(body), size_t step, int status, int cancelled) {
    if (!step) return -1;
    struct Job j = {.body=copy_bytes(path, path_len), .body_len=path_len, .kind=MAIL_DOWNLOAD};
    if (!j.body || !bm_prepare_download(&j) || j.body_len || j.body[0]) status = -2;
    if (j.download && status != -2) {
        size_t i = 0;
        while (i < body_len) {
            size_t n = body_len - i;
            if (n > step) n = step;
            if (!bm_append(&j, body + i, n)) { status = -3; break; }
            i += n;
        }
    }
    if (cancelled) atomic_store(&j.cancelled, true);
    status = bm_finish_download(&j, status);
    free(j.body);
    return status;
}

int read_reply(SLICE(in), size_t send_step, size_t read_step, BUFFER(out)) {
    if (!send_step || !read_step || out_len < in_len) return 0;
    struct Job j = {.kind = GOOGLE};
    int ok = 0;
    for (size_t i = 0; i < in_len;) {
        size_t n = in_len - i;
        if (n > send_step) n = send_step;
        if (!bm_append(&j, in + i, n)) goto done;
        i += n;
    }
    if (j.length != in_len || bm_append(&j, in, 16 * 1024 * 1024 + 1)) goto done;
    for (size_t i = 0; i < in_len;) {
        size_t n = in_len - i;
        if (n > read_step) n = read_step;
        if (bm_drain(&j, out + i, n) != n) goto done;
        i += n;
        if (j.length != in_len - i) goto done;
    }
    ok = !j.head && !j.tail && !j.length && !bm_drain(&j, out, out_len);
done:
    bm_discard(&j);
    return ok;
}
