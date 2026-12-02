/* GetZMDB (0x9217) on a busy device: the header is awaited in slices for up
 * to 60 s while reads only run out of time; a transport error ends the wait
 * at once; whatever fails after the request went out drains the rest of the
 * answer, so the next PTP transaction does not read it as its own; answers
 * to earlier transactions still in the pipe are skipped (bounded). Real
 * zmdb_io.c over a scripted bulk pipe with virtual time. No USB. */
#include "zune_internal.h"
#include <assert.h>
#include <stdarg.h>
#include <time.h>

static char last_error[512];
void zune_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, ap);
    va_end(ap);
}
void zune_clear_error(void) { last_error[0] = 0; }

static int checks, failures;
static void check(int ok, const char *name) {
    ++checks;
    if (!ok) ++failures;
    printf("%s: %s%s%s\n", ok ? "PASS" : "FAIL", name, ok ? "" : " -- ", ok ? "" : last_error);
}

/* ---- Virtual time ---- */
static long long vnow;
int usleep(useconds_t usec) { vnow += usec / 1000; return 0; }
int __real_clock_gettime(clockid_t id, struct timespec *ts);
int __wrap_clock_gettime(clockid_t id, struct timespec *ts) {
    if (id != CLOCK_MONOTONIC) return __real_clock_gettime(id, ts);
    ts->tv_sec = (time_t)(vnow / 1000);
    ts->tv_nsec = (long)(vnow % 1000) * 1000000L;
    return 0;
}

/* ---- Scripted bulk IN pipe ---- */
#define MAXQ 48
static struct { uint8_t *data; uint32_t len, sent; long long at; } q[MAXQ];
static int qn, qi, reads, hard_error;
static uint32_t first_size, first_timeout;

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static void enqueue(const uint8_t *data, uint32_t len, long long at) {
    assert(qn < MAXQ);
    q[qn].data = malloc(len ? len : 1);
    assert(q[qn].data);
    if (len) memcpy(q[qn].data, data, len);
    q[qn].len = len; q[qn].sent = 0; q[qn].at = at;
    qn++;
}
static int pending(void) { return qn - qi; }
static void reset(void) {
    for (int i = 0; i < qn; i++) free(q[i].data);
    qn = qi = reads = hard_error = 0;
    vnow = 0;
    last_error[0] = 0;
}

static int fake_read(zune_usb_handle_t *h, uint8_t ep, uint8_t *p, uint32_t max,
                     uint32_t *actual, uint32_t timeout) {
    (void)h; (void)ep;
    if (reads++ == 0) { first_size = max; first_timeout = timeout; }
    *actual = 0;
    if (hard_error) return -1;
    if (qi >= qn || q[qi].at > vnow + timeout) {
        vnow += timeout;
        return -1;
    }
    if (q[qi].at > vnow) vnow = q[qi].at;
    uint32_t left = q[qi].len - q[qi].sent;
    uint32_t n = left < max ? left : max;
    if (n) memcpy(p, q[qi].data + q[qi].sent, n);
    q[qi].sent += n;
    *actual = n;
    if (q[qi].sent == q[qi].len) qi++;
    return 0;
}
static int requests;
static int fake_write(zune_usb_handle_t *h, uint8_t ep, const uint8_t *p, uint32_t n,
                      uint32_t *actual, uint32_t timeout) {
    (void)h; (void)ep; (void)timeout;
    assert(n == 16 && p[6] == 0x17 && p[7] == 0x92);
    requests++;
    *actual = n;
    return 0;
}
static const zune_usb_backend_t backend = { .bulk_read = fake_read, .bulk_write = fake_write };
static zune_usb_handle_t usb = { .backend = &backend, .bulk_in_ep = 0x81, .bulk_out_ep = 0x02 };

#define ZTID 0x001F9203u
static uint8_t byte_at(uint32_t i) { return (uint8_t)(i * 7 + 3); }

static void response(uint32_t tid, uint16_t code, long long at) {
    uint8_t r[12];
    put32(r, 12); put16(r + 4, 3); put16(r + 6, code); put32(r + 8, tid);
    enqueue(r, 12, at);
}
/* The device's GetZMDB answer: split header, payload, response. */
static void zmdb(uint32_t payload_len, long long header_at, long long rest_at, int with_response) {
    uint8_t h[12];
    put32(h, payload_len + 12); put16(h + 4, 2); put16(h + 6, 0x9217); put32(h + 8, ZTID);
    enqueue(h, 12, header_at);
    uint8_t *p = malloc(payload_len);
    assert(p);
    for (uint32_t i = 0; i < payload_len; i++) p[i] = byte_at(i);
    enqueue(p, payload_len, rest_at);
    free(p);
    if (with_response) response(ZTID, 0x2001, rest_at);
}
static int intact(const uint8_t *p, uint32_t len, uint32_t want) {
    if (!p || len != want) return 0;
    for (uint32_t i = 0; i < len; i++) if (p[i] != byte_at(i)) return 0;
    return 1;
}
static int run(uint8_t **payload, uint32_t *len) {
    *payload = NULL;
    *len = 0;
    return zune_zmdb_read_payload(&usb, payload, len);
}

