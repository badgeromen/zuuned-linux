/* Give an existing HD artist a new catalog ID by replacing its artist entry.
 *
 * The HD asks for an artist's pictures only when the artist entry is created
 * with its catalog ID (DA97); enrolling an existing entry brings none. This
 * creates a same-named artist entry with the new ID and points every album and
 * song that referred to the old entry (DAB9) at it. The firmware prunes the old
 * entry itself once nothing refers to it (October 22 experiment B: 13 links
 * moved, 8/8 images delivered, audio and the other 1,000 objects unchanged).
 *
 * Nothing here deletes an object, uploads audio or opens a catalog session.
 * The plan is read-only and refuses anything it cannot account for: an
 * unreadable object, a duplicate name, a catalog ID already in use, a child of
 * the artist, or anything other than an album or MP3/WMA song referring to it.
 * The caller keeps the serialized plan on disk before the first run. A run
 * decides every step from what it reads on the device, never from a step
 * counter, so repeating it after a crash, cancel or disconnect continues the
 * repair; a link that points anywhere but the old or new entry stops it.
 * Included by hd_artwork.c after its artist helpers; the public calls follow
 * the include there. */
#ifndef ZUNE_HD_ARTIST_REPLACE_H
#define ZUNE_HD_ARTIST_REPLACE_H

#define HD_RP_VERSION 1u
#define HD_RP_MAX_OBJECTS 262144
#define HD_RP_MAX_REFS 65536
#define HD_RP_MAX_BATCH 4096   /* artists in one batched plan or run */
#define HD_RP_ARTIST_REF 0xdab9 /* album/song -> artist entry */

typedef struct { uint32_t handle, format, parent, artist; int has_artist; } HdRpRow;
typedef struct {
    uint32_t handle; uint16_t format;
    uint8_t persistent_id[16]; uint64_t size;
    uint32_t ref_count; uint32_t *refs; /* albums only: ordered songs */
} HdRpItem;
typedef struct {
    uint32_t storage_id; char serial[HD_ART_BIND_SERIAL_MAX];
    uint32_t old_handle, old_parent;
    uint16_t name_len, filename_len;
    uint8_t name_wire[HD_ART_BIND_STRING_MAX], filename_wire[HD_ART_BIND_STRING_MAX];
    uint8_t persistent_id[16], da99[16], da97[16], guid[16];
    uint32_t count; HdRpItem *items;
} HdRpPlan;

static int hd_rp_song(uint32_t format) { return format == MTP_OFC_MP3 || format == MTP_OFC_WMA; }
static int hd_rp_kind_allowed(uint32_t format) {
    return format == MTP_OFC_AbstractAudioAlbum || hd_rp_song(format);
}
static void hd_rp_free(HdRpPlan *p) {
    if (!p) return;
    for (uint32_t i = 0; p->items && i < p->count; i++) free(p->items[i].refs);
    free(p->items); p->items = NULL; p->count = 0;
}

/* ---- device reads; a transport failure marks the connection uncertain ---- */

static void hd_rp_transport(ZuneDevice *dev, int rc) {
    if (rc && hd_cli_transaction_uncertain(rc, dev->ptp.last_response)) dev->hd_transport_uncertain = 1;
}
static int hd_rp_get(ZuneDevice *dev, uint32_t handle, uint16_t prop, uint8_t **data, uint32_t *size) {
    *data = NULL; *size = 0;
    if (hd_art_stopped(dev)) return -1;
    int rc = mtp_get_object_prop_value(&dev->ptp, handle, prop, data, size);
    if (rc) { free(*data); *data = NULL; *size = 0; hd_rp_transport(dev, rc); return -1; }
    return *data ? 0 : -1;
}
static int hd_rp_u32(ZuneDevice *dev, uint32_t handle, uint16_t prop, unsigned bytes, uint32_t *out) {
    uint8_t *data = NULL; uint32_t size = 0;
    int ok = !hd_rp_get(dev, handle, prop, &data, &size) && size == bytes;
    if (ok) *out = bytes == 2 ? hd_art_u16(data) : hd_art_u32(data);
    free(data);
    return ok ? 0 : -1;
}
static int hd_rp_bytes16(ZuneDevice *dev, uint32_t handle, uint16_t prop, uint8_t out[16]) {
    uint8_t *data = NULL; uint32_t size = 0;
    int ok = !hd_rp_get(dev, handle, prop, &data, &size) && size == 16;
    if (ok) memcpy(out, data, 16);
    free(data);
    return ok ? 0 : -1;
}
/* The HD reports ObjectSize as UINT64; a four-byte answer is accepted as well. */
static int hd_rp_size(ZuneDevice *dev, uint32_t handle, uint64_t *out) {
    uint8_t *data = NULL; uint32_t size = 0;
    int ok = !hd_rp_get(dev, handle, MTP_OPC_ObjectSize, &data, &size) && (size == 8 || size == 4);
    if (ok) {
        *out = hd_art_u32(data);
        if (size == 8) *out |= (uint64_t)hd_art_u32(data + 4) << 32;
    }
    free(data);
    return ok ? 0 : -1;
}
static int hd_rp_refs(ZuneDevice *dev, uint32_t handle, uint32_t **refs, uint32_t *count) {
    uint32_t *ids = NULL; int n = 0;
    *refs = NULL; *count = 0;
    if (hd_art_stopped(dev)) return -1;
    int rc = mtp_get_object_references(&dev->ptp, handle, &ids, &n);
    if (rc || n < 0 || n > HD_RP_MAX_REFS || (n && !ids)) { free(ids); hd_rp_transport(dev, rc ? rc : 0); return -1; }
    for (int i = 0; i < n; i++) if (!ids[i] || ids[i] == UINT32_MAX) { free(ids); return -1; }
    *refs = ids; *count = (uint32_t)n;
    return 0;
}
/* GetObjectPropsSupported through the HD's own transaction path. */
static int hd_rp_format_has_artist(ZuneDevice *dev, uint16_t format, int *has) {
    uint8_t *data = NULL; uint32_t len = 0, param = format;
    *has = 0;
    if (hd_art_read(dev, MTP_OC_GetObjectPropsSupported, &param, 1, &data, &len) || !data || len < 4) {
        free(data); hd_rp_transport(dev, -1); return -1;
    }
    uint32_t n = hd_art_u32(data);
    if (n > 4096 || len != 4 + 2 * n) { free(data); return -1; }
    for (uint32_t i = 0; i < n; i++) if (hd_art_u16(data + 4 + 2 * i) == HD_RP_ARTIST_REF) *has = 1;
    free(data);
    return 0;
}

