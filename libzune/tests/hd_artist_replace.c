/* HD artist replacement against an in-memory Zune HD, no USB. The connection
 * is cut at every device command of a run in turn (with and without the cut
 * command taking effect); after a reconnect the next run must end in exactly
 * the state of an uninterrupted repair. Every refusal must happen before the
 * first write. No command may delete, upload or change anything but DAB9. */
#include "../src/hd_artwork.c"
#include <stdarg.h>
#include <assert.h>

#define ART_A 0x08000010u   /* the artist being repaired */
#define ART_B 0x08000011u
#define FOLDER 0x01000001u
#define AL1 0x06000001u
#define AL2 0x06000002u
#define AL3 0x06000003u
#define S1 0x01000101u
#define S2 0x01000102u
#define S3 0x01000103u
#define S4 0x01000104u
#define S5 0x01000105u
#define PHOTO 0x01000201u
#define LIST 0x01000301u
#define VIDEO 0x01000401u
#define MAX_OBJ 32

typedef struct {
    int present; uint32_t handle, parent, artist, storage; uint16_t format;
    uint8_t pid[16], da99[16], da97[16];
    uint8_t name[511], filename[511]; uint16_t name_len, filename_len;
    uint64_t size; uint32_t refs[16]; int ref_count;
} Obj;

static ZuneDevice device;
static Obj objs[MAX_OBJ]; static int nobj;
static uint32_t next_handle;
static unsigned checks, ops, writes, creates, commits, scans;
static unsigned fail_at, fail_applies, dead, refuse_write_at, cancel_at;
static void (*after_write)(void);
static char error_text[512];
static const char *GUID = "7bcdd03e-5c07-41f6-be29-8f6c2ee49294";
static const char *GUID_B = "11223344-1122-3344-5566-778899aabbcc";