int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    uint8_t *payload;
    uint32_t len;
    int rc;

    reset();
    zmdb(70000, 300, 300, 1);
    rc = run(&payload, &len);
    check(rc == 0 && intact(payload, len, 70000) && !pending() && first_size == 65536 &&
          first_timeout == 5000, "a prompt answer is read as before (64 KiB, 5 s first read)");
    free(payload);

    reset();
    zmdb(70000, 20000, 20000, 1);
    rc = run(&payload, &len);
    check(rc == 0 && intact(payload, len, 70000) && !pending(),
          "a header that comes after 20 s is waited for");
    free(payload);

    reset();
    zmdb(70000, 59000, 59000, 1);
    rc = run(&payload, &len);
    check(rc == 0 && intact(payload, len, 70000) && !pending(), "a header after 59 s still arrives in time");
    free(payload);

    reset();
    rc = run(&payload, &len);
    check(rc == -1 && !payload && strstr(last_error, "no answer") && vnow >= 60000 && vnow <= 63000,
          "no answer at all fails after about 60 s");

    reset();
    zmdb(70000, 70000, 70000, 1);
    rc = run(&payload, &len);
    check(rc == -1 && !payload && vnow <= 63000, "a header later than 60 s fails, the wait bounded");

    reset();
    hard_error = 1;
    rc = run(&payload, &len);
    check(rc == -1 && !payload && vnow < 1000 && strstr(last_error, "transport error"),
          "a transport error ends the wait at once");

    reset();
    {
        uint8_t h[12];
        put32(h, 0x7FFFFFFF); put16(h + 4, 2); put16(h + 6, 0x9217); put32(h + 8, ZTID);
        enqueue(h, 12, 300);
        uint8_t junk[3000] = {0};
        enqueue(junk, sizeof(junk), 300);
        enqueue(junk, sizeof(junk), 300);
        response(ZTID, 0x2001, 300);
    }
    rc = run(&payload, &len);
    check(rc == -1 && !payload && !pending(), "an invalid header fails and drains the answer to its response");

    reset();
    {
        uint8_t h[12];
        put32(h, 200000 + 12); put16(h + 4, 2); put16(h + 6, 0x9217); put32(h + 8, ZTID);
        enqueue(h, 12, 300);
        uint8_t part[65536];
        for (uint32_t i = 0; i < sizeof(part); i++) part[i] = byte_at(i);
        enqueue(part, sizeof(part), 300);
        enqueue(part, sizeof(part), 11000);            /* after the 10 s chunk wait */
        response(ZTID, 0x2001, 11000);
    }
    rc = run(&payload, &len);
    check(rc == -1 && !payload && strstr(last_error, "incomplete") && !pending(),
          "a payload that stalls fails and drains the late rest and response");

    reset();
    response(77, 0x2001, 0);
    zmdb(70000, 300, 300, 1);
    rc = run(&payload, &len);
    check(rc == 0 && intact(payload, len, 70000) && !pending(),
          "a late answer to an earlier transaction before the header is skipped");
    free(payload);

    reset();
    {
        uint8_t h[12];
        put32(h, 70000 + 12); put16(h + 4, 2); put16(h + 6, 0x1009); put32(h + 8, 77);
        enqueue(h, 12, 0);
        uint8_t *junk = calloc(1, 70000);
        assert(junk);
        enqueue(junk, 70000, 0);
        free(junk);
        response(77, 0x2001, 0);
    }
    enqueue(NULL, 0, 0);
    zmdb(70000, 300, 300, 1);
    rc = run(&payload, &len);
    check(rc == 0 && intact(payload, len, 70000) && !pending(),
          "an earlier transaction's late data (and a zero-length packet) before the header is skipped");
    free(payload);

    reset();
    for (uint32_t t = 1; t <= 17; t++) response(t, 0x2001, 0);
    zmdb(70000, 300, 300, 1);
    rc = run(&payload, &len);
    check(rc == -1 && !payload, "more than 16 stale answers before the header fail the read");

    reset();
    response(ZTID, 0x2019, 300);
    rc = run(&payload, &len);
    check(rc == -1 && !payload && strstr(last_error, "0x2019") && !pending() && vnow < 1000,
          "a device that refuses the request (busy) fails at once with its code");

    reset();
    printf("ZMDB patience: %d checks, %d failures; %d requests; no USB\n", checks, failures, requests);
    return failures ? 1 : 0;
}
