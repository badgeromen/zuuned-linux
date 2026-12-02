/* HD artist identity on the per-connection artist index, and the strict album
 * list's handling of nameless albums (2026-11-14). Real hd_artwork.c over an
 * in-memory Zune HD that counts every transaction. No USB.
 *
 * Built with -DMEASURE_BEFORE -DHD_ARTWORK_SOURCE='"older hd_artwork.c"' it
 * only runs the counting scenarios and prints their counts. */
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#ifndef HD_ARTWORK_SOURCE
#define HD_ARTWORK_SOURCE "../src/hd_artwork.c"
#endif
#include HD_ARTWORK_SOURCE

static unsigned checks, failures;
static char error_text[512];
void zune_set_error(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(error_text, sizeof(error_text), fmt, ap); va_end(ap); }
void zune_clear_error(void) { error_text[0] = 0; }
const char *zune_get_error(void) { return error_text; }
static void check(int ok, const char *what) {
    ++checks;
    if (!ok) ++failures;
    printf("%s: %s%s%s\n", ok ? "PASS" : "FAIL", what, ok ? "" : " -- ", ok ? "" : error_text);
}

/* ---- In-memory Zune HD ---- */

#define MAX_OBJECTS 2048
typedef struct {
    uint32_t handle, parent; uint16_t format;
    uint8_t name[520]; uint32_t name_size;       /* Name (artist or album) */
    uint8_t artist[520]; uint32_t artist_size;   /* Artist (albums) */
    uint8_t filename[520]; uint32_t filename_size;
    uint8_t pid[16], da99[16], da97[16];
    uint32_t refs[2]; int ref_count;
} Object;
static Object objects[MAX_OBJECTS];
static int object_count;
static uint32_t next_handle;
static unsigned artist_lists, other_lists, name_reads, catalog_reads, other_reads, descriptor_reads;
static unsigned creates, commits, sets, reindexes, reference_reads;
/* Faults: a property of one object refused (0x2009) or lost (I/O). */
static uint32_t fail_handle; static uint16_t fail_prop; static int fail_io;
static int references_fail;