static int hd_rp_cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
static const HdRpRow *hd_rp_find(const HdRpRow *rows, int n, uint32_t handle) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (rows[mid].handle == handle) return &rows[mid];
        if (rows[mid].handle < handle) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}
/* Every object on the storage: format, parent and, where the format has it,
 * the artist reference. Any unreadable object fails the whole scan. */
static int hd_rp_scan(ZuneDevice *dev, HdRpRow **out, int *out_n) {
    uint32_t *ids = NULL; int n = 0; HdRpRow *rows = NULL;
    struct { uint16_t format; int has; } formats[256]; int nf = 0;
    *out = NULL; *out_n = 0;
    if (hd_art_stopped(dev)) return -1;
    int rc = mtp_get_object_handles(&dev->ptp, dev->storage_id, 0, 0, &ids, &n);
    if (rc || n < 1 || n > HD_RP_MAX_OBJECTS || !ids) { free(ids); hd_rp_transport(dev, rc); return -1; }
    qsort(ids, (size_t)n, sizeof(*ids), hd_rp_cmp_u32);
    rows = calloc((size_t)n, sizeof(*rows));
    if (!rows) goto fail;
    for (int i = 0; i < n; i++) {
        if (!ids[i] || ids[i] == UINT32_MAX || (i && ids[i] == ids[i-1])) goto fail;
        HdRpRow *r = &rows[i]; r->handle = ids[i];
        if (hd_rp_u32(dev, r->handle, MTP_OPC_ObjectFormat, 2, &r->format)) goto fail;
        int f = 0;
        while (f < nf && formats[f].format != r->format) f++;
        if (f == nf) {
            if (nf == 256 || hd_rp_format_has_artist(dev, (uint16_t)r->format, &formats[nf].has)) goto fail;
            formats[nf++].format = (uint16_t)r->format;
        }
        r->has_artist = formats[f].has;
        if (hd_rp_u32(dev, r->handle, MTP_OPC_ParentObject, 4, &r->parent)) goto fail;
        if (r->has_artist && hd_rp_u32(dev, r->handle, HD_RP_ARTIST_REF, 4, &r->artist)) goto fail;
    }
    free(ids);
    *out = rows; *out_n = n;
    return 0;
fail:
    free(ids); free(rows);
    return -1;
}

/* ---- the plan's wire form: little-endian fields, CRC-32 trailer ---- */