void zune_set_error(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(error_text, sizeof(error_text), fmt, ap); va_end(ap); }
void zune_clear_error(void) { error_text[0] = 0; }
const char *zune_get_error(void) { return error_text; }
void zune_free_albums(ZuneAlbumObject *albums, int n) {
    if (albums) { for (int i = 0; i < n; i++) { free(albums[i].name); free(albums[i].artist); free(albums[i].track_ids); } free(albums); }
}
static void check(int ok, const char *label) {
    if (!ok) { fprintf(stderr, "FAIL %s (error: %s)\n", label, error_text); exit(1); }
    ++checks;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
static void wire(uint8_t *p, uint16_t *n, const char *text) {
    size_t count = strlen(text); *n = (uint16_t)(3 + 2 * count); p[0] = (uint8_t)(count + 1);
    for (size_t i = 0; i < count; i++) put16(p + 1 + 2 * i, (unsigned char)text[i]);
    put16(p + 1 + 2 * count, 0);
}
static Obj *find(uint32_t handle) {
    for (int i = 0; i < nobj; i++) if (objs[i].present && objs[i].handle == handle) return &objs[i];
    return NULL;
}
static int has_artist(uint16_t format) {
    return format == MTP_OFC_MP3 || format == MTP_OFC_WMA || format == MTP_OFC_AbstractAudioAlbum || format == MTP_OFC_WMV;
}
static Obj *add(uint32_t handle, uint16_t format, uint32_t parent, uint32_t artist, const char *name) {
    Obj *o = &objs[nobj++]; memset(o, 0, sizeof(*o));
    o->present = 1; o->handle = handle; o->format = format; o->parent = parent; o->artist = artist;
    o->storage = 0x10001; o->pid[0] = (uint8_t)handle; o->pid[1] = (uint8_t)(handle >> 24); o->pid[15] = 0x5a;
    wire(o->name, &o->name_len, name); wire(o->filename, &o->filename_len, name);
    o->size = format == MTP_OFC_MP3 || format == MTP_OFC_WMA ? 4000000u + handle % 97 : 0;
    return o;
}
static void fixture(void) {
    memset(&device, 0, sizeof(device)); nobj = 0; next_handle = 0x08000100u;
    device.device_family = ZUNE_FAMILY_PAVO; device.mtpz_authenticated = 1;
    device.storage_id = 0x10001; device.serial = "TEST-HD";
    ops = writes = creates = commits = fail_at = fail_applies = dead = refuse_write_at = cancel_at = 0;
    after_write = NULL; error_text[0] = 0;
    Obj *a = add(ART_A, MTP_OFC_AbstractArtist, 0, 0, "Halestorm"); wire(a->filename, &a->filename_len, "Halestorm.art"); a->da99[0] = 0x72;
    Obj *b = add(ART_B, MTP_OFC_AbstractArtist, 0, 0, "Other"); memset(b->da97, 0x33, 16);
    add(FOLDER, MTP_OFC_Association, 0, 0, "Music");
    add(S1, MTP_OFC_MP3, FOLDER, ART_A, "one"); add(S2, MTP_OFC_MP3, FOLDER, ART_A, "two");
    add(S3, MTP_OFC_WMA, FOLDER, ART_A, "three"); add(S4, MTP_OFC_MP3, FOLDER, ART_A, "four");
    add(S5, MTP_OFC_MP3, FOLDER, ART_B, "five");
    Obj *al = add(AL1, MTP_OFC_AbstractAudioAlbum, 0, ART_A, "First"); al->refs[0] = S1; al->refs[1] = S2; al->refs[2] = S3; al->ref_count = 3;
    al = add(AL2, MTP_OFC_AbstractAudioAlbum, 0, ART_A, "Second"); al->refs[0] = S4; al->ref_count = 1;
    al = add(AL3, MTP_OFC_AbstractAudioAlbum, 0, ART_B, "Third"); al->refs[0] = S5; al->ref_count = 1;
    add(PHOTO, MTP_OFC_JPEG, FOLDER, 0, "photo");
    Obj *l = add(LIST, MTP_OFC_AbstractAudioVideoPlaylist, 0, 0, "mix"); l->refs[0] = S1; l->refs[1] = S5; l->ref_count = 2;
}
/* Reconnect; the firmware may prune an artist entry nothing refers to. */
static void reconnect(int prune) {
    dead = 0; device.hd_transport_uncertain = 0; device.cancel_requested = 0;
    fail_at = refuse_write_at = cancel_at = 0; after_write = NULL;
    if (!prune) return;
    Obj *a = find(ART_A); int used = 0;
    for (int i = 0; i < nobj; i++) if (objs[i].present && has_artist(objs[i].format) && objs[i].artist == ART_A) used = 1;
    if (a && !used) a->present = 0;
}
/* Every fake device command passes here: count it, cut the connection. */
static int op(ptp_session_t *s, int *applies) {
    ++ops; *applies = 1;
    if (cancel_at && ops == cancel_at) device.cancel_requested = 1;
    if (dead || (fail_at && ops == fail_at)) {
        *applies = !dead && fail_applies;
        dead = 1; s->last_response = PTP_ERROR_IO;
        return -1;
    }
    s->last_response = PTP_RC_OK;
    return 0;
}
int mtp_get_object_handles(ptp_session_t *s, uint32_t storage, uint32_t format, uint32_t parent, uint32_t **ids, int *count) {
    int applies; *ids = NULL; *count = 0;
    assert(storage == 0x10001 && !parent);
    if (op(s, &applies)) return -1;
    if (!format) ++scans;
    *ids = calloc(MAX_OBJ, 4);
    for (int i = 0; i < nobj; i++) if (objs[i].present && (!format || objs[i].format == format)) (*ids)[(*count)++] = objs[i].handle;
    return 0;
}
static int prop(uint32_t handle, uint16_t code, uint8_t *v, uint32_t *n) {
    Obj *o = find(handle);
    if (!o) return -1;
    switch (code) {
    case MTP_OPC_ObjectFormat: put16(v, o->format); *n = 2; return 0;
    case MTP_OPC_StorageID: put32(v, o->storage); *n = 4; return 0;
    case MTP_OPC_ParentObject: put32(v, o->parent); *n = 4; return 0;
    case MTP_OPC_ObjectSize: put32(v, (uint32_t)o->size); put32(v + 4, (uint32_t)(o->size >> 32)); *n = 8; return 0;
    case 0xdc41: memcpy(v, o->pid, 16); *n = 16; return 0;
    case 0xdc44: memcpy(v, o->name, o->name_len); *n = o->name_len; return 0;
    case 0xdc07: memcpy(v, o->filename, o->filename_len); *n = o->filename_len; return 0;
    case 0xda99: if (o->format != MTP_OFC_AbstractArtist) return -1; memcpy(v, o->da99, 16); *n = 16; return 0;
    case 0xda97: if (o->format != MTP_OFC_AbstractArtist) return -1; memcpy(v, o->da97, 16); *n = 16; return 0;
    case 0xdab9: if (!has_artist(o->format)) return -1; put32(v, o->artist); *n = 4; return 0;
    default: return -1;
    }
}
int mtp_get_object_prop_value(ptp_session_t *s, uint32_t handle, uint16_t code, uint8_t **data, uint32_t *size) {
    int applies; uint8_t v[1024]; uint32_t n = 0;
    *data = NULL; *size = 0;
    if (op(s, &applies)) return -1;
    if (prop(handle, code, v, &n)) { s->last_response = 0x2009; return -1; }
    *data = malloc(n); memcpy(*data, v, n); *size = n;
    return 0;
}
int mtp_get_object_references(ptp_session_t *s, uint32_t handle, uint32_t **refs, int *count) {
    int applies; *refs = NULL; *count = 0;
    if (op(s, &applies)) return -1;
    Obj *o = find(handle);
    if (!o) { s->last_response = 0x2009; return -1; }
    if (o->ref_count) { *refs = malloc(4 * (size_t)o->ref_count); memcpy(*refs, o->refs, 4 * (size_t)o->ref_count); }
    *count = o->ref_count;
    return 0;
}
int mtp_send_object(ptp_session_t *s, const uint8_t *bytes, uint32_t size) {
    int applies; assert(!bytes && !size);
    if (op(s, &applies)) return -1;
    commits++;
    return 0;
}
static size_t take_string(const uint8_t *p) { return 1 + 2 * (size_t)p[0]; }
int ptp_transaction(ptp_session_t *s, uint16_t code, uint32_t *params, int count, uint16_t flags,
                    uint8_t *send, uint64_t send_len, uint8_t **data, uint32_t *len,
                    uint16_t *response, uint32_t *rparams, int *rcount) {
    int applies;
    assert(code != PTP_OC_DeleteObject && code != 0x100c && code != 0x100d);
    if (data) { *data = NULL; *len = 0; }
    int rc = op(s, &applies);
    *response = s->last_response;
    if (code == MTP_OC_GetObjectPropValue) {
        assert(count == 2 && flags == PTP_DP_GETDATA);
        if (rc) return -1;
        uint8_t v[1024]; uint32_t n = 0;
        if (prop(params[0], (uint16_t)params[1], v, &n)) { *response = s->last_response = 0x2009; return -1; }
        *data = malloc(n); memcpy(*data, v, n); *len = n;
        return 0;
    }
    if (code == MTP_OC_GetObjectPropDesc) {
        assert(params[0] == 0xda97 && params[1] == MTP_OFC_AbstractArtist);
        if (rc) return -1;
        *data = calloc(1, 26); put16(*data, 0xda97); put16(*data + 2, 0xa); (*data)[4] = 1; *len = 26;
        return 0;
    }
    if (code == MTP_OC_GetObjectPropsSupported) {
        if (rc) return -1;
        uint16_t list[3] = {MTP_OPC_ObjectFormat, MTP_OPC_ParentObject, 0xdab9};
        unsigned k = has_artist((uint16_t)params[0]) ? 3 : 2;
        *data = malloc(4 + 2 * k); put32(*data, k);
        for (unsigned i = 0; i < k; i++) put16(*data + 4 + 2 * i, list[i]);
        *len = 4 + 2 * k;
        return 0;
    }
    if (code == MTP_OC_SetObjectPropValue) {
        assert(count == 2 && params[1] == 0xdab9 && send_len == 4 && flags == PTP_DP_SENDDATA);
        Obj *o = find(params[0]);
        assert(o && (o->format == MTP_OFC_MP3 || o->format == MTP_OFC_WMA || o->format == MTP_OFC_AbstractAudioAlbum));
        ++writes;
        if (refuse_write_at && writes == refuse_write_at) { *response = s->last_response = 0x2005; return -1; }
        if (applies) o->artist = hd_art_u32(send);
        if (after_write) after_write();
        return rc ? -1 : 0;
    }
    if (code == MTP_OC_SendObjectPropList) {
        assert(count == 5 && params[0] == 0x10001 && params[2] == MTP_OFC_AbstractArtist && flags == PTP_DP_SENDDATA);
        ++writes;
        uint32_t handle = next_handle;
        if (applies) {
            ++creates;
            Obj *o = &objs[nobj++]; memset(o, 0, sizeof(*o));
            o->present = 1; o->handle = next_handle++; o->format = MTP_OFC_AbstractArtist;
            o->parent = params[1]; o->storage = 0x10001; o->pid[0] = 0xee; o->pid[1] = (uint8_t)o->handle;
            size_t at = 4;
            for (uint32_t i = 0, n = hd_art_u32(send); i < n; i++) {
                uint16_t p = hd_art_u16(send + at + 4), type = hd_art_u16(send + at + 6);
                const uint8_t *v = send + at + 8; size_t size = type == PTP_DTC_STR ? take_string(v) : type == PTP_DTC_UINT8 ? 1 : 16;
                if (p == 0xdc44) { memcpy(o->name, v, size); o->name_len = (uint16_t)size; }
                if (p == 0xdc07) { memcpy(o->filename, v, size); o->filename_len = (uint16_t)size; }
                if (p == 0xda97) memcpy(o->da97, v, 16);
                at += 8 + size;
            }
            assert(at == send_len);
        }
        if (rc) return -1;
        rparams[0] = 0x10001; rparams[1] = params[1]; rparams[2] = handle; *rcount = 3;
        return 0;
    }
    assert(!"unexpected device command");
    return -1;
}

/* ---- helpers ---- */

static uint8_t *plan; static size_t plan_size;
static ZuneHDArtStatus make_plan(const char *name, const char *guid) {
    ZuneHDArtistPlanSummary s;
    zune_hd_art_free_plan(plan); plan = NULL; plan_size = 0;
    return zune_hd_art_replace_plan(&device, name, guid, &plan, &plan_size, &s);
}
static ZuneHDArtStatus run(ZuneHDArtistReplaceResult *r) { return zune_hd_art_replace_run(&device, plan, plan_size, r); }
static Obj saved[MAX_OBJ]; static int saved_n;
static void save(void) { memcpy(saved, objs, sizeof(objs)); saved_n = nobj; writes = 0; }
static int same_as_saved(void) { return nobj == saved_n && !memcmp(saved, objs, sizeof(objs)); }
static void refused_before_writes(ZuneHDArtStatus status, ZuneHDArtStatus want, const char *label) {
    check(status == want && !writes && same_as_saved(), label);
}

static Obj reference[MAX_OBJ]; static int reference_n;

static void test_clean(void) {
    ZuneHDArtistPlanSummary s; ZuneHDArtistReplaceResult r;
    fixture(); save();
    check(zune_hd_art_replace_plan(&device, "Halestorm", GUID, &plan, &plan_size, &s) == ZUNE_HD_ART_OK, "plan succeeds");
    check(s.artist_handle == ART_A && s.albums == 2 && s.songs == 4 && !writes && same_as_saved(), "plan counts 2 albums, 4 songs and writes nothing");
    ZuneHDArtistPlanSummary again;
    check(zune_hd_art_read_plan(plan, plan_size, &again) == ZUNE_HD_ART_OK && !memcmp(&s, &again, sizeof(s)), "saved plan reads back offline");
    check(run(&r) == ZUNE_HD_ART_OK && r.complete && r.created && r.moved == 6 && !r.already_moved &&
          r.old_present && r.new_handle == 0x08000100u && !r.transport_uncertain, "run creates the entry and moves all six");
    check(creates == 1 && commits == 1 && writes == 7, "one creation and six reference writes, nothing else");
    Obj *n = find(r.new_handle);
    check(n && n->name_len == objs[0].name_len && !memcmp(n->name, objs[0].name, n->name_len) &&
          !memcmp(n->filename, objs[0].filename, n->filename_len) && n->parent == 0, "new entry copies the exact name, filename and parent");
    for (int i = 0; i < nobj; i++) {
        Obj *o = &objs[i]; const Obj *was = i < saved_n ? &saved[i] : NULL;
        if (!was) continue;
        Obj expect = *was;
        if (has_artist(was->format) && was->artist == ART_A) expect.artist = r.new_handle;
        check(!memcmp(&expect, o, sizeof(*o)), "every other property of every object unchanged");
    }
    unsigned before = writes;
    check(run(&r) == ZUNE_HD_ART_OK && r.complete && !r.moved && r.already_moved == 6 && !r.created && r.old_present && writes == before,
          "repeating a finished run writes nothing");
    reconnect(1);
    check(!find(ART_A), "the firmware model prunes the unreferenced old entry");
    check(run(&r) == ZUNE_HD_ART_OK && r.complete && !r.old_present && r.already_moved == 6 && writes == before,
          "after the prune a run confirms the repair without writing");
    memcpy(reference, objs, sizeof(objs)); reference_n = nobj;
}

/* Cut the connection at every command of a run; reconnect and run again. */
static void test_every_cut(void) {
    ZuneHDArtistReplaceResult r;
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan for cut tests");
    unsigned start = ops; check(run(&r) == ZUNE_HD_ART_OK, "measure a clean run");
    unsigned total = ops - start, cases = 0;
    for (unsigned cut = 1; cut <= total; cut++) {
        for (unsigned applies = 0; applies < 2; applies++) {
            for (unsigned prune = 0; prune < 2; prune++) {
                fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan");
                fail_at = ops + cut; fail_applies = applies;
                ZuneHDArtStatus first = run(&r);
                check(first != ZUNE_HD_ART_OK && !r.complete, "a cut run never reports success");
                check(first == ZUNE_HD_ART_IO_ERROR || first == ZUNE_HD_ART_IDENTITY_CONFLICT, "a cut run reports an error");
                check(!r.write_attempted || r.transport_uncertain || first != ZUNE_HD_ART_IO_ERROR || dead,
                      "an unconfirmed write is reported as uncertain");
                reconnect(prune);
                ZuneHDArtStatus second = run(&r);
                check(second == ZUNE_HD_ART_OK && r.complete, "the next run finishes the repair");
                reconnect(1);
                check(run(&r) == ZUNE_HD_ART_OK && r.complete && !r.old_present, "and confirms it after the prune");
                check(nobj == reference_n && !memcmp(objs, reference, sizeof(objs)),
                      "the device ends exactly as after an uninterrupted repair");
                check(creates == 1, "the new entry is created once, never twice");
                cases++;
            }
        }
    }
    printf("cut after each of %u commands, with and without effect, with and without prune: %u cases\n", total, cases);
}

static void test_plan_cuts(void) {
    fixture(); unsigned start = ops;
    check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "measure plan");
    unsigned total = ops - start;
    for (unsigned cut = 1; cut <= total; cut++) {
        fixture(); save(); fail_at = ops + cut;
        ZuneHDArtStatus status = make_plan("Halestorm", GUID);
        check(status != ZUNE_HD_ART_OK && !plan && !plan_size && !writes && same_as_saved(), "an interrupted plan returns no plan and writes nothing");
        check(device.hd_transport_uncertain, "and marks the connection for reconnect");
    }
}

