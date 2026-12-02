/* The per-connection artist index behind zune_forge_artist (2026-11-14).
 * Real album.c and mtp.c over an in-memory device that counts every PTP
 * transaction. No USB.
 *
 * Built with -DMEASURE_BEFORE against an older album.c it only runs the
 * counting scenarios and prints their transaction counts. */
#include "../src/zune_internal.h"
#include <stdarg.h>
#ifndef MEASURE_BEFORE
#include "../src/hd/hd_artist_index.h"
#endif

static int checks, failures;
static char last_error[512];
void zune_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, ap);
    va_end(ap);
}
void zune_clear_error(void) { last_error[0] = 0; }
const char *zune_get_error(void) { return last_error[0] ? last_error : NULL; }
const char *zune_autopsy_name(uint16_t code) { (void)code; return "fixture"; }

static void check(int ok, const char *name) {
    ++checks;
    if (!ok) ++failures;
    printf("%s: %s%s%s\n", ok ? "PASS" : "FAIL", name, ok ? "" : " -- ", ok ? "" : last_error);
}

/* ---- In-memory device ---- */

#define MAX_OBJECTS 2048
typedef struct { uint32_t handle; uint16_t format; uint8_t name[520]; uint32_t name_size; } Object;
static Object objects[MAX_OBJECTS];
static int object_count;
static uint32_t next_handle;
/* Transactions by kind. */
static unsigned lists, name_reads, prop_queries, creates, commits, deletes, others;
/* Faults. */
static int list_fails, list_repeats, create_unanswered, commit_fails;
static uint32_t name_fails_for, cancel_after_name_of;
static ZuneDevice *device_under_test;

static void reset_device(void) {
    object_count = 0;
    next_handle = 0x0b000100u;
    lists = name_reads = prop_queries = creates = commits = deletes = others = 0;
    list_fails = list_repeats = create_unanswered = commit_fails = 0;
    name_fails_for = cancel_after_name_of = 0;
}
static unsigned transactions(void) {
    return lists + name_reads + prop_queries + creates + commits + deletes + others;
}

/* Counted UTF-16 with its terminator, from UTF-8 (BMP only). */
static void wire_name(const char *text, uint8_t *out, uint32_t *size) {
    const unsigned char *p = (const unsigned char *)text;
    uint32_t units = 0, at = 1;
    while (*p) {
        uint32_t cp = *p++;
        if (cp >= 0xe0) { cp = (cp & 15) << 12; cp |= (*p++ & 63u) << 6; cp |= *p++ & 63u; }
        else if (cp >= 0xc0) { cp = (cp & 31) << 6; cp |= *p++ & 63u; }
        out[at++] = (uint8_t)cp;
        out[at++] = (uint8_t)(cp >> 8);
        units++;
    }
    out[at++] = 0;
    out[at++] = 0;
    out[0] = (uint8_t)(units + 1);
    *size = at;
}

static Object *find_object(uint32_t handle) {
    for (int i = 0; i < object_count; i++)
        if (objects[i].handle == handle) return &objects[i];
    return NULL;
}
static uint32_t add_raw(uint32_t handle, const uint8_t *name, uint32_t size) {
    Object *o = &objects[object_count++];
    memset(o, 0, sizeof(*o));
    o->handle = handle ? handle : next_handle++;
    o->format = MTP_OFC_AbstractArtist;
    memcpy(o->name, name, size);
    o->name_size = size;
    return o->handle;
}
static uint32_t add_artist(uint32_t handle, const char *name) {
    uint8_t w[520];
    uint32_t n = 0;
    wire_name(name, w, &n);
    return add_raw(handle, w, n);
}
static void rename_artist(uint32_t handle, const char *name) {
    Object *o = find_object(handle);
    wire_name(name, o->name, &o->name_size);
}