typedef struct { uint8_t *p; size_t n, cap; int bad; } HdRpBuf;
static void hd_rp_put(HdRpBuf *b, const void *bytes, size_t n) {
    if (b->bad) return;
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        while (cap < b->n + n) cap *= 2;
        uint8_t *p = realloc(b->p, cap);
        if (!p) { b->bad = 1; return; }
        b->p = p; b->cap = cap;
    }
    memcpy(b->p + b->n, bytes, n); b->n += n;
}
static void hd_rp_put_u16(HdRpBuf *b, uint16_t v) { uint8_t x[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; hd_rp_put(b, x, 2); }
static void hd_rp_put_u32(HdRpBuf *b, uint32_t v) { hd_rp_put_u16(b, (uint16_t)v); hd_rp_put_u16(b, (uint16_t)(v >> 16)); }
static void hd_rp_put_u64(HdRpBuf *b, uint64_t v) { hd_rp_put_u32(b, (uint32_t)v); hd_rp_put_u32(b, (uint32_t)(v >> 32)); }
static uint32_t hd_rp_crc(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}
static const uint8_t hd_rp_magic[4] = {'Z', 'H', 'A', 'R'};

static int hd_rp_serialize(const HdRpPlan *p, uint8_t **out, size_t *out_n) {
    HdRpBuf b = {0};
    size_t serial_len = strlen(p->serial);
    hd_rp_put(&b, hd_rp_magic, 4); hd_rp_put_u32(&b, HD_RP_VERSION);
    hd_rp_put_u32(&b, p->storage_id);
    hd_rp_put_u16(&b, (uint16_t)serial_len); hd_rp_put(&b, p->serial, serial_len);
    hd_rp_put_u32(&b, p->old_handle); hd_rp_put_u32(&b, p->old_parent);
    hd_rp_put_u16(&b, p->name_len); hd_rp_put(&b, p->name_wire, p->name_len);
    hd_rp_put_u16(&b, p->filename_len); hd_rp_put(&b, p->filename_wire, p->filename_len);
    hd_rp_put(&b, p->persistent_id, 16); hd_rp_put(&b, p->da99, 16);
    hd_rp_put(&b, p->da97, 16); hd_rp_put(&b, p->guid, 16);
    hd_rp_put_u32(&b, p->count);
    for (uint32_t i = 0; i < p->count; i++) {
        const HdRpItem *it = &p->items[i];
        hd_rp_put_u32(&b, it->handle); hd_rp_put_u16(&b, it->format);
        hd_rp_put(&b, it->persistent_id, 16); hd_rp_put_u64(&b, it->size);
        hd_rp_put_u32(&b, it->ref_count);
        for (uint32_t j = 0; j < it->ref_count; j++) hd_rp_put_u32(&b, it->refs[j]);
    }
    if (!b.bad) hd_rp_put_u32(&b, hd_rp_crc(b.p, b.n));
    if (b.bad) { free(b.p); return -1; }
    *out = b.p; *out_n = b.n;
    return 0;
}

typedef struct { const uint8_t *p; size_t n, at; int bad; } HdRpIn;
static const uint8_t *hd_rp_take(HdRpIn *in, size_t n) {
    if (in->bad || n > in->n - in->at) { in->bad = 1; return NULL; }
    const uint8_t *p = in->p + in->at; in->at += n;
    return p;
}
static uint16_t hd_rp_take_u16(HdRpIn *in) { const uint8_t *p = hd_rp_take(in, 2); return p ? hd_art_u16(p) : 0; }
static uint32_t hd_rp_take_u32(HdRpIn *in) { const uint8_t *p = hd_rp_take(in, 4); return p ? hd_art_u32(p) : 0; }
static void hd_rp_take_into(HdRpIn *in, void *out, size_t n) { const uint8_t *p = hd_rp_take(in, n); if (p) memcpy(out, p, n); }

/* Strict parse of a saved plan: any damage, unknown version, invalid string,
 * duplicate or unsorted item, disallowed kind or reference on a song fails. */
static int hd_rp_parse(const uint8_t *data, size_t size, HdRpPlan *p) {
    memset(p, 0, sizeof(*p));
    if (!data || size < 12 || size > (size_t)64 << 20 ||
        hd_rp_crc(data, size - 4) != hd_art_u32(data + size - 4)) return -1;
    HdRpIn in = {data, size - 4, 0, 0};
    uint8_t magic[4];
    hd_rp_take_into(&in, magic, 4);
    if (in.bad || memcmp(magic, hd_rp_magic, 4) || hd_rp_take_u32(&in) != HD_RP_VERSION) return -1;
    p->storage_id = hd_rp_take_u32(&in);
    uint16_t serial_len = hd_rp_take_u16(&in);
    if (!serial_len || serial_len >= sizeof(p->serial)) return -1;
    hd_rp_take_into(&in, p->serial, serial_len);
    if (memchr(p->serial, 0, serial_len)) return -1;
    p->old_handle = hd_rp_take_u32(&in); p->old_parent = hd_rp_take_u32(&in);
    p->name_len = hd_rp_take_u16(&in);
    if (p->name_len > sizeof(p->name_wire)) return -1;
    hd_rp_take_into(&in, p->name_wire, p->name_len);
    p->filename_len = hd_rp_take_u16(&in);
    if (p->filename_len > sizeof(p->filename_wire)) return -1;
    hd_rp_take_into(&in, p->filename_wire, p->filename_len);
    hd_rp_take_into(&in, p->persistent_id, 16); hd_rp_take_into(&in, p->da99, 16);
    hd_rp_take_into(&in, p->da97, 16); hd_rp_take_into(&in, p->guid, 16);
    p->count = hd_rp_take_u32(&in);
    if (in.bad || !p->storage_id || p->storage_id == UINT32_MAX || !p->old_handle ||
        p->old_handle == UINT32_MAX || !hd_bind_wire_string(p->name_wire, p->name_len) ||
        !hd_bind_wire_string(p->filename_wire, p->filename_len) ||
        !hd_bind_nonzero(p->persistent_id) || !hd_bind_nonzero(p->guid) ||
        !memcmp(p->guid, p->da97, 16) || !p->count || p->count > HD_RP_MAX_OBJECTS) return -1;
    p->items = calloc(p->count, sizeof(*p->items));
    if (!p->items) return -1;
    for (uint32_t i = 0; i < p->count; i++) {
        HdRpItem *it = &p->items[i];
        it->handle = hd_rp_take_u32(&in); it->format = hd_rp_take_u16(&in);
        hd_rp_take_into(&in, it->persistent_id, 16);
        it->size = hd_rp_take_u32(&in); it->size |= (uint64_t)hd_rp_take_u32(&in) << 32;
        it->ref_count = hd_rp_take_u32(&in);
        if (in.bad || !it->handle || it->handle == UINT32_MAX || it->handle == p->old_handle ||
            (i && it->handle <= p->items[i-1].handle) || !hd_rp_kind_allowed(it->format) ||
            !hd_bind_nonzero(it->persistent_id) || it->ref_count > HD_RP_MAX_REFS ||
            (hd_rp_song(it->format) && it->ref_count)) goto bad;
        if (it->ref_count) {
            it->refs = calloc(it->ref_count, sizeof(*it->refs));
            if (!it->refs) goto bad;
            for (uint32_t j = 0; j < it->ref_count; j++) it->refs[j] = hd_rp_take_u32(&in);
            if (in.bad) goto bad;
        }
    }
    if (in.at != in.n) goto bad;
    return 0;
bad:
    hd_rp_free(p);
    return -1;
}

static void hd_rp_summarize(const HdRpPlan *p, ZuneHDArtistPlanSummary *s) {
    memset(s, 0, sizeof(*s));
    s->artist_handle = p->old_handle;
    for (uint32_t i = 0; i < p->count; i++) {
        if (hd_rp_song(p->items[i].format)) s->songs++; else s->albums++;
    }
}

/* ---- plan ---- */

static ZuneHDArtStatus hd_rp_refuse(const char *why) {
    zune_set_error("HD artist replacement refused: %s; nothing was changed", why);
    return ZUNE_HD_ART_IDENTITY_CONFLICT;
}
/* Exact identity of each referring object, read fresh. */
static int hd_rp_read_item(ZuneDevice *dev, const HdRpRow *r, HdRpItem *it) {
    memset(it, 0, sizeof(*it));
    it->handle = r->handle; it->format = (uint16_t)r->format;
    if (hd_rp_bytes16(dev, r->handle, 0xdc41, it->persistent_id) ||
        !hd_bind_nonzero(it->persistent_id) || hd_rp_size(dev, r->handle, &it->size)) return -1;
    if (r->format == MTP_OFC_AbstractAudioAlbum &&
        hd_rp_refs(dev, r->handle, &it->refs, &it->ref_count)) return -1;
    return 0;
}
static int hd_rp_item_same(const HdRpItem *a, const HdRpItem *b) {
    return a->handle == b->handle && a->format == b->format && a->size == b->size &&
           !memcmp(a->persistent_id, b->persistent_id, 16) && a->ref_count == b->ref_count &&
           (!a->ref_count || !memcmp(a->refs, b->refs, a->ref_count * sizeof(*a->refs)));
}

/* ---- every artist entry, read once per plan or run ---- */

typedef struct { uint32_t handle; char *name; uint8_t da97[16]; } HdRpArtist;
static void hd_rp_free_artists(HdRpArtist *a, int n) {
    for (int i = 0; a && i < n; i++) free(a[i].name);
    free(a);
}
/* Name and catalog ID of every artist entry, in handle order. Any unreadable
 * entry fails the whole list. */
static int hd_rp_list(ZuneDevice *dev, HdRpArtist **out, int *out_n) {
    uint32_t *ids = NULL; int n = 0; HdRpArtist *a = NULL;
    *out = NULL; *out_n = 0;
    if (hd_art_stopped(dev)) return -1;
    int rc = mtp_get_object_handles(&dev->ptp, dev->storage_id, MTP_OFC_AbstractArtist, 0, &ids, &n);
    if (rc || n < 0 || n > 65536 || (n && !ids)) { free(ids); hd_rp_transport(dev, rc); return -1; }
    if (n) qsort(ids, (size_t)n, sizeof(*ids), hd_rp_cmp_u32);
    a = calloc((size_t)n + 1, sizeof(*a));
    if (!a) goto fail;
    for (int i = 0; i < n; i++) {
        uint8_t *data = NULL; uint32_t size = 0;
        if (!ids[i] || ids[i] == UINT32_MAX || (i && ids[i] == ids[i-1])) goto fail;
        a[i].handle = ids[i];
        if (hd_rp_get(dev, ids[i], MTP_OPC_Name, &data, &size)) goto fail;
        a[i].name = hd_read_name(data, size); free(data);
        if (!a[i].name || !*a[i].name) goto fail;
        if (hd_rp_bytes16(dev, ids[i], 0xda97, a[i].da97)) goto fail;
    }
    free(ids);
    *out = a; *out_n = n;
    return 0;
fail:
    free(ids); hd_rp_free_artists(a, n);
    return -1;
}

/* One artist's outcome: its status and the error text that explains it. */
static void hd_rp_note(ZuneHDArtStatus *status, char message[ZUNE_HD_ART_MESSAGE_MAX], ZuneHDArtStatus value) {
    const char *why = zune_get_error();
    *status = value;
    snprintf(message, ZUNE_HD_ART_MESSAGE_MAX, "%s", why ? why : "");
}

/* ---- plan, for one artist or many with one read of the HD ---- */

typedef struct {
    HdRpPlan p; int valid, active;
    uint32_t found; HdArtistBindingSnapshot state;
} HdRpPlanJob;

static void hd_rp_plan_end(HdRpPlanJob *j, ZuneHDArtistPlanOutcome *o, ZuneHDArtStatus s) {
    hd_rp_note(&o->status, o->message, s);
    j->active = 0;
}
/* The HD could not be read: no artist in the batch is planned. */
static ZuneHDArtStatus hd_rp_plan_fail(HdRpPlanJob *jobs, ZuneHDArtistPlanOutcome *out, size_t count,
                                       ZuneHDArtStatus s) {
    for (size_t i = 0; i < count; i++) if (jobs[i].active) hd_rp_plan_end(&jobs[i], &out[i], s);
    return s;
}

static ZuneHDArtStatus hd_rp_plan_batch(ZuneDevice *dev, const char *const *names, const char *const *guids,
                                        size_t count, ZuneHDArtistPlanOutcome *out) {
    ZuneHDArtStatus status = hd_existing_ready(dev), failure = ZUNE_HD_ART_OK;
    if (status != ZUNE_HD_ART_OK) {
        for (size_t i = 0; i < count; i++) hd_rp_note(&out[i].status, out[i].message, status);
        return status;
    }
    HdRpPlanJob *jobs = calloc(count, sizeof(*jobs));
    HdRpArtist *artists = NULL; int na = 0;
    HdRpRow *rows = NULL; int n = 0;
    if (!jobs) {
        zune_set_error("Out of memory planning HD artist replacement; nothing was changed");
        for (size_t i = 0; i < count; i++) hd_rp_note(&out[i].status, out[i].message, ZUNE_HD_ART_IO_ERROR);
        return ZUNE_HD_ART_IO_ERROR;
    }
    for (size_t i = 0; i < count; i++) {
        jobs[i].active = 1;
        jobs[i].valid = !hd_name(names[i]) && !hd_guid(guids[i], jobs[i].p.guid);
        if (!jobs[i].valid) {
            zune_set_error("Invalid artist name or catalog ID; nothing was changed");
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_INVALID);
        }
    }
    for (size_t i = 0; i < count; i++) for (size_t j = i + 1; j < count; j++) {
        if (!jobs[i].valid || !jobs[j].valid) continue;
        if (hd_equal_name(names[i], names[j]) || !memcmp(jobs[i].p.guid, jobs[j].p.guid, 16)) {
            zune_set_error("The same artist or catalog ID is asked for twice in one batch; nothing was changed");
            if (jobs[i].active) hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_INVALID);
            if (jobs[j].active) hd_rp_plan_end(&jobs[j], &out[j], ZUNE_HD_ART_INVALID);
        }
    }
    int any = 0;
    for (size_t i = 0; i < count; i++) any |= jobs[i].active;
    if (!any) goto done;
    if (hd_rp_list(dev, &artists, &na)) { failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].active) continue;
        uint32_t found = 0; int conflict = 0;
        for (int k = 0; k < na; k++) {
            if (hd_equal_name(names[i], artists[k].name)) { if (found) conflict = 1; found = artists[k].handle; }
            else if (!memcmp(artists[k].da97, jobs[i].p.guid, 16)) conflict = 1;
        }
        if (conflict) {
            zune_set_error("HD artist name or catalog identity is ambiguous; no changes made");
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_IDENTITY_CONFLICT);
        } else if (!found) {
            zune_set_error("No artist named \"%s\" is on this Zune; nothing was changed", names[i]);
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_INVALID);
        } else jobs[i].found = found;
    }
    any = 0;
    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].active) continue;
        HdRpPlan *p = &jobs[i].p; HdArtistBindingSnapshot *state = &jobs[i].state;
        if (hd_bind_read_state(dev, jobs[i].found, state)) { failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
        char *actual = hd_read_name(state->name_wire, state->name_len);
        int same = actual && hd_equal_name(names[i], actual); free(actual);
        if (!same) { hd_rp_plan_end(&jobs[i], &out[i], hd_rp_refuse("the artist's name changed while it was read")); continue; }
        if (!memcmp(state->original_da97, p->guid, 16)) {
            hd_rp_plan_end(&jobs[i], &out[i], hd_rp_refuse("the artist already carries this catalog ID")); continue;
        }
        if (hd_rp_u32(dev, jobs[i].found, MTP_OPC_ParentObject, 4, &p->old_parent)) {
            failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done;
        }
        p->storage_id = state->storage_id; memcpy(p->serial, state->serial, sizeof(p->serial));
        p->old_handle = jobs[i].found; p->name_len = state->name_len; p->filename_len = state->filename_len;
        memcpy(p->name_wire, state->name_wire, sizeof(p->name_wire));
        memcpy(p->filename_wire, state->filename_wire, sizeof(p->filename_wire));
        memcpy(p->persistent_id, state->persistent_id, 16); memcpy(p->da99, state->da99, 16);
        memcpy(p->da97, state->original_da97, 16);
        any = 1;
    }
    if (!any) goto done;
    if (hd_rp_scan(dev, &rows, &n)) { failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].active) continue;
        HdRpPlan *p = &jobs[i].p; uint32_t found = jobs[i].found, refs = 0;
        for (int k = 0; k < n && jobs[i].active; k++) {
            if (rows[k].parent == found) {
                hd_rp_plan_end(&jobs[i], &out[i], hd_rp_refuse("an object is stored inside the artist entry"));
            } else if (rows[k].has_artist && rows[k].artist == found) {
                if (!hd_rp_kind_allowed(rows[k].format)) {
                    zune_set_error("HD artist replacement refused: an object of format 0x%04X (handle %u) refers to the artist; only albums and MP3/WMA songs are moved, so nothing was changed",
                                   rows[k].format, rows[k].handle);
                    hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_IDENTITY_CONFLICT);
                } else refs++;
            }
        }
        if (!jobs[i].active) continue;
        if (!refs) {
            zune_set_error("No album or song refers to \"%s\"; there is nothing to repair", names[i]);
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_INVALID);
            continue;
        }
        p->items = calloc(refs, sizeof(*p->items));
        if (!p->items) {
            zune_set_error("Out of memory planning HD artist replacement; nothing was changed");
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_IO_ERROR);
            continue;
        }
        for (int k = 0; k < n; k++) {
            if (!rows[k].has_artist || rows[k].artist != found) continue;
            if (hd_rp_read_item(dev, &rows[k], &p->items[p->count++])) {
                failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done;
            }
        }
    }
    /* The scan ran after the artist inventory; prove no artist moved meanwhile. */
    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].active) continue;
        HdArtistBindingSnapshot again;
        if (hd_bind_read_state(dev, jobs[i].found, &again)) { failure = hd_rp_plan_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
        if (!hd_bind_matches(&jobs[i].state, &again, jobs[i].state.original_da97))
            hd_rp_plan_end(&jobs[i], &out[i], hd_rp_refuse("the artist changed while it was read"));
    }
    if (hd_art_stopped(dev)) {
        zune_set_error("HD artist replacement planning was cancelled; nothing was changed");
        failure = hd_rp_plan_fail(jobs, out, count, ZUNE_HD_ART_CANCELLED); goto done;
    }
    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].active) continue;
        if (hd_rp_serialize(&jobs[i].p, &out[i].plan, &out[i].plan_size)) {
            zune_set_error("Out of memory planning HD artist replacement; nothing was changed");
            hd_rp_plan_end(&jobs[i], &out[i], ZUNE_HD_ART_IO_ERROR);
            continue;
        }
        hd_rp_summarize(&jobs[i].p, &out[i].summary);
        out[i].status = ZUNE_HD_ART_OK; out[i].message[0] = '\0';
        jobs[i].active = 0;
    }