static void reset_device(void) {
    object_count = 0; next_handle = 0x08000100u;
    artist_lists = other_lists = name_reads = catalog_reads = other_reads = descriptor_reads = 0;
    creates = commits = sets = reindexes = reference_reads = 0;
    fail_handle = 0; fail_prop = 0; fail_io = 0; references_fail = 0;
}
static unsigned transactions(void) {
    return artist_lists + other_lists + name_reads + catalog_reads + other_reads + descriptor_reads +
           creates + commits + sets + reindexes + reference_reads;
}
static Object *find_object(uint32_t handle) {
    for (int i = 0; i < object_count; i++) if (objects[i].handle == handle) return &objects[i];
    return NULL;
}
static void wire(const char *text, uint8_t *out, uint32_t *size) {
    size_t n = 0;
    assert(!hd_name_wire(text, out, &n));
    *size = (uint32_t)n;
}
static void catalog_text(unsigned i, char out[37]) {
    snprintf(out, 37, "%08x-0000-4000-8000-%012x", 0x5eed0000u + i, i + 1);
}
static Object *add_object(uint16_t format, const char *name) {
    Object *o = &objects[object_count++];
    memset(o, 0, sizeof(*o));
    o->handle = next_handle++; o->format = format; o->parent = 0;
    if (name) wire(name, o->name, &o->name_size);
    char file[300];
    snprintf(file, sizeof(file), "%s.art", name ? name : "");
    wire(file, o->filename, &o->filename_size);
    o->pid[0] = (uint8_t)o->handle; o->pid[1] = (uint8_t)(o->handle >> 8); o->pid[15] = 0x77;
    return o;
}
static Object *add_artist(const char *name, const char *catalog) {
    Object *o = add_object(MTP_OFC_AbstractArtist, name);
    if (catalog) assert(!hd_guid(catalog, o->da97));
    return o;
}

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* One property value; 0 or -1 with the response code set. */
static int serve_prop(ptp_session_t *s, uint32_t handle, uint16_t prop, uint8_t **data, uint32_t *size) {
    *data = NULL; *size = 0;
    if (prop == MTP_OPC_Name) ++name_reads;
    else if (prop == 0xda97) ++catalog_reads;
    else ++other_reads;
    s->last_response = PTP_RC_OK;
    if (fail_handle == handle && fail_prop == prop) {
        s->last_response = fail_io ? PTP_ERROR_IO : 0x2009;
        return -1;
    }
    Object *o = find_object(handle);
    if (!o) { s->last_response = 0x2009; return -1; }
    uint8_t value[520]; uint32_t n = 0;
    switch (prop) {
    case MTP_OPC_Name: memcpy(value, o->name, o->name_size); n = o->name_size; break;
    case MTP_OPC_Artist: memcpy(value, o->artist, o->artist_size); n = o->artist_size; break;
    case MTP_OPC_ObjectFileName: memcpy(value, o->filename, o->filename_size); n = o->filename_size; break;
    case 0xdc41: memcpy(value, o->pid, 16); n = 16; break;
    case 0xda99: memcpy(value, o->da99, 16); n = 16; break;
    case 0xda97: memcpy(value, o->da97, 16); n = 16; break;
    case MTP_OPC_ObjectFormat: value[0] = (uint8_t)o->format; value[1] = (uint8_t)(o->format >> 8); n = 2; break;
    case MTP_OPC_StorageID: put32(value, 123); n = 4; break;
    case MTP_OPC_ParentObject: put32(value, o->parent); n = 4; break;
    default: s->last_response = 0xa801; return -1;
    }
    if (n) { *data = malloc(n); memcpy(*data, value, n); *size = n; }
    return 0;
}