static void mutate_parent(void) { find(PHOTO)->parent = 0; after_write = NULL; }

static void test_refusals(void) {
    ZuneHDArtistReplaceResult r; ZuneHDArtistPlanSummary s;
    Obj *o;
    fixture(); add(VIDEO, MTP_OFC_WMV, FOLDER, ART_A, "clip"); save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_IDENTITY_CONFLICT, "a video referring to the artist refuses the plan");
    check(!plan && strstr(error_text, "0xB981"), "the refusal names the format");
    fixture(); add(0x08000012u, MTP_OFC_AbstractArtist, 0, 0, " halestorm"); save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_IDENTITY_CONFLICT, "a duplicate name refuses the plan");
    fixture(); o = find(ART_B); hd_guid(GUID, o->da97); save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_IDENTITY_CONFLICT, "a catalog ID already in use refuses the plan");
    fixture(); hd_guid(GUID, find(ART_A)->da97); save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_IDENTITY_CONFLICT, "an artist already carrying the ID refuses the plan");
    fixture(); find(PHOTO)->parent = ART_A; save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_IDENTITY_CONFLICT, "an object stored inside the artist refuses the plan");
    fixture(); for (int i = 0; i < nobj; i++) if (objs[i].artist == ART_A) objs[i].artist = ART_B; save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_INVALID, "an artist nothing refers to has nothing to repair");
    fixture(); save();
    refused_before_writes(make_plan("Nobody", GUID), ZUNE_HD_ART_INVALID, "an absent artist is reported, never created");
    refused_before_writes(make_plan("Halestorm", "not-a-guid"), ZUNE_HD_ART_INVALID, "a malformed catalog ID is rejected");
    fixture(); device.device_family = ZUNE_FAMILY_KEEL; save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_UNSUPPORTED, "a Classic is unsupported");
    fixture(); device.hd_art_active = 1; save();
    refused_before_writes(make_plan("Halestorm", GUID), ZUNE_HD_ART_INVALID, "planning inside a catalog session is refused");

    /* The device changed between the plan and the run. */
    for (int kind = 0; kind < 9; kind++) {
        fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan before a change");
        switch (kind) {
        case 0: add(0x01000106u, MTP_OFC_MP3, FOLDER, ART_A, "new song"); break;
        case 1: find(S2)->size++; break;
        case 2: o = find(AL1); o->refs[0] = S2; o->refs[1] = S1; break;
        case 3: find(S3)->artist = ART_B; break;
        case 4: find(S4)->present = 0; break;
        case 5: find(S1)->pid[3] ^= 1; break;
        case 6: wire(find(ART_A)->name, &find(ART_A)->name_len, "Halestorm2"); break;
        case 7: add(0x08000012u, MTP_OFC_AbstractArtist, 0, 0, "Halestorm"); break;
        case 8: find(ART_A)->present = 0; break;
        }
        save();
        ZuneHDArtStatus status = run(&r);
        check(status == ZUNE_HD_ART_IDENTITY_CONFLICT && !r.write_attempted && !writes && same_as_saved(),
              "a change since the plan stops the run before any write");
    }
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan for another Zune");
    device.serial = "OTHER-HD"; save();
    refused_before_writes(run(&r), ZUNE_HD_ART_IDENTITY_CONFLICT, "a plan never runs on another Zune");
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan to damage"); save();
    for (size_t at = 0; at < plan_size; at += plan_size / 23 + 1) {
        plan[at] ^= 0x10;
        check(zune_hd_art_read_plan(plan, plan_size, &s) == ZUNE_HD_ART_INVALID, "a damaged plan is rejected offline");
        refused_before_writes(run(&r), ZUNE_HD_ART_INVALID, "a damaged plan never runs");
        plan[at] ^= 0x10;
    }
    refused_before_writes(zune_hd_art_replace_run(&device, plan, plan_size - 1, &r), ZUNE_HD_ART_INVALID, "a truncated plan never runs");
    device.hd_art_active = 1;
    refused_before_writes(run(&r), ZUNE_HD_ART_INVALID, "no run inside a catalog session");
    device.hd_art_active = 0;
    check(run(&r) == ZUNE_HD_ART_OK && r.complete, "the undamaged plan still runs");

    /* Explicit refusal of a write: stop, nothing uncertain, a rerun finishes. */
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan for a refused write");
    refuse_write_at = 3;
    check(run(&r) == ZUNE_HD_ART_IO_ERROR && !r.transport_uncertain && !device.hd_transport_uncertain && r.moved == 1,
          "a refused write stops the run without uncertainty");
    reconnect(0);
    check(run(&r) == ZUNE_HD_ART_OK && r.complete && r.already_moved == 1 && r.moved == 5 && !r.created, "a rerun reuses the entry and moves the rest");

    /* Cancellation between writes. */
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan for cancel");
    unsigned start = ops; check(run(&r) == ZUNE_HD_ART_OK, "measure"); unsigned total = ops - start;
    for (unsigned at = 1; at <= total; at += 3) {
        fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan");
        cancel_at = ops + at;
        ZuneHDArtStatus status = run(&r);
        check(status != ZUNE_HD_ART_OK && !r.complete, "a cancelled run does not report success");
        reconnect(0);
        check(run(&r) == ZUNE_HD_ART_OK && r.complete && creates == 1, "the rerun after a cancel finishes");
    }

    /* Something else changes on the Zune during the run. */
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK, "plan for a concurrent change");
    after_write = mutate_parent;
    check(run(&r) != ZUNE_HD_ART_OK && !r.complete, "an unplanned change during the run is caught by the final scan");
    reconnect(0);
    check(run(&r) == ZUNE_HD_ART_OK && r.complete, "a rerun verifies against the device as it is now");

    /* The old entry was pruned and the replacement is there: confirm only. */
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK && run(&r) == ZUNE_HD_ART_OK, "repair");
    reconnect(1); find(S1)->artist = ART_B; save();
    refused_before_writes(run(&r), ZUNE_HD_ART_IDENTITY_CONFLICT, "a song moved elsewhere after the repair is reported, not touched");

    /* A Zune whose artists live in a folder keeps the folder for the new entry. */
    fixture(); find(ART_A)->parent = FOLDER;
    check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK && run(&r) == ZUNE_HD_ART_OK && find(r.new_handle)->parent == FOLDER,
          "the new entry is created in the old entry's folder");
    fixture(); find(ART_A)->parent = UINT32_MAX;
    check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK && run(&r) == ZUNE_HD_ART_OK && find(r.new_handle)->parent == 0,
          "a root-level entry stays at the root");
    /* A second repair with another ID on the already repaired artist. */
    fixture(); check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK && run(&r) == ZUNE_HD_ART_OK, "first repair");
    reconnect(1);
    check(make_plan("Halestorm", GUID_B) == ZUNE_HD_ART_OK && run(&r) == ZUNE_HD_ART_OK && r.complete && r.moved == 6,
          "an artist can be repaired again with a new ID");
}