done:
    for (size_t i = 0; i < count; i++) hd_rp_free(&jobs[i].p);
    free(jobs); free(rows); hd_rp_free_artists(artists, na);
    if (failure != ZUNE_HD_ART_OK) return failure;
    for (size_t i = 0; i < count; i++) if (out[i].status != ZUNE_HD_ART_OK) return ZUNE_HD_ART_PARTIAL;
    return ZUNE_HD_ART_OK;
}

/* ---- run ---- */

/* Find the old entry (exactly as planned, or gone) and the replacement: the
 * one other artist with the same name, which must carry the planned ID. */
static ZuneHDArtStatus hd_rp_artists(ZuneDevice *dev, const HdRpPlan *p, const char *name,
                                     const HdRpArtist *artists, int na,
                                     int *old_present, uint32_t *replacement) {
    *old_present = 0; *replacement = 0;
    for (int i = 0; i < na; i++) {
        int same = hd_equal_name(name, artists[i].name);
        if (artists[i].handle == p->old_handle) {
            HdArtistBindingSnapshot s;
            if (hd_bind_read_state(dev, artists[i].handle, &s)) {
                *old_present = 0; *replacement = 0;
                return hd_existing_failure(dev);
            }
            if (!same || s.name_len != p->name_len || memcmp(s.name_wire, p->name_wire, p->name_len) ||
                s.filename_len != p->filename_len || memcmp(s.filename_wire, p->filename_wire, p->filename_len) ||
                memcmp(s.persistent_id, p->persistent_id, 16) || memcmp(s.da99, p->da99, 16) ||
                memcmp(s.original_da97, p->da97, 16))
                return hd_rp_refuse("the artist entry changed since the plan was made");
            *old_present = 1;
        } else if (same) {
            if (*replacement || memcmp(artists[i].da97, p->guid, 16))
                return hd_rp_refuse("another artist entry with this name is on the Zune");
            *replacement = artists[i].handle;
        } else if (!memcmp(artists[i].da97, p->guid, 16)) {
            return hd_rp_refuse("another artist already carries the planned catalog ID");
        }
    }
    if (!*old_present && !*replacement)
        return hd_rp_refuse("the artist entry is gone and no replacement exists");
    return ZUNE_HD_ART_OK;
}