int mtp_get_object_handles(ptp_session_t *s, uint32_t storage, uint32_t format, uint32_t parent,
                           uint32_t **ids, int *count) {
    (void)storage; (void)parent;
    if (format == MTP_OFC_AbstractArtist) ++artist_lists; else ++other_lists;
    s->last_response = PTP_RC_OK;
    int n = 0;
    *ids = malloc(sizeof(uint32_t) * (MAX_OBJECTS + 1));
    for (int i = 0; i < object_count; i++)
        if (objects[i].format == format) (*ids)[n++] = objects[i].handle;
    *count = n;
    return 0;
}
int mtp_get_object_prop_value(ptp_session_t *s, uint32_t handle, uint16_t prop, uint8_t **data, uint32_t *size) {
    return serve_prop(s, handle, prop, data, size);
}
int mtp_get_object_references(ptp_session_t *s, uint32_t id, uint32_t **refs, int *count) {
    ++reference_reads;
    Object *o = find_object(id);
    *refs = NULL; *count = 0;
    if (references_fail || !o) { s->last_response = 0x2002; return -1; }
    if (o->ref_count) { *refs = malloc(sizeof(uint32_t) * (size_t)o->ref_count); memcpy(*refs, o->refs, sizeof(uint32_t) * (size_t)o->ref_count); }
    *count = o->ref_count;
    return 0;
}
void zune_free_albums(ZuneAlbumObject *albums, int n) {
    if (!albums) return;
    for (int i = 0; i < n; i++) { free(albums[i].name); free(albums[i].artist); free(albums[i].track_ids); }
    free(albums);
}
int mtp_send_object(ptp_session_t *s, const uint8_t *bytes, uint32_t size) {
    (void)bytes; (void)size; ++commits; s->last_response = PTP_RC_OK; return 0;
}
/* The created artist from a SendObjectPropList dataset (UINT8, STR, UINT128). */
static void create_from(const uint8_t *d, uint64_t n, uint32_t parent, Object *o) {
    uint32_t count = d[0] | d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
    uint64_t at = 4;
    for (uint32_t i = 0; i < count; i++) {
        assert(at + 8 <= n);
        uint16_t prop = (uint16_t)(d[at + 4] | d[at + 5] << 8), type = (uint16_t)(d[at + 6] | d[at + 7] << 8);
        at += 8;
        uint64_t bytes = type == PTP_DTC_UINT8 ? 1 : type == 0x000a ? 16 : 1 + 2 * (uint64_t)d[at];
        assert(at + bytes <= n);
        if (prop == MTP_OPC_Name) { memcpy(o->name, d + at, bytes); o->name_size = (uint32_t)bytes; }
        if (prop == MTP_OPC_ObjectFileName) { memcpy(o->filename, d + at, bytes); o->filename_size = (uint32_t)bytes; }
        if (prop == 0xda97) memcpy(o->da97, d + at, 16);
        at += bytes;
    }
    o->parent = parent;
}
int ptp_transaction(ptp_session_t *s, uint16_t op, uint32_t *params, int count, uint16_t flags,
                    uint8_t *send, uint64_t send_len, uint8_t **data, uint32_t *data_len,
                    uint16_t *response, uint32_t *reply, int *reply_count) {
    (void)count; (void)flags;
    int rc = 0;
    s->last_response = PTP_RC_OK;
    if (op == MTP_OC_GetObjectPropValue) {
        rc = serve_prop(s, params[0], (uint16_t)params[1], data, data_len);
    } else if (op == MTP_OC_GetObjectPropDesc) {
        ++descriptor_reads;
        assert(params[0] == 0xda97 && params[1] == MTP_OFC_AbstractArtist);
        *data = calloc(1, 26); (*data)[0] = 0x97; (*data)[1] = 0xda; (*data)[2] = 0x0a; (*data)[4] = 1;
        *data_len = 26;
    } else if (op == MTP_OC_SendObjectPropList) {
        ++creates;
        Object *o = add_object(MTP_OFC_AbstractArtist, NULL);
        create_from(send, send_len, params[1], o);
        reply[0] = params[0]; reply[1] = params[1]; reply[2] = o->handle; *reply_count = 3;
    } else if (op == MTP_OC_SetObjectPropValue) {
        ++sets;
        Object *o = find_object(params[0]);
        assert(o && params[1] == 0xda97 && send_len == 16);
        memcpy(o->da97, send, 16);
    } else if (op == 0x9108) {
        ++reindexes;
        if (reply_count) *reply_count = 0;
    } else {
        assert(!"unexpected PTP operation");
    }
    if (response) *response = s->last_response;
    return rc;
}

static ZuneDevice device(void) {
    ZuneDevice d; memset(&d, 0, sizeof(d));
    d.device_family = ZUNE_FAMILY_PAVO; d.mtpz_authenticated = 1; d.storage_id = 123; d.serial = "serial";
    return d;
}
static void renew(ZuneDevice *d) {
#ifndef MEASURE_BEFORE
    artist_index_drop(d);
#endif
    *d = device();
}

/* ---- Counting scenarios (also run against an older hd_artwork.c) ---- */

#define ARTISTS 500
static char names[ARTISTS][32], catalogs[ARTISTS][37];

static void populate(int bound) {
    reset_device();
    for (unsigned i = 0; i < ARTISTS; i++) {
        snprintf(names[i], sizeof(names[i]), "Artist %03u", i);
        catalog_text(i, catalogs[i]);
        add_artist(names[i], bound ? catalogs[i] : NULL);
    }
}

