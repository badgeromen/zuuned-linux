/* Late answers must not shift the conversation: a response or data container
 * of an earlier transaction that arrives after its read gave up is skipped
 * (bounded), so every later transaction still reads its own answer. Slow
 * operations (CleanDataStore 0x9108, GetZMDB 0x9217) get a longer bounded
 * first-reply wait; every other operation keeps its exact reads.
 * Real ptp.c (plus mtp.c, upload.c and usb_recovery.c for the upload case)
 * over a scripted bulk pipe with virtual time. No USB. */
#include "../src/zune_internal.h"
#include <assert.h>
#include <fcntl.h>
#include <stdarg.h>
#include <time.h>

static int checks, failures;
static char last_error[1024];

static void check(int ok, const char *name) {
    ++checks;
    if (!ok) ++failures;
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
}

void zune_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, ap);
    va_end(ap);
}
void zune_clear_error(void) { last_error[0] = 0; }
const char *zune_get_error(void) { return last_error[0] ? last_error : NULL; }
const char *zune_autopsy_name(uint16_t code) { (void)code; return "code"; }
int zune_is_aborted(ZuneDevice *dev) { return ZUNE_FLAG_GET(dev->cancel_requested); }

/* ---- Virtual time ---- */
static long long vnow;                 /* ms */
int usleep(useconds_t usec) { vnow += usec / 1000; return 0; }
int __real_clock_gettime(clockid_t id, struct timespec *ts);
int __wrap_clock_gettime(clockid_t id, struct timespec *ts) {
    if (id != CLOCK_MONOTONIC) return __real_clock_gettime(id, ts);
    ts->tv_sec = (time_t)(vnow / 1000);
    ts->tv_nsec = (long)(vnow % 1000) * 1000000L;
    return 0;
}

/* ---- Scripted bulk IN pipe: each transfer arrives at a virtual time ---- */
#define MAXQ 64
static struct { uint8_t *data; uint32_t len, sent; long long at; } q[MAXQ];
static int qn, qi, reads, hard_error;
static uint32_t read_timeouts[64], read_sizes[64];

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

static void response(uint32_t tid, uint16_t code, long long at, int nparams, const uint32_t *params) {
    uint8_t r[32];
    put32(r, 12u + 4u * (uint32_t)nparams); put16(r + 4, 3); put16(r + 6, code); put32(r + 8, tid);
    for (int i = 0; i < nparams; i++) put32(r + 12 + 4 * i, params[i]);
    enqueue(r, 12u + 4u * (uint32_t)nparams, at);
}
static uint8_t pattern(uint32_t tid, uint32_t i) { return (uint8_t)(i * 31u + tid * 7u + 1u); }
/* A DATA container: split = header as its own transfer; zlp = a zero-length
 * packet after a payload ending on a 512-byte boundary. */
static void data(uint32_t tid, uint16_t opcode, uint32_t len, int split, long long at) {
    uint8_t *c = malloc(12 + len);
    assert(c);
    put32(c, 12 + len); put16(c + 4, 2); put16(c + 6, opcode); put32(c + 8, tid);
    for (uint32_t i = 0; i < len; i++) c[12 + i] = pattern(tid, i);
    if (split) { enqueue(c, 12, at); if (len) enqueue(c + 12, len, at); }
    else enqueue(c, 12 + len, at);
    if (len && len % 512 == 0) enqueue(NULL, 0, at);
    free(c);
}