/* Create the replacement beside the old entry, with its exact name and
 * filename and the planned ID, and prove it by readback. Never retried. */
static ZuneHDArtStatus hd_rp_create(ZuneDevice *dev, const HdRpPlan *p, ZuneHDArtistReplaceResult *result) {
    uint8_t props[1200] = {4, 0, 0, 0}, zero = 0;
    size_t pos = 4;
    hd_prop(props, &pos, 0xdab0, PTP_DTC_UINT8, &zero, 1);
    hd_prop(props, &pos, MTP_OPC_ObjectFileName, PTP_DTC_STR, p->filename_wire, p->filename_len);
    hd_prop(props, &pos, MTP_OPC_Name, PTP_DTC_STR, p->name_wire, p->name_len);
    hd_prop(props, &pos, 0xda97, HD_ART_UINT128, p->guid, 16);
    uint32_t parent = p->old_parent == UINT32_MAX ? 0 : p->old_parent;
    uint32_t params[5] = {dev->storage_id, parent, MTP_OFC_AbstractArtist, 0, 0}, reply[5] = {0};
    int n = 0; uint16_t response = 0;
    if (hd_art_stopped(dev)) return ZUNE_HD_ART_CANCELLED;
    result->write_attempted = 1;
    int rc = ptp_transaction(&dev->ptp, MTP_OC_SendObjectPropList, params, 5,
                             PTP_DP_SENDDATA, props, pos, NULL, NULL, &response, reply, &n);
    if (n >= 3 && n <= 5) result->new_handle = reply[2];
    if (rc || response != PTP_RC_OK || n < 3 || n > 5 || reply[0] != dev->storage_id ||
        reply[1] != parent || !reply[2] || reply[2] == UINT32_MAX || reply[2] == p->old_handle) {
        if (hd_cli_transaction_uncertain(rc, response) || response == PTP_RC_OK) {
            result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        }
        zune_set_error("HD replacement artist creation failed (response=0x%04X); run the plan again after reconnecting", response);
        return ZUNE_HD_ART_IO_ERROR;
    }
    result->created = 1;
    int commit = mtp_send_object(&dev->ptp, NULL, 0);
    HdArtistBindingSnapshot s; uint32_t actual = 0;
    if (commit || hd_bind_read_state(dev, result->new_handle, &s) ||
        s.name_len != p->name_len || memcmp(s.name_wire, p->name_wire, p->name_len) ||
        memcmp(s.original_da97, p->guid, 16) || !memcmp(s.persistent_id, p->persistent_id, 16) ||
        hd_rp_u32(dev, result->new_handle, MTP_OPC_ParentObject, 4, &actual) ||
        !(actual == p->old_parent || (!parent && (actual == 0 || actual == UINT32_MAX)))) {
        result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        zune_set_error("HD replacement artist %u could not be verified; run the plan again after reconnecting", result->new_handle);
        return ZUNE_HD_ART_IO_ERROR;
    }
    ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "replace: created artist %u for artist %u", result->new_handle, p->old_handle);
    return ZUNE_HD_ART_OK;
}