static uint8_t *reply_u32s(const uint32_t *v, uint32_t n, uint32_t *len) {
    uint8_t *d = malloc(4 + 4 * (size_t)n);
    d[0] = (uint8_t)n; d[1] = (uint8_t)(n >> 8); d[2] = (uint8_t)(n >> 16); d[3] = (uint8_t)(n >> 24);
    for (uint32_t i = 0; i < n; i++)
        for (int b = 0; b < 4; b++) d[4 + 4 * i + b] = (uint8_t)(v[i] >> (8 * b));
    *len = 4 + 4 * n;
    return d;
}

/* The Name of a SendObjectPropList dataset (strings only, as artists send). */
static int dataset_name(const uint8_t *d, uint64_t n, uint8_t *out, uint32_t *size) {
    if (n < 4) return -1;
    uint32_t count = d[0] | d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
    uint64_t at = 4;
    for (uint32_t i = 0; i < count; i++) {
        if (at + 9 > n) return -1;
        uint16_t prop = (uint16_t)(d[at + 4] | d[at + 5] << 8), type = (uint16_t)(d[at + 6] | d[at + 7] << 8);
        if (type != PTP_DTC_STR) return -1;
        uint64_t bytes = 1 + 2 * (uint64_t)d[at + 8];
        if (at + 8 + bytes > n) return -1;
        if (prop == MTP_OPC_Name) { memcpy(out, d + at + 8, bytes); *size = (uint32_t)bytes; }
        at += 8 + bytes;
    }
    return 0;
}

int ptp_transaction(ptp_session_t *s, uint16_t op, uint32_t *params, int nparams, uint16_t flags,
                    uint8_t *send, uint64_t send_len, uint8_t **recv, uint32_t *recv_len,
                    uint16_t *response, uint32_t *rparams, int *rcount) {
    (void)nparams; (void)flags;
    if (recv) *recv = NULL;
    if (recv_len) *recv_len = 0;
    uint16_t code = PTP_RC_OK;
    int result = 0;
    switch (op) {
    case MTP_OC_GetObjectPropsSupported: {
        static const uint16_t props[] = { MTP_OPC_ObjectFileName, MTP_OPC_Name };
        ++prop_queries;
        uint8_t *d = calloc(1, 8);
        d[0] = 2;
        for (int i = 0; i < 2; i++) { d[4 + 2 * i] = (uint8_t)props[i]; d[5 + 2 * i] = (uint8_t)(props[i] >> 8); }
        *recv = d;
        *recv_len = 8;
        break;
    }
    case PTP_OC_GetObjectHandles: {
        ++lists;
        if (list_fails) { code = 0x2002; break; }
        uint32_t ids[MAX_OBJECTS + 1], n = 0;
        for (int i = 0; i < object_count; i++)
            if (!params[1] || objects[i].format == params[1]) ids[n++] = objects[i].handle;
        if (list_repeats && n) ids[n++] = ids[0];
        *recv = reply_u32s(ids, n, recv_len);
        break;
    }
    case MTP_OC_GetObjectPropValue: {
        Object *o = find_object(params[0]);
        if (params[1] != MTP_OPC_Name) { ++others; code = 0x2005; break; }
        ++name_reads;
        if (!o) { code = 0x2009; break; }
        if (name_fails_for && params[0] == name_fails_for) { code = 0x2002; break; }
        if (o->name_size) {
            *recv = malloc(o->name_size);
            memcpy(*recv, o->name, o->name_size);
            *recv_len = o->name_size;
        }
        if (cancel_after_name_of && params[0] == cancel_after_name_of)
            ZUNE_FLAG_SET(device_under_test->cancel_requested, 1);
        break;
    }
    case MTP_OC_SendObjectPropList: {
        ++creates;
        uint8_t name[520];
        uint32_t size = 0;
        if (dataset_name(send, send_len, name, &size) || !size) { code = 0xA806; break; }
        uint32_t h = add_raw(0, name, size);
        if (create_unanswered) { code = PTP_ERROR_IO; break; }  /* made, answer lost */
        rparams[0] = params[0]; rparams[1] = params[1]; rparams[2] = h;
        *rcount = 3;
        break;
    }
    case PTP_OC_SendObject:
        ++commits;
        if (commit_fails) code = 0x2002;
        break;
    case PTP_OC_DeleteObject: {
        ++deletes;
        Object *o = find_object(params[0]);
        if (!o) { code = 0x2009; break; }
        *o = objects[--object_count];
        break;
    }
    default:
        ++others;
        code = PTP_RC_OperationNotSupported;
    }
    s->last_response = code;
    if (response) *response = code;
    if (code != PTP_RC_OK) result = -1;
    return result;
}