/* Artists that already carry their catalog IDs, as after earlier syncs. */
static void inspect_all(ZuneDevice *d, unsigned *ok) {
    renew(d); populate(1);
    *ok = 0;
    for (unsigned i = 0; i < ARTISTS; i++) {
        ZuneHDArtistSnapshot snap;
        *ok += zune_hd_art_inspect_artist(d, names[i], &snap) == ZUNE_HD_ART_OK && snap.handle == objects[i].handle;
    }
}
static void ensure_all(ZuneDevice *d, unsigned *ok) {
    renew(d); populate(1);
    *ok = 0;
    for (unsigned i = 0; i < ARTISTS; i++) {
        ZuneHDArtistResult r;
        *ok += zune_hd_art_ensure_artist(d, names[i], catalogs[i], &r) == ZUNE_HD_ART_OK && r.handle == objects[i].handle;
    }
}
/* New artists the app's way: inspect (absent), ensure (create), inspect. */
static void create_all(ZuneDevice *d, unsigned *ok) {
    renew(d); reset_device();
    *ok = 0;
    for (unsigned i = 0; i < ARTISTS; i++) {
        snprintf(names[i], sizeof(names[i]), "Artist %03u", i);
        catalog_text(i, catalogs[i]);
        ZuneHDArtistSnapshot snap; ZuneHDArtistResult r;
        int absent = zune_hd_art_inspect_artist(d, names[i], &snap) == ZUNE_HD_ART_OK && !snap.handle;
        int made = zune_hd_art_ensure_artist(d, names[i], catalogs[i], &r) == ZUNE_HD_ART_OK && r.created;
        int seen = zune_hd_art_inspect_artist(d, names[i], &snap) == ZUNE_HD_ART_OK && snap.handle == r.handle;
        *ok += absent && made && seen;
    }
}

int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    ZuneDevice d = device();
    unsigned ok;
#ifdef MEASURE_BEFORE
    const char *label = "before";
#else
    const char *label = "after";
#endif
    inspect_all(&d, &ok);
    printf("%s: inspect x%d: %u ok, %u transactions (%u name, %u catalog reads)\n",
           label, ARTISTS, ok, transactions(), name_reads, catalog_reads);
#ifndef MEASURE_BEFORE
    check(ok == ARTISTS, "500 bound artists are each inspected");
    /* Per call: two handle listings, and the artist's own eight-property
     * identity read; the inventory itself is read once. */
    check(artist_lists == 2 * ARTISTS && name_reads == 2 * ARTISTS && catalog_reads == 2 * ARTISTS &&
          transactions() == 12 * ARTISTS, "500 inspections read every name and catalog ID once");
#endif
    ensure_all(&d, &ok);
    printf("%s: ensure x%d (existing): %u ok, %u transactions (%u name, %u catalog reads)\n",
           label, ARTISTS, ok, transactions(), name_reads, catalog_reads);
#ifndef MEASURE_BEFORE
    check(ok == ARTISTS && !creates, "500 bound artists are each reused by ensure");
    check(artist_lists == ARTISTS && name_reads == 2 * ARTISTS && catalog_reads == 2 * ARTISTS &&
          transactions() == 5 * ARTISTS, "500 ensures: one listing and the artist's own name and ID per call");
#endif
    create_all(&d, &ok);
    printf("%s: inspect+ensure+inspect x%d (new): %u ok, %u transactions (%u name, %u catalog reads)\n",
           label, ARTISTS, ok, transactions(), name_reads, catalog_reads);