/* One SetObjectPropValue on one album or song, proven by readback. */
static ZuneHDArtStatus hd_rp_move(ZuneDevice *dev, uint32_t handle, uint32_t from, uint32_t to,
                                  ZuneHDArtistReplaceResult *result) {
    uint8_t value[4] = {(uint8_t)to, (uint8_t)(to >> 8), (uint8_t)(to >> 16), (uint8_t)(to >> 24)};
    uint32_t params[2] = {handle, HD_RP_ARTIST_REF}, now = 0;
    uint16_t response = 0;
    if (hd_art_stopped(dev)) return ZUNE_HD_ART_CANCELLED;
    result->write_attempted = 1;
    int rc = ptp_transaction(&dev->ptp, MTP_OC_SetObjectPropValue, params, 2,
                             PTP_DP_SENDDATA, value, 4, NULL, NULL, &response, NULL, NULL);
    if (rc || response != PTP_RC_OK) {
        dev->ptp.last_response = response;
        if (hd_bind_explicit_refusal(response) && !hd_rp_u32(dev, handle, HD_RP_ARTIST_REF, 4, &now) && now == from) {
            zune_set_error("The Zune refused to move object %u to the new artist (response=0x%04X); it still points at the old one", handle, response);
            return ZUNE_HD_ART_IO_ERROR;
        }
        result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        zune_set_error("Moving object %u to the new artist was not confirmed (response=0x%04X); run the plan again after reconnecting", handle, response);
        return ZUNE_HD_ART_IO_ERROR;
    }
    if (hd_rp_u32(dev, handle, HD_RP_ARTIST_REF, 4, &now) || now != to) {
        result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        zune_set_error("Object %u did not read back the new artist; run the plan again after reconnecting", handle);
        return ZUNE_HD_ART_IO_ERROR;
    }
    ZLOG(ZUNE_CHATTER_WHISPER, "hd-artwork", "replace: moved object %u from artist %u to %u", handle, from, to);
    return ZUNE_HD_ART_OK;
}

/* The plan's albums and songs, unchanged apart from their artist reference,
 * which must be the old or the new entry. No other object may refer to either
 * entry or be stored inside one. */
static ZuneHDArtStatus hd_rp_check(ZuneDevice *dev, const HdRpPlan *p, const HdRpRow *rows, int n,
                                   int old_present, uint32_t replacement) {
    for (uint32_t i = 0; i < p->count; i++) {
        const HdRpItem *it = &p->items[i];
        const HdRpRow *r = hd_rp_find(rows, n, it->handle);
        if (!r) return hd_rp_refuse("an album or song in the plan is no longer on the Zune");
        if (r->format != it->format || !r->has_artist)
            return hd_rp_refuse("an album or song in the plan changed kind");
        int at_old = old_present && r->artist == p->old_handle;
        int at_new = replacement && r->artist == replacement;
        if (!at_old && !at_new) return hd_rp_refuse("an album or song in the plan now points at a different artist");
        HdRpItem live;
        if (hd_rp_read_item(dev, r, &live)) { free(live.refs); return hd_existing_failure(dev); }
        int same = hd_rp_item_same(it, &live); free(live.refs);
        if (!same) return hd_rp_refuse("an album or song in the plan changed since the plan was made");
    }
    for (int i = 0; i < n; i++) {
        const HdRpRow *r = &rows[i];
        if ((old_present && r->parent == p->old_handle) || (replacement && r->parent == replacement))
            return hd_rp_refuse("an object is stored inside an artist entry");
        if (!r->has_artist) continue;
        if ((old_present && r->artist == p->old_handle) || (replacement && r->artist == replacement)) {
            int planned = 0;
            for (uint32_t k = 0; k < p->count && !planned; k++) planned = p->items[k].handle == r->handle;
            if (!planned) return hd_rp_refuse("an object that is not in the plan refers to the artist; make a new plan");
        }
    }
    return ZUNE_HD_ART_OK;
}

typedef struct {
    HdRpPlan p; char *name; int valid, active;
    int old_present; uint32_t replacement, created;
} HdRpRunJob;

typedef struct { uint32_t handle, artist; } HdRpMove;
static int hd_rp_cmp_move(const void *a, const void *b) {
    return hd_rp_cmp_u32(&((const HdRpMove *)a)->handle, &((const HdRpMove *)b)->handle);
}
static int hd_rp_has(const uint32_t *set, size_t n, uint32_t handle) {
    return n && bsearch(&handle, set, n, sizeof(*set), hd_rp_cmp_u32) != NULL;
}