/* ---- many artists with one read of the HD ---- */

static const char *NAMES[2] = {"Halestorm", "Other"};
static const char *GUIDS[2];
static ZuneHDArtistPlanOutcome planned[2];
static void free_planned(void) {
    for (int i = 0; i < 2; i++) zune_hd_art_free_plan(planned[i].plan);
    memset(planned, 0, sizeof(planned));
}
static ZuneHDArtStatus plan_both(void) {
    free_planned();
    return zune_hd_art_replace_plan_many(&device, NAMES, GUIDS, 2, planned);
}
static ZuneHDArtStatus run_both(ZuneHDArtistReplaceOutcome out[2]) {
    const uint8_t *plans[2] = {planned[0].plan, planned[1].plan};
    size_t sizes[2] = {planned[0].plan_size, planned[1].plan_size};
    return zune_hd_art_replace_run_many(&device, plans, sizes, 2, out);
}
/* Reconnect; the firmware model prunes either old entry once nothing refers to it. */
static void reconnect_both(int prune) {
    reconnect(prune);
    if (!prune) return;
    Obj *b = find(ART_B); int used = 0;
    for (int i = 0; i < nobj; i++) if (objs[i].present && has_artist(objs[i].format) && objs[i].artist == ART_B) used = 1;
    if (b && !used) b->present = 0;
}
static int both_complete(const ZuneHDArtistReplaceOutcome out[2]) {
    return out[0].status == ZUNE_HD_ART_OK && out[1].status == ZUNE_HD_ART_OK &&
           out[0].result.complete && out[1].result.complete;
}