static void new_device(ZuneDevice *dev) {
#ifndef MEASURE_BEFORE
    zune_artist_index_invalidate(dev);   /* the previous connection's index */
#endif
    memset(dev, 0, sizeof(*dev));
    dev->storage_id = 0x00010001;
    device_under_test = dev;
}

/* ---- Counting scenarios (also run against an older album.c) ---- */

#define ARTISTS 500

/* A sync's album step with every album artist already on the device. */
static void existing_artists(ZuneDevice *dev, unsigned *found, unsigned *total, unsigned *names) {
    char name[64];
    new_device(dev);
    reset_device();
    /* Handles out of order, as a device lists them after deletions. */
    for (int i = 0; i < ARTISTS; i++) {
        snprintf(name, sizeof(name), "Artist %03d", i);
        add_artist(0x0b100000u + (uint32_t)((i * 7919) % 100003), name);
    }
    *found = 0;
    for (int i = 0; i < ARTISTS; i++) {
        snprintf(name, sizeof(name), "artist %03d ", i);
        uint32_t h = zune_forge_artist(dev, name);
        *found += h == 0x0b100000u + (uint32_t)((i * 7919) % 100003);
    }
    *total = transactions();
    *names = name_reads;
}

/* A first sync to an empty device: every album artist is created. */
static void new_artists(ZuneDevice *dev, unsigned *made, unsigned *total, unsigned *names) {
    char name[64];
    new_device(dev);
    reset_device();
    *made = 0;
    for (int i = 0; i < ARTISTS; i++) {
        snprintf(name, sizeof(name), "New Artist %03d", i);
        *made += zune_forge_artist(dev, name) != 0;
    }
    *total = transactions();
    *names = name_reads;
}