/* Before and after this run's writes, every object matches apart from the
 * moved references, the created entries and the old entries the firmware may
 * prune. */
static int hd_rp_unchanged(const HdRpRunJob *jobs, size_t count, const HdRpRow *before, int bn,
                           const HdRpRow *after, int an) {
    size_t moves_n = 0, made_n = 0, olds_n = 0;
    for (size_t i = 0; i < count; i++) if (jobs[i].active) moves_n += jobs[i].p.count;
    HdRpMove *moves = calloc(moves_n + 1, sizeof(*moves));
    uint32_t *made = calloc(count + 1, sizeof(*made)), *olds = calloc(count + 1, sizeof(*olds));
    int ok = moves && made && olds;
    for (size_t i = 0, m = 0; ok && i < count; i++) {
        if (!jobs[i].active) continue;
        for (uint32_t k = 0; k < jobs[i].p.count; k++)
            moves[m++] = (HdRpMove){jobs[i].p.items[k].handle, jobs[i].replacement};
        if (jobs[i].created) made[made_n++] = jobs[i].created;
        olds[olds_n++] = jobs[i].p.old_handle;
    }
    if (ok) {
        qsort(moves, moves_n, sizeof(*moves), hd_rp_cmp_move);
        qsort(made, made_n, sizeof(*made), hd_rp_cmp_u32);
        qsort(olds, olds_n, sizeof(*olds), hd_rp_cmp_u32);
    }
    int bi = 0, ai = 0;
    while (ok && (bi < bn || ai < an)) {
        if (ai < an && hd_rp_has(made, made_n, after[ai].handle) &&
            (bi >= bn || before[bi].handle != after[ai].handle)) {
            if (after[ai].format != MTP_OFC_AbstractArtist) ok = 0;
            ai++; continue;
        }
        if (bi < bn && hd_rp_has(olds, olds_n, before[bi].handle) &&
            (ai >= an || after[ai].handle != before[bi].handle)) { bi++; continue; }
        if (bi >= bn || ai >= an) { ok = 0; break; }
        HdRpRow want = before[bi++]; const HdRpRow *got = &after[ai++];
        if (want.handle != got->handle) { ok = 0; break; }
        HdRpMove key = {want.handle, 0};
        const HdRpMove *m = moves_n ? bsearch(&key, moves, moves_n, sizeof(*moves), hd_rp_cmp_move) : NULL;
        if (m) want.artist = m->artist;
        if (want.format != got->format || want.parent != got->parent ||
            want.has_artist != got->has_artist || (want.has_artist && want.artist != got->artist)) ok = 0;
    }
    free(moves); free(made); free(olds);
    return ok;
}

static void hd_rp_run_end(HdRpRunJob *j, ZuneHDArtistReplaceOutcome *o, ZuneHDArtStatus s) {
    hd_rp_note(&o->status, o->message, s);
    j->active = 0;
}
static ZuneHDArtStatus hd_rp_run_fail(HdRpRunJob *jobs, ZuneHDArtistReplaceOutcome *out, size_t count,
                                      ZuneHDArtStatus s) {
    for (size_t i = 0; i < count; i++) if (jobs[i].active) hd_rp_run_end(&jobs[i], &out[i], s);
    return s;
}
static int hd_rp_items_overlap(const HdRpPlan *a, const HdRpPlan *b) {
    for (uint32_t i = 0, j = 0; i < a->count && j < b->count;) {
        if (a->items[i].handle == b->items[j].handle) return 1;
        if (a->items[i].handle < b->items[j].handle) i++; else j++;
    }
    return 0;
}