static Obj batch_reference[MAX_OBJ]; static int batch_reference_n;

static void test_batch_clean(void) {
    ZuneHDArtistReplaceOutcome out[2];
    GUIDS[0] = GUID; GUIDS[1] = GUID_B;
    fixture(); save();
    check(plan_both() == ZUNE_HD_ART_OK && !writes && same_as_saved(), "a batched plan of two artists writes nothing");
    check(planned[0].summary.albums == 2 && planned[0].summary.songs == 4 &&
          planned[1].summary.albums == 1 && planned[1].summary.songs == 1 &&
          planned[1].summary.artist_handle == ART_B, "each artist's plan counts its own albums and songs");
    check(make_plan("Halestorm", GUID) == ZUNE_HD_ART_OK && plan_size == planned[0].plan_size &&
          !memcmp(plan, planned[0].plan, plan_size), "a batched plan is byte for byte the single-artist plan");
    fixture(); save(); scans = 0;
    check(plan_both() == ZUNE_HD_ART_OK && scans == 1, "two artists are planned with one read of the HD");
    save(); scans = 0;
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out) && scans == 2, "a batched run reads the HD before and after its writes");
    check(creates == 2 && writes == 10 && out[0].result.moved == 6 && out[1].result.moved == 2 &&
          out[0].result.new_handle != out[1].result.new_handle, "two creations, eight reference writes");
    for (int i = 0; i < saved_n; i++) {
        Obj expect = saved[i];
        if (has_artist(expect.format) && expect.artist == ART_A) expect.artist = out[0].result.new_handle;
        if (has_artist(expect.format) && expect.artist == ART_B) expect.artist = out[1].result.new_handle;
        check(!memcmp(&expect, &objs[i], sizeof(expect)), "nothing else changed in a batched run");
    }
    unsigned before = writes; scans = 0;
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out) && writes == before && !out[0].result.moved &&
          out[0].result.already_moved == 6 && out[1].result.already_moved == 2 && scans == 1,
          "repeating the batch writes nothing and reads the HD once");
    reconnect_both(1);
    check(!find(ART_A) && !find(ART_B), "both old entries are pruned");
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out) && !out[0].result.old_present &&
          !out[1].result.old_present && writes == before, "after the prune the batch confirms both");
    memcpy(batch_reference, objs, sizeof(objs)); batch_reference_n = nobj;

    ZuneHDArtistEntry *list = NULL; size_t n = 0;
    fixture(); save(); scans = 0;
    check(zune_hd_art_list_artists(&device, &list, &n) == ZUNE_HD_ART_OK && n == 2 && !writes && !scans,
          "two artist entries are listed without reading every object");
    check(!strcmp(list[0].name, "Halestorm") && list[0].snapshot.handle == ART_A && !hd_bind_nonzero(list[0].snapshot.original_da97) &&
          !strcmp(list[1].name, "Other") && list[1].snapshot.original_da97[0] == 0x33, "with their names and catalog IDs");
    zune_hd_art_free_artists(list);
    unsigned start = ops; check(zune_hd_art_list_artists(&device, &list, &n) == ZUNE_HD_ART_OK, "measure the list");
    zune_hd_art_free_artists(list); unsigned total = ops - start;
    for (unsigned cut = 1; cut <= total; cut++) {
        fixture(); fail_at = ops + cut; list = (ZuneHDArtistEntry *)1; n = 9;
        check(zune_hd_art_list_artists(&device, &list, &n) == ZUNE_HD_ART_IO_ERROR && !list && !n, "an interrupted list returns nothing");
    }
    fixture(); device.device_family = ZUNE_FAMILY_KEEL;
    check(zune_hd_art_list_artists(&device, &list, &n) == ZUNE_HD_ART_UNSUPPORTED && !list, "a Classic has no artist entries to list");
}