#ifdef MEASURE_BEFORE
int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    ZuneDevice dev;
    memset(&dev, 0, sizeof(dev));
    unsigned n, total, names;
    existing_artists(&dev, &n, &total, &names);
    printf("before: %d existing artists: %u found, %u transactions, %u name reads\n", ARTISTS, n, total, names);
    new_artists(&dev, &n, &total, &names);
    printf("before: %d new artists: %u created, %u transactions, %u name reads, %u objects\n",
           ARTISTS, n, total, names, (unsigned)object_count);
    return 0;
}
#else
int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    ZuneDevice dev;
    memset(&dev, 0, sizeof(dev));
    unsigned n, total, names;

    /* O(A): one handle listing per call, every Name read once. */
    existing_artists(&dev, &n, &total, &names);
    printf("after: %d existing artists: %u found, %u transactions, %u name reads\n", ARTISTS, n, total, names);
    check(n == ARTISTS && !creates, "500 existing artists are each reused, none created");
    check(names == ARTISTS && lists == ARTISTS && prop_queries == ARTISTS && total == 3 * ARTISTS,
          "500 lookups: every Name read once, one handle listing and one property query per call");
    new_artists(&dev, &n, &total, &names);
    printf("after: %d new artists: %u created, %u transactions, %u name reads\n", ARTISTS, n, total, names);
    check(n == ARTISTS && creates == ARTISTS && commits == ARTISTS && object_count == ARTISTS,
          "500 new artists are each created once");
    check(names == ARTISTS && total == 5 * ARTISTS,
          "each creation reads back only its own Name; nobody else's is read again");
    unsigned before = name_reads;
    for (int i = 0; i < ARTISTS; i++) {
        char name[64];
        snprintf(name, sizeof(name), "New Artist %03d", i);
        if (!zune_forge_artist(&dev, name)) break;
    }
    check(name_reads == before && creates == ARTISTS, "the next pass reuses all 500 without reading a Name");

    /* Mixed, interleaved: half existing, half new. */
    new_device(&dev);
    reset_device();
    for (int i = 0; i < ARTISTS / 2; i++) {
        char name[64];
        snprintf(name, sizeof(name), "Old %03d", i);
        add_artist(0, name);
    }
    unsigned reused = 0, made = 0;
    for (int i = 0; i < ARTISTS / 2; i++) {
        char name[64];
        snprintf(name, sizeof(name), "Old %03d", i);
        reused += zune_forge_artist(&dev, name) != 0;
        snprintf(name, sizeof(name), "Fresh %03d", i);
        made += zune_forge_artist(&dev, name) != 0;
    }
    check(reused == ARTISTS / 2 && made == ARTISTS / 2 && creates == ARTISTS / 2 &&
          name_reads == ARTISTS / 2 + ARTISTS / 2 && transactions() <= 5 * ARTISTS,
          "interleaved reuse and creation stays linear (one build, one readback per creation)");

    /* Lowest matching handle, before and after the index is built. */
    new_device(&dev);
    reset_device();
    add_artist(900, "Dup");
    add_artist(300, "Dup");
    add_artist(600, "Other");
    check(zune_forge_artist(&dev, "Dup") == 300, "duplicates resolve to the lowest handle when read");
    check(zune_forge_artist(&dev, " DUP") == 300 && name_reads == 3, "and from the index");

    /* Empty names never match and no longer fail every lookup. */
    new_device(&dev);
    reset_device();
    const uint8_t empty_counted[1] = { 0 };
    add_raw(10, empty_counted, 1);   /* counted string of length 0 */
    add_raw(11, empty_counted, 0);   /* no bytes at all */
    add_artist(12, "Real");
    check(zune_forge_artist(&dev, "Real") == 12 && !creates, "an artist is reused beside nameless artists");
    uint32_t made_one = zune_forge_artist(&dev, "Someone");
    check(made_one && made_one != 10 && made_one != 11 && creates == 1,
          "an absent artist is created beside nameless artists instead of being refused");
    check(zune_forge_artist(&dev, "   ") == 0 && creates == 1, "a blank requested name is still refused");

    /* A name that cannot be decoded still refuses creation. */
    new_device(&dev);
    reset_device();
    const uint8_t truncated[3] = { 5, 'A', 0 };   /* says 5 units, carries 1 */
    add_raw(20, truncated, 3);
    check(zune_forge_artist(&dev, "Anyone") == 0 && !creates && !dev.artist_index,
          "an undecodable name refuses creation and keeps no index");

    /* An artist the firmware makes on its own (its Unknown Artist after an
     * album-less upload) changes the handle set: every artist is read again
     * and it is reused, not duplicated, even without an invalidation. */
    new_device(&dev);
    reset_device();
    add_artist(0, "A"); add_artist(0, "B"); add_artist(0, "C");
    zune_forge_artist(&dev, "A");
    uint32_t firmware = add_artist(0, "Unknown Artist");
    unsigned names_before = name_reads;
    check(zune_forge_artist(&dev, "Unknown Artist") == firmware && !creates && name_reads == names_before + 4,
          "an artist created behind libzune's back is found by the handle listing");
    /* One removed behind libzune's back is never returned. */
    Object *gone = find_object(firmware);
    *gone = objects[--object_count];
    uint32_t again = zune_forge_artist(&dev, "Unknown Artist");
    check(again && again != firmware && creates == 1, "a vanished artist is never returned from the index");

    /* A change in place needs the invalidation call (re-index, sessions...). */
    new_device(&dev);
    reset_device();
    uint32_t b = add_artist(0, "B");
    add_artist(0, "A");
    zune_forge_artist(&dev, "A");
    rename_artist(b, "Beta");
    zune_artist_index_invalidate(&dev);
    check(!dev.artist_index, "zune_artist_index_invalidate drops the index");
    names_before = name_reads;
    check(zune_forge_artist(&dev, "Beta") == b && !creates && name_reads == names_before + 2,
          "after an invalidation every Name is read again");

    /* Fail closed, and keep nothing partial. */
    new_device(&dev);
    reset_device();
    add_artist(0, "A"); add_artist(0, "B");
    list_fails = 1;
    check(zune_forge_artist(&dev, "New") == 0 && !creates && !dev.artist_index, "a failed listing refuses creation");
    list_fails = 0;
    zune_forge_artist(&dev, "A");
    list_fails = 1;
    check(zune_forge_artist(&dev, "A") == 0 && !dev.artist_index, "a failed listing drops a built index too");
    list_fails = 0; list_repeats = 1;
    check(zune_forge_artist(&dev, "New") == 0 && !creates && !dev.artist_index, "a repeated handle refuses creation");
    list_repeats = 0;
    name_fails_for = objects[1].handle;
    check(zune_forge_artist(&dev, "New") == 0 && !creates && !dev.artist_index,
          "an unreadable Name refuses creation and keeps no partial index");
    name_fails_for = 0;
    names_before = name_reads;
    check(zune_forge_artist(&dev, "A") && name_reads == names_before + 2, "the next lookup reads every Name again");
    zune_artist_index_invalidate(&dev);
    cancel_after_name_of = objects[0].handle;
    check(zune_forge_artist(&dev, "New") == 0 && !creates && !dev.artist_index, "cancellation mid-read refuses creation");
    cancel_after_name_of = 0;
    ZUNE_FLAG_SET(dev.cancel_requested, 0);
    zune_forge_artist(&dev, "A");
    ZUNE_FLAG_SET(dev.cancel_requested, 1);
    check(zune_forge_artist(&dev, "New") == 0 && !creates, "cancellation refuses creation with an index built");
    ZUNE_FLAG_SET(dev.cancel_requested, 0);

    /* An unanswered creation may have made the artist: the index goes and the
     * next lookup finds what the device has, so no duplicate. */
    new_device(&dev);
    reset_device();
    add_artist(0, "A");
    create_unanswered = 1;
    check(zune_forge_artist(&dev, "Lost") == 0 && creates == 1 && !dev.artist_index,
          "an unanswered creation drops the index");
    create_unanswered = 0;
    uint32_t lost = objects[object_count - 1].handle;
    check(zune_forge_artist(&dev, "Lost") == lost && creates == 1, "the artist it made is reused, not duplicated");

    /* A failed commit deletes the new object and drops the index. */
    commit_fails = 1;
    check(zune_forge_artist(&dev, "Uncommitted") == 0 && deletes == 1 && !dev.artist_index,
          "a failed commit deletes the new artist and drops the index");
    commit_fails = 0;

    /* A failed readback of a new artist drops the index; the artist stands. */
    zune_forge_artist(&dev, "A");
    name_fails_for = next_handle;
    uint32_t unread = zune_forge_artist(&dev, "Unread");
    check(unread == name_fails_for && !dev.artist_index && dev.ptp.last_response == PTP_RC_OK,
          "a new artist whose Name cannot be read back is returned; the index is dropped");
    name_fails_for = 0;
    check(zune_forge_artist(&dev, "Unread") == unread && creates == 3, "and is found at the next lookup");

    zune_artist_index_invalidate(&dev);
    printf("Artist index: %d checks, %d failures; no USB\n", checks, failures);
    return failures ? 1 : 0;
}
#endif