#ifndef MEASURE_BEFORE
    check(ok == ARTISTS && creates == ARTISTS, "500 new artists: absent, created, then found");
    check(transactions() <= 25 * ARTISTS, "creating 500 artists stays linear");

    /* An index read without catalog IDs (zune_forge_artist's) only needs them added. */
    renew(&d); populate(1);
    int status = 0, reused = 0;
    check(artist_index_get(&d, 0, &status, &reused) && name_reads == ARTISTS && !catalog_reads,
          "a names-only index reads no catalog IDs");
    ZuneHDArtistSnapshot snap;
    unsigned names_before = name_reads;
    check(zune_hd_art_inspect_artist(&d, names[7], &snap) == ZUNE_HD_ART_OK && snap.handle == objects[7].handle &&
          catalog_reads == ARTISTS + 1 && name_reads == names_before + 1,
          "the HD lookup adds catalog IDs to it without reading names again");

    /* A checked re-index drops it. */
    ZuneHDReindexResult reindex;
    check(zune_hd_art_reindex(&d, &reindex) == ZUNE_HD_ART_OK && !d.artist_index, "a re-index drops the index");
    names_before = name_reads;
    zune_hd_art_inspect_artist(&d, names[7], &snap);
    check(name_reads == names_before + ARTISTS + 1, "the next lookup reads every artist again");

    /* Firmware changes the index cannot see coming. */
    ZuneHDArtistResult r;
    renew(&d); reset_device();
    add_artist("Alpha", "11111111-0000-4000-8000-000000000001");
    Object *beta = add_artist("Beta", "11111111-0000-4000-8000-000000000002");
    check(zune_hd_art_ensure_artist(&d, "Beta", "11111111-0000-4000-8000-000000000002", &r) == ZUNE_HD_ART_OK &&
          r.handle == beta->handle, "a bound artist is found");
    add_artist("BETA", "11111111-0000-4000-8000-000000000002");
    check(zune_hd_art_ensure_artist(&d, "Beta", "11111111-0000-4000-8000-000000000002", &r) ==
          ZUNE_HD_ART_IDENTITY_CONFLICT && !creates && !r.write_attempted,
          "a same-named artist that appeared since is seen: ambiguous, no write");
    object_count--;
    add_artist("Gamma", "11111111-0000-4000-8000-000000000009");
    check(zune_hd_art_ensure_artist(&d, "Delta", "11111111-0000-4000-8000-000000000009", &r) ==
          ZUNE_HD_ART_IDENTITY_CONFLICT && !creates, "a catalog ID taken since by another artist is seen: no creation");
    /* A change in place to the artist itself: the live read disagrees with
     * the index, which is read again, and the old answer stands. */
    beta->da97[15] ^= 1;
    names_before = name_reads;
    check(zune_hd_art_ensure_artist(&d, "Beta", "11111111-0000-4000-8000-000000000002", &r) ==
          ZUNE_HD_ART_IDENTITY_CONFLICT && !creates && name_reads == names_before + 1 + 3,
          "a catalog ID changed in place is caught by the live read: index read again, conflict, no write");
    beta->da97[15] ^= 1;
    artist_index_drop(&d);
    check(zune_hd_art_inspect_artist(&d, "Beta", &snap) == ZUNE_HD_ART_OK && snap.handle == beta->handle,
          "inspect finds the artist (index read afresh)");
    wire("Bravo", beta->name, &beta->name_size);
    names_before = name_reads;
    check(zune_hd_art_inspect_artist(&d, "Beta", &snap) == ZUNE_HD_ART_OK && !snap.handle &&
          name_reads == names_before + 1 + 3,
          "a rename in place is caught by the live read: index read again, the artist is absent");

    /* Creation keeps the new artist in the index. */
    renew(&d); reset_device();
    add_artist("Alpha", "11111111-0000-4000-8000-000000000001");
    check(zune_hd_art_ensure_artist(&d, "New", "22222222-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_OK &&
          r.created && d.artist_index && d.artist_index->count == 2, "a created artist joins the index");
    names_before = name_reads;
    check(zune_hd_art_ensure_artist(&d, "New", "22222222-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_OK &&
          !r.created && name_reads == names_before + 1, "and is reused without reading the others");

    /* Enrollment writes a catalog ID: the index goes. */
    renew(&d); reset_device();
    add_artist("Zero", NULL);
    ZuneHDArtistSnapshot zero;
    check(zune_hd_art_inspect_artist(&d, "Zero", &zero) == ZUNE_HD_ART_OK && zero.handle && d.artist_index,
          "an unbound artist is inspected");
    check(zune_hd_art_enroll_artist(&d, &zero, "33333333-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_OK &&
          sets == 1 && !d.artist_index, "enrollment drops the index");
    check(zune_hd_art_ensure_artist(&d, "Zero", "33333333-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_OK &&
          !r.created, "the enrolled catalog ID is read afresh");

    /* Failures keep nothing, and say whether framing is in doubt. */
    renew(&d); reset_device();
    add_artist("Alpha", "11111111-0000-4000-8000-000000000001");
    Object *second = add_artist("Beta", "11111111-0000-4000-8000-000000000002");
    fail_handle = second->handle; fail_prop = 0xda97;
    check(zune_hd_art_ensure_artist(&d, "New", "22222222-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_IO_ERROR &&
          !creates && !d.artist_index && !r.transport_uncertain && !d.hd_transport_uncertain,
          "a refused catalog read stops creation, keeps no index, framing intact");
    fail_io = 1;
    check(zune_hd_art_inspect_artist(&d, "Alpha", &snap) == ZUNE_HD_ART_IO_ERROR && !d.artist_index &&
          d.hd_transport_uncertain, "a lost catalog read marks the transport uncertain");
    renew(&d); fail_handle = 0; fail_io = 0;
    second->name_size = 1; second->name[0] = 0;   /* an artist with an empty name */
    check(zune_hd_art_ensure_artist(&d, "New", "22222222-0000-4000-8000-000000000001", &r) == ZUNE_HD_ART_IO_ERROR &&
          !creates && !d.artist_index, "an empty-named artist still stops HD creation (unchanged)");

    /* The strict album list leaves out albums it cannot identify. */
    renew(&d); reset_device();
    const char *album_names[6] = { "First", "", "Third", "Fourth", NULL, "Sixth" };
    const char *album_artists[6] = { "Owner", "Owner", "", "Owner", "Owner", "Owner" };
    for (int i = 0; i < 6; i++) {
        Object *o = add_object(MTP_OFC_AbstractAudioAlbum, album_names[i] ? album_names[i] : "x");
        if (!album_names[i]) { o->name[0] = 5; o->name_size = 3; }   /* undecodable */
        wire(album_artists[i], o->artist, &o->artist_size);
        o->refs[0] = 0x01000001u + (uint32_t)i; o->ref_count = 1;
    }
    objects[3].name_size = 0;   /* "Fourth": no bytes at all */
    ZuneAlbumObject *albums = NULL; int album_count = 0;
    check(!zune_get_albums_checked(&d, &albums, &album_count) && album_count == 2 &&
          albums[0].album_id == objects[0].handle && !strcmp(albums[0].name, "First") && albums[0].track_count == 1 &&
          albums[1].album_id == objects[5].handle && !strcmp(albums[1].artist, "Owner") &&
          albums[1].track_ids[0] == 0x01000006u && reference_reads == 2,
          "albums with an empty or undecodable name or artist are left out, the rest complete");
    zune_free_albums(albums, album_count);
    fail_handle = objects[0].handle; fail_prop = MTP_OPC_Name;
    check(zune_get_albums_checked(&d, &albums, &album_count) == ZUNE_BLOWN && !albums && !album_count,
          "a refused name read still fails the whole list");
    fail_handle = 0; references_fail = 1;
    check(zune_get_albums_checked(&d, &albums, &album_count) == ZUNE_BLOWN && !albums && !album_count,
          "unreadable references still fail the whole list");
    references_fail = 0;
    object_count = 0;
    add_object(MTP_OFC_AbstractAudioAlbum, "")->ref_count = 0;
    check(!zune_get_albums_checked(&d, &albums, &album_count) && !albums && !album_count,
          "a list of only unidentifiable albums is empty, not a failure");

    artist_index_drop(&d);
    printf("HD artist index: %u checks, %u failures; no USB\n", checks, failures);
    return failures ? 1 : 0;
#else
    return 0;
#endif
}