/* Cut the connection at every command of a batched run. */
static void test_batch_cuts(void) {
    ZuneHDArtistReplaceOutcome out[2];
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan for batch cut tests");
    unsigned start = ops; check(run_both(out) == ZUNE_HD_ART_OK, "measure a clean batch");
    unsigned total = ops - start, cases = 0;
    for (unsigned cut = 1; cut <= total; cut++) {
        for (unsigned applies = 0; applies < 2; applies++) {
            for (unsigned prune = 0; prune < 2; prune++) {
                fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan");
                fail_at = ops + cut; fail_applies = applies;
                ZuneHDArtStatus first = run_both(out);
                check(first != ZUNE_HD_ART_OK && !both_complete(out), "a cut batch never reports success for both");
                for (int i = 0; i < 2; i++)
                    check(!out[i].result.write_attempted || out[i].result.transport_uncertain || dead,
                          "an unconfirmed write is reported as uncertain");
                reconnect_both(prune);
                check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out), "the next batch finishes both repairs");
                reconnect_both(1);
                check(run_both(out) == ZUNE_HD_ART_OK && !out[0].result.old_present && !out[1].result.old_present,
                      "and confirms both after the prune");
                check(nobj == batch_reference_n && !memcmp(objs, batch_reference, sizeof(objs)),
                      "the device ends exactly as after an uninterrupted batch");
                check(creates == 2, "each new entry is created once");
                cases++;
            }
        }
    }
    printf("batch of two: cut after each of %u commands: %u cases\n", total, cases);
    fixture(); start = ops; check(plan_both() == ZUNE_HD_ART_OK, "measure a batched plan"); total = ops - start;
    for (unsigned cut = 1; cut <= total; cut++) {
        fixture(); save(); fail_at = ops + cut;
        ZuneHDArtStatus status = plan_both();
        check(status == ZUNE_HD_ART_IO_ERROR && !planned[0].plan && !planned[1].plan && !writes && same_as_saved() &&
              planned[0].status == ZUNE_HD_ART_IO_ERROR && planned[1].status == ZUNE_HD_ART_IO_ERROR,
              "an interrupted batched plan returns no plans and writes nothing");
    }
}