static ZuneHDArtStatus hd_rp_run_batch(ZuneDevice *dev, const uint8_t *const *plans, const size_t *sizes,
                                       size_t count, ZuneHDArtistReplaceOutcome *out) {
    ZuneHDArtStatus status = hd_existing_ready(dev), failure = ZUNE_HD_ART_OK;
    if (status != ZUNE_HD_ART_OK) {
        for (size_t i = 0; i < count; i++) {
            hd_rp_note(&out[i].status, out[i].message, status);
            out[i].result.transport_uncertain = dev && dev->hd_transport_uncertain;
        }
        return status;
    }
    HdRpRunJob *jobs = calloc(count, sizeof(*jobs));
    HdRpArtist *artists = NULL; int na = 0;
    HdRpRow *before = NULL, *after = NULL; int bn = 0, an = 0, wrote = 0;
    if (!jobs) {
        zune_set_error("Out of memory running HD artist replacement; nothing was changed");
        for (size_t i = 0; i < count; i++) hd_rp_note(&out[i].status, out[i].message, ZUNE_HD_ART_IO_ERROR);
        return ZUNE_HD_ART_IO_ERROR;
    }
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        j->active = 1;
        if (hd_rp_parse(plans[i], sizes[i], &j->p)) {
            zune_set_error("HD artist replacement plan is damaged or from another version; nothing was changed");
            hd_rp_run_end(j, &out[i], ZUNE_HD_ART_INVALID);
            continue;
        }
        out[i].result.old_handle = j->p.old_handle; out[i].result.planned = j->p.count;
        if (strcmp(dev->serial, j->p.serial) || dev->storage_id != j->p.storage_id) {
            hd_rp_run_end(j, &out[i], hd_rp_refuse("the plan was made for another Zune"));
            continue;
        }
        j->name = hd_read_name(j->p.name_wire, j->p.name_len);
        if (!j->name || !*j->name) {
            zune_set_error("HD artist replacement plan names no artist; nothing was changed");
            hd_rp_run_end(j, &out[i], ZUNE_HD_ART_INVALID);
            continue;
        }
        j->valid = 1;
    }
    for (size_t i = 0; i < count; i++) for (size_t k = i + 1; k < count; k++) {
        if (!jobs[i].valid || !jobs[k].valid) continue;
        const HdRpPlan *a = &jobs[i].p, *b = &jobs[k].p;
        if (a->old_handle == b->old_handle || hd_equal_name(jobs[i].name, jobs[k].name) ||
            !memcmp(a->guid, b->guid, 16) || hd_rp_items_overlap(a, b)) {
            hd_rp_refuse("two plans in one batch cover the same artist, catalog ID or albums");
            if (jobs[i].active) hd_rp_run_end(&jobs[i], &out[i], ZUNE_HD_ART_IDENTITY_CONFLICT);
            if (jobs[k].active) hd_rp_run_end(&jobs[k], &out[k], ZUNE_HD_ART_IDENTITY_CONFLICT);
        }
    }
    int any = 0;
    for (size_t i = 0; i < count; i++) any |= jobs[i].active;
    if (!any) goto done;
    if (hd_rp_list(dev, &artists, &na)) { failure = hd_rp_run_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        if (!j->active) continue;
        status = hd_rp_artists(dev, &j->p, j->name, artists, na, &j->old_present, &j->replacement);
        if (status == ZUNE_HD_ART_IO_ERROR || status == ZUNE_HD_ART_CANCELLED) { failure = hd_rp_run_fail(jobs, out, count, status); goto done; }
        if (status != ZUNE_HD_ART_OK) hd_rp_run_end(j, &out[i], status);
    }
    any = 0;
    for (size_t i = 0; i < count; i++) any |= jobs[i].active;
    if (!any) goto done;
    if (hd_rp_scan(dev, &before, &bn)) { failure = hd_rp_run_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        if (!j->active) continue;
        status = hd_rp_check(dev, &j->p, before, bn, j->old_present, j->replacement);
        if (status == ZUNE_HD_ART_IO_ERROR || status == ZUNE_HD_ART_CANCELLED) { failure = hd_rp_run_fail(jobs, out, count, status); goto done; }
        if (status != ZUNE_HD_ART_OK) hd_rp_run_end(j, &out[i], status);
    }
    /* Writes, one artist after another. Any failure stops the whole batch:
     * what was written is checked again by the next run. */
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        if (!j->active) continue;
        ZuneHDArtistReplaceResult *r = &out[i].result;
        status = ZUNE_HD_ART_OK;
        if (!j->replacement) {
            ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "replace: creating a new entry for artist %u (%u albums and songs)", j->p.old_handle, j->p.count);
            wrote = 1;
            status = hd_rp_create(dev, &j->p, r);
            if (status == ZUNE_HD_ART_OK) j->replacement = j->created = r->new_handle;
        }
        if (status == ZUNE_HD_ART_OK) r->new_handle = j->replacement;
        for (uint32_t k = 0; status == ZUNE_HD_ART_OK && k < j->p.count; k++) {
            const HdRpRow *row = hd_rp_find(before, bn, j->p.items[k].handle);
            if (row->artist == j->replacement) { r->already_moved++; continue; }
            wrote = 1;
            status = hd_rp_move(dev, row->handle, j->p.old_handle, j->replacement, r);
            if (status == ZUNE_HD_ART_OK) r->moved++;
        }
        if (status != ZUNE_HD_ART_OK) {
            if (status == ZUNE_HD_ART_IO_ERROR && hd_art_stopped(dev)) status = ZUNE_HD_ART_CANCELLED;
            hd_rp_run_end(j, &out[i], status);
            char why[ZUNE_HD_ART_MESSAGE_MAX];
            snprintf(why, sizeof(why), "%s", out[i].message);
            zune_set_error("HD artist replacement stopped before this artist was finished: another artist in the batch did not complete; run the plans again");
            hd_rp_run_fail(jobs, out, count, status == ZUNE_HD_ART_CANCELLED ? ZUNE_HD_ART_CANCELLED : ZUNE_HD_ART_IO_ERROR);
            zune_set_error("%s", why);
            failure = status;
            goto done;
        }
    }
    const HdRpRow *rows = before; int rn = bn;
    if (wrote) {
        if (hd_rp_scan(dev, &after, &an)) { failure = hd_rp_run_fail(jobs, out, count, hd_existing_failure(dev)); goto done; }
        if (!hd_rp_unchanged(jobs, count, before, bn, after, an)) {
            zune_set_error("HD artist replacement stopped: objects other than the planned albums and songs changed during the repair; run the plan again after reconnecting");
            hd_rp_run_fail(jobs, out, count, ZUNE_HD_ART_IDENTITY_CONFLICT);
            goto done;
        }
        rows = after; rn = an;
        for (size_t i = 0; i < count; i++) {
            HdRpRunJob *j = &jobs[i];
            if (!j->active) continue;
            j->old_present = hd_rp_find(after, an, j->p.old_handle) != NULL;
            status = hd_rp_check(dev, &j->p, after, an, j->old_present, j->replacement);
            if (status == ZUNE_HD_ART_IO_ERROR || status == ZUNE_HD_ART_CANCELLED) { failure = hd_rp_run_fail(jobs, out, count, status); goto done; }
            if (status != ZUNE_HD_ART_OK) hd_rp_run_end(j, &out[i], status);
        }
    }
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        if (!j->active) continue;
        ZuneHDArtistReplaceResult *r = &out[i].result;
        int moved = 1;
        for (uint32_t k = 0; k < j->p.count && moved; k++)
            moved = hd_rp_find(rows, rn, j->p.items[k].handle)->artist == j->replacement;
        if (!moved) { hd_rp_run_end(j, &out[i], hd_rp_refuse("an album or song did not read back the new artist")); continue; }
        r->complete = 1;
        out[i].status = ZUNE_HD_ART_OK; out[i].message[0] = '\0';
        j->active = 0;
        ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "replace: artist %u -> %u, %u moved, %u already moved, old entry %s",
             j->p.old_handle, j->replacement, r->moved, r->already_moved, j->old_present ? "still present" : "gone");
    }
done:
    for (size_t i = 0; i < count; i++) {
        HdRpRunJob *j = &jobs[i];
        ZuneHDArtistReplaceResult *r = &out[i].result;
        if (j->valid) r->old_present = j->old_present;
        r->transport_uncertain |= dev->hd_transport_uncertain;
        if (out[i].status == ZUNE_HD_ART_IO_ERROR && hd_art_stopped(dev)) out[i].status = ZUNE_HD_ART_CANCELLED;
        free(j->name); hd_rp_free(&j->p);
    }
    free(jobs); free(before); free(after); hd_rp_free_artists(artists, na);
    if (failure == ZUNE_HD_ART_IO_ERROR && hd_art_stopped(dev)) failure = ZUNE_HD_ART_CANCELLED;
    if (failure != ZUNE_HD_ART_OK) return failure;
    for (size_t i = 0; i < count; i++) if (out[i].status != ZUNE_HD_ART_OK) return ZUNE_HD_ART_PARTIAL;
    return ZUNE_HD_ART_OK;
}

#endif