static int fake_read(zune_usb_handle_t *h, uint8_t ep, uint8_t *p, uint32_t max,
                     uint32_t *actual, uint32_t timeout) {
    (void)h; (void)ep;
    if (reads < 64) { read_timeouts[reads] = timeout; read_sizes[reads] = max; }
    reads++;
    *actual = 0;
    if (hard_error) return -1;                         /* fails at once */
    if (qi >= qn || q[qi].at > vnow + timeout) {       /* nothing in time */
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

/* Commands seen on bulk OUT: opcode and transaction ID. */
static uint16_t cmd_op[32];
static uint32_t cmd_tid[32], cmd_p1[32];
static int cmds;
static int fake_write(zune_usb_handle_t *h, uint8_t ep, const uint8_t *p, uint32_t n,
                      uint32_t *actual, uint32_t timeout) {
    (void)h; (void)ep; (void)timeout;
    *actual = n;
    if (n >= 12 && n <= 32 && zune_le32(p) == n && zune_le16(p + 4) == 1 && cmds < 32) {
        cmd_op[cmds] = zune_le16(p + 6);
        cmd_tid[cmds] = zune_le32(p + 8);
        cmd_p1[cmds] = n >= 16 ? zune_le32(p + 12) : 0;
        cmds++;
    }
    return 0;
}
static int fake_halt(zune_usb_handle_t *h, uint8_t ep) { (void)h; (void)ep; return 0; }

static zune_usb_backend_t backend = { .bulk_read = fake_read, .bulk_write = fake_write,
                                      .clear_halt = fake_halt };
static zune_usb_handle_t usb = { .backend = &backend, .bulk_in_ep = 0x81, .bulk_out_ep = 0x02,
                                 .bulk_in_maxpacket = 512, .bulk_out_maxpacket = 512 };

/* A session whose next transaction is 41. */
static ptp_session_t session(void) {
    ptp_session_t s;
    ptp_session_init(&s, &usb);
    s.split_header_data = 1;
    s.transaction_id = 40;
    cmds = 0;
    return s;
}

static int nodata(ptp_session_t *s, uint16_t opcode, uint16_t *code) {
    uint32_t p = 7;
    return ptp_transaction(s, opcode, &p, 1, PTP_DP_NODATA, NULL, 0, NULL, NULL, code, NULL, NULL);
}

static int getdata(ptp_session_t *s, uint16_t opcode, uint8_t **out, uint32_t *len, uint16_t *code) {
    uint32_t p = 7;
    return ptp_transaction(s, opcode, &p, 1, PTP_DP_GETDATA, NULL, 0, out, len, code, NULL, NULL);
}

static int pattern_ok(const uint8_t *d, uint32_t len, uint32_t tid) {
    for (uint32_t i = 0; i < len; i++) if (d[i] != pattern(tid, i)) return 0;
    return 1;
}

static void ptp_cases(void) {
    ptp_session_t s;
    uint16_t code = 0;
    uint8_t *d = NULL;
    uint32_t len = 0;
    int rc;

    /* The ordinary exchange keeps its exact reads. */
    reset(); s = session();
    response(41, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == 0 && code == 0x2001 && reads == 1 && read_timeouts[0] == 10000 && !pending(),
          "a prompt answer is read once with the usual 10 s timeout");

    reset(); s = session();
    data(41, 0x1009, 1000, 1, 0);
    response(41, 0x2001, 0, 0, NULL);
    rc = getdata(&s, 0x1009, &d, &len, &code);
    check(rc == 0 && len == 1000 && d && pattern_ok(d, len, 41) && reads == 3 &&
          read_timeouts[0] == 10000 && read_sizes[0] == 1048576 && !pending(),
          "a prompt data phase is read as before (1 MiB first read, 10 s)");
    free(d); d = NULL;

    reset(); s = session();
    uint8_t out[600] = {0};
    response(41, 0x2001, 0, 0, NULL);
    rc = ptp_transaction(&s, 0x100D, NULL, 0, PTP_DP_SENDDATA, out, sizeof(out), NULL, NULL, &code, NULL, NULL);
    check(rc == 0 && reads == 1 && read_timeouts[0] == 60000,
          "the answer after a data send is one read with the 60 s data timeout");

    /* Transaction 41 gets no answer in time; 41's late OK must not become
     * 42's answer. */
    reset(); s = session();
    response(41, 0x2001, 15000, 0, NULL);
    response(42, 0x2009, 16000, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == PTP_ERROR_IO && s.last_response == PTP_ERROR_IO,
          "a transaction whose answer is late fails as a transport error");
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == 0x2009 && s.last_response == 0x2009 && !pending(),
          "the next transaction skips the late answer and returns its own code");

    /* A late response ahead of the next transaction's data. */
    reset(); s = session();
    response(41, 0x2001, 15000, 0, NULL);
    data(42, 0x9805, 300, 1, 15000);
    response(42, 0x2001, 15000, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    rc = getdata(&s, 0x9805, &d, &len, &code);
    check(rc == 0 && code == 0x2001 && len == 300 && d && pattern_ok(d, len, 42) && !pending(),
          "a late response before the next data phase is skipped; the data is the next transaction's");
    free(d); d = NULL;

    /* A late DATA container (split, 512-byte multiple, ZLP) and its response
     * ahead of the next transaction's response. */
    reset(); s = session();
    data(41, 0x1009, 4096, 1, 12000);
    response(41, 0x2001, 12000, 0, NULL);
    response(42, 0x2001, 12000, 0, NULL);
    rc = getdata(&s, 0x1009, &d, &len, &code);
    check(rc == -1 && !d, "a data phase whose header is late fails");
    rc = nodata(&s, 0x100B, &code);
    check(rc == 0 && code == 0x2001 && !pending(),
          "a late data container (with its ZLP and response) is skipped before the next response");

    /* The same in combined framing, longer than one packet. */
    reset(); s = session();
    data(41, 0x1009, 3000, 0, 0);
    response(41, 0x2001, 0, 0, NULL);
    response(42, 0x2005, 0, 0, NULL);
    s.transaction_id = 41;
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == 0x2005 && !pending(),
          "a late combined data container is read to its end and skipped");

    /* A late DATA container ahead of the next transaction's own data. */
    reset(); s = session();
    s.transaction_id = 41;
    data(41, 0x1009, 70000, 1, 0);
    response(41, 0x2001, 0, 0, NULL);
    data(42, 0x1009, 2000, 1, 0);
    response(42, 0x2001, 0, 0, NULL);
    rc = getdata(&s, 0x1009, &d, &len, &code);
    check(rc == 0 && len == 2000 && d && pattern_ok(d, len, 42) && !pending(),
          "a late data container in the next data phase is skipped; the payload returned is its own");
    free(d); d = NULL;

    /* The skipping is bounded. */
    reset(); s = session();
    for (uint32_t t = 1; t <= 16; t++) response(t, 0x2001, 0, 0, NULL);
    response(41, 0x2002, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == 0x2002 && !pending(), "16 late answers are skipped");

    reset(); s = session();
    for (uint32_t t = 1; t <= 17; t++) response(t, 0x2001, 0, 0, NULL);
    response(41, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == PTP_ERROR_IO && s.last_response == PTP_ERROR_IO && reads == 17,
          "the 17th late answer fails the transaction as a transport error");

    reset(); s = session();
    for (int z = 0; z < 17; z++) enqueue(NULL, 0, 0);
    response(41, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == PTP_ERROR_IO, "zero-length packets are skipped at most 16 times");

    reset(); s = session();
    enqueue(NULL, 0, 0); enqueue(NULL, 0, 0);
    response(41, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == 0 && !pending(), "a few zero-length packets before a response are skipped");

    /* A foreign container that is no plausible answer is never taken. */
    reset(); s = session();
    response(9, 0x1234, 0, 0, NULL);
    response(41, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && code == PTP_ERROR_IO, "a foreign container with an impossible code fails the read");

    /* Only our own recent IDs are late answers: a model that answers with 0
     * or an ID never sent keeps working, as before (Zune 80/120 unchecked). */
    reset(); s = session();
    response(0, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == 0 && code == 0x2001 && !pending(), "an answer with transaction ID 0 is taken as this one's");

    reset(); s = session();
    response(500, 0x2001, 0, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == 0 && code == 0x2001 && !pending(), "an answer with an ID never sent is taken as this one's");

    /* Optional polling keeps its exact framing: a stale answer fails it. */
    reset(); s = session();
    response(40, 0x2001, 0, 0, NULL);
    rc = ptp_transaction(&s, 0x922D, NULL, 0, PTP_DP_GETDATA_OPTIONAL, NULL, 0, &d, &len, &code, NULL, NULL);
    check(rc == -1 && !d, "optional polling still refuses another transaction's answer");

    /* Sessions. */
    reset(); s = session();
    response(57, 0x2001, 0, 0, NULL);
    response(0, 0x2001, 0, 0, NULL);
    check(ptp_open_session(&s) == 0 && !pending(),
          "OpenSession skips an answer left from an earlier session");

    reset(); s = session();
    s.transaction_id = 90;
    response(0, 0x2001, 0, 0, NULL);
    check(ptp_close_session(&s) == 0 && !pending(), "CloseSession accepts an answer with transaction ID 0");

    /* Slow operations. */
    reset(); s = session();
    response(41, 0x2001, 45000, 0, NULL);
    rc = nodata(&s, 0x9108, &code);
    check(rc == 0 && code == 0x2001 && reads == 5 && read_timeouts[0] == 10000 && read_timeouts[4] == 10000,
          "CleanDataStore answered after 45 s succeeds, waiting in 10 s reads");

    reset(); s = session();
    response(41, 0x2001, 45000, 0, NULL);
    rc = nodata(&s, 0x100B, &code);
    check(rc == -1 && reads == 1 && vnow == 10000, "any other operation still gives up after 10 s");

    reset(); s = session();
    rc = nodata(&s, 0x9108, &code);
    check(rc == -1 && code == PTP_ERROR_IO && vnow == 120000, "CleanDataStore with no answer gives up after 120 s");

    reset(); s = session();
    hard_error = 1;
    rc = nodata(&s, 0x9108, &code);
    check(rc == -1 && reads == 1 && vnow == 0, "a transport error ends the long wait at once");

    reset(); s = session();
    data(41, 0x9217, 5000, 1, 30000);
    response(41, 0x2001, 30000, 0, NULL);
    rc = getdata(&s, 0x9217, &d, &len, &code);
    check(rc == 0 && len == 5000 && d && pattern_ok(d, len, 41) && !pending(),
          "a GetZMDB whose data starts after 30 s is read in full");
    free(d); d = NULL;

    reset(); s = session();
    data(41, 0x1009, 5000, 1, 30000);
    response(41, 0x2001, 30000, 0, NULL);
    rc = getdata(&s, 0x1009, &d, &len, &code);
    check(rc == -1 && !d && vnow == 10000, "other data phases still give up after 10 s");
    reset();
}

/* ---- The upload engine over the same pipe ---- */
static void upload_case(void) {
    static ZuneDevice dev;
    char path[] = "/tmp/libzune-ptp-stale.XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    uint8_t content[1000];
    memset(content, 0xAB, sizeof(content));
    assert(write(fd, content, sizeof(content)) == (ssize_t)sizeof(content));
    close(fd);

    reset();
    memset(&dev, 0, sizeof(dev));
    ptp_session_init(&dev.ptp, &usb);
    dev.ptp.split_header_data = 1;
    dev.storage_id = 1;
    cmds = 0;

    /* SendObjectInfo 1 answers; SendObject 2 answers only after its 60 s
     * wait; DeleteObject 3 answers right after that late OK; the retry's
     * SendObjectInfo 4 and SendObject 5 answer at once. */
    uint32_t created1[3] = { 1, 0, 0x42 }, created2[3] = { 1, 0, 0x43 };
    response(1, 0x2001, 0, 3, created1);
    response(2, 0x2001, 70000, 0, NULL);
    response(3, 0x2001, 70000, 0, NULL);
    response(4, 0x2001, 70000, 3, created2);
    response(5, 0x2001, 70000, 0, NULL);

    mtp_object_info_t info;
    memset(&info, 0, sizeof(info));
    info.storage_id = 1; info.object_format = MTP_OFC_MP3;
    info.object_compressed_size = sizeof(content); info.filename = "late.mp3";
    zune_upload_t up = { .kind = "track", .path = path, .size = sizeof(content), .info = &info };
    uint32_t handle = 0;
    int status = zune_smuggle_core(&dev, &up, &handle);
    unlink(path);

    check(cmds == 5 && cmd_op[2] == PTP_OC_DeleteObject && cmd_p1[2] == 0x42 &&
          cmd_tid[4] == 5, "upload: the unanswered send's object is deleted, then sent again");
    check(status == ZUNE_UPLOAD_SENT && handle == 0x43 && dev.ptp.last_response == PTP_RC_OK && !pending(),
          "upload: the late OK is skipped, so the retry reads its own handle and is sent");
    reset();
}

int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    ptp_cases();
    upload_case();
    printf("PTP late answers: %d checks, %d failures; no USB\n", checks, failures);
    return failures ? 1 : 0;
}