static void test_batch_refusals(void) {
    ZuneHDArtistReplaceOutcome out[2];
    /* One artist changed since the plan; the other is repaired. */
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan both");
    add(0x01000106u, MTP_OFC_MP3, FOLDER, ART_B, "new song");
    check(run_both(out) == ZUNE_HD_ART_PARTIAL && out[0].status == ZUNE_HD_ART_OK && out[0].result.complete &&
          out[1].status == ZUNE_HD_ART_IDENTITY_CONFLICT && !out[1].result.write_attempted &&
          strstr(out[1].message, "not in the plan"), "an artist that changed is refused while the other is repaired");
    check(creates == 1 && find(S5)->artist == ART_B && find(AL3)->artist == ART_B, "the refused artist is untouched");

    /* One artist cannot be planned; the other is. */
    const char *names[2] = {"Nobody", "Halestorm"}, *guids[2] = {GUID_B, GUID};
    ZuneHDArtistPlanOutcome po[2];
    fixture(); save();
    check(zune_hd_art_replace_plan_many(&device, names, guids, 2, po) == ZUNE_HD_ART_PARTIAL &&
          po[0].status == ZUNE_HD_ART_INVALID && !po[0].plan && strstr(po[0].message, "No artist named") &&
          po[1].status == ZUNE_HD_ART_OK && po[1].plan && !writes && same_as_saved(), "an absent artist does not stop the other's plan");
    zune_hd_art_free_plan(po[1].plan);
    names[0] = " halestorm"; guids[0] = GUID_B;
    check(zune_hd_art_replace_plan_many(&device, names, guids, 2, po) == ZUNE_HD_ART_PARTIAL &&
          po[0].status == ZUNE_HD_ART_INVALID && po[1].status == ZUNE_HD_ART_INVALID && !po[0].plan && !po[1].plan,
          "the same artist asked for twice is refused");
    names[0] = "Other"; guids[0] = GUID;
    check(zune_hd_art_replace_plan_many(&device, names, guids, 2, po) == ZUNE_HD_ART_PARTIAL &&
          po[0].status == ZUNE_HD_ART_INVALID && po[1].status == ZUNE_HD_ART_INVALID, "the same catalog ID asked for twice is refused");
    check(zune_hd_art_replace_plan_many(&device, names, guids, 0, po) == ZUNE_HD_ART_INVALID &&
          zune_hd_art_replace_plan_many(&device, names, guids, 4097, po) == ZUNE_HD_ART_INVALID &&
          zune_hd_art_replace_plan_many(&device, NULL, guids, 2, po) == ZUNE_HD_ART_INVALID && po[0].status == ZUNE_HD_ART_INVALID &&
          !writes && same_as_saved(), "an empty, oversized or missing batch is rejected");

    /* The same plan twice in one run. */
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan"); save();
    const uint8_t *plans[2] = {planned[0].plan, planned[0].plan};
    size_t sizes[2] = {planned[0].plan_size, planned[0].plan_size};
    check(zune_hd_art_replace_run_many(&device, plans, sizes, 2, out) == ZUNE_HD_ART_PARTIAL &&
          out[0].status == ZUNE_HD_ART_IDENTITY_CONFLICT && out[1].status == ZUNE_HD_ART_IDENTITY_CONFLICT &&
          !writes && same_as_saved(), "the same plan twice in one batch is refused before any write");
    plans[1] = planned[1].plan; sizes[1] = 7;
    check(zune_hd_art_replace_run_many(&device, plans, sizes, 2, out) == ZUNE_HD_ART_PARTIAL &&
          out[0].status == ZUNE_HD_ART_OK && out[1].status == ZUNE_HD_ART_INVALID, "a damaged plan does not stop the others");

    /* A refused write stops the batch; the next run finishes both. */
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan for a refused write");
    refuse_write_at = 3;
    check(run_both(out) == ZUNE_HD_ART_IO_ERROR && out[0].status == ZUNE_HD_ART_IO_ERROR &&
          out[1].status == ZUNE_HD_ART_IO_ERROR && !out[1].result.write_attempted && !out[0].result.transport_uncertain &&
          strstr(out[1].message, "another artist"), "a refused write stops the batch before the next artist");
    reconnect_both(0);
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out) && creates == 2, "the next batch finishes both");
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan for a refused write in the second artist");
    refuse_write_at = 9;
    check(run_both(out) == ZUNE_HD_ART_IO_ERROR && out[0].status == ZUNE_HD_ART_IO_ERROR && out[0].result.moved == 6 &&
          out[1].status == ZUNE_HD_ART_IO_ERROR && out[1].result.created, "a write refused in the second artist stops the batch");
    reconnect_both(0);
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out) && out[0].result.already_moved == 6 && creates == 2,
          "and the next batch confirms the first and finishes the second");

    /* Something else changes during a batched run. */
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan for a concurrent change");
    after_write = mutate_parent;
    check(run_both(out) != ZUNE_HD_ART_OK && !out[0].result.complete && !out[1].result.complete,
          "an unplanned change during a batch is caught by the final scan");
    reconnect_both(0);
    check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out), "a rerun verifies against the device as it is now");

    /* The firmware also drops a new entry nothing refers to yet. */
    fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan for a pruned new entry");
    unsigned start = ops; check(run_both(out) == ZUNE_HD_ART_OK, "measure"); unsigned total = ops - start;
    for (unsigned cut = 1; cut <= total; cut++) {
        fixture(); check(plan_both() == ZUNE_HD_ART_OK, "plan");
        fail_at = ops + cut; fail_applies = 1;
        run_both(out);
        reconnect_both(1);
        for (int i = 0; i < nobj; i++) {
            Obj *o = &objs[i]; int used = 0;
            if (!o->present || o->format != MTP_OFC_AbstractArtist || o->handle < 0x08000100u) continue;
            for (int k = 0; k < nobj; k++) if (objs[k].present && has_artist(objs[k].format) && objs[k].artist == o->handle) used = 1;
            if (!used) o->present = 0;
        }
        check(run_both(out) == ZUNE_HD_ART_OK && both_complete(out), "a pruned new entry is made again and the batch finishes");
        reconnect_both(1);
        int artists = 0;
        for (int i = 0; i < nobj; i++) artists += objs[i].present && objs[i].format == MTP_OFC_AbstractArtist;
        check(artists == 2, "one entry per artist remains");
    }
    free_planned();
}

int main(void) {
    test_clean();
    test_every_cut();
    test_plan_cuts();
    test_refusals();
    test_batch_clean();
    test_batch_cuts();
    test_batch_refusals();
    zune_hd_art_free_plan(plan);
    printf("HD artist replacement: %u checks passed\n", checks);
    return 0;
}
