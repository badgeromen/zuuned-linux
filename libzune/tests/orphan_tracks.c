/* zune_get_orphan_tracks against an in-memory MTP boundary. No USB. */
#include "../src/zune_internal.h"
#include <assert.h>
#include <stdarg.h>

static int checks, calls, albums_fail, handles_fail, info_fail_id, artist_fail_id, genre_fail_id;
static int album_info_lost, sets, set_fail;
static uint16_t set_track; static char set_genre[64];
static int cancel_at_prop = -1, props_read;
static ZuneDevice *current;
static char error_text[256];
static void check(int ok, const char *what) {
    ++checks;
    if (!ok) { fprintf(stderr, "FAIL %s\n", what); exit(1); }
    printf("PASS %s\n", what);
}
void zune_set_error(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(error_text, sizeof(error_text), fmt, ap); va_end(ap);
}
void zune_clear_error(void) { error_text[0] = 0; }
const char *zune_autopsy_name(uint16_t code) { (void)code; return "fixture"; }

/* Two real albums reference 0x01000001 and 0x01000002. The third is the HD's
 * own "Unknown Album" (GetObjectInfo refused): it lists 0x01000002, which a
 * real album also lists, and 0x01000009, which only it lists. */
int zune_get_albums_checked(ZuneDevice *dev, ZuneAlbumObject **out, int *count) {
    (void)dev; ++calls;
    *out = NULL; *count = 0;
    if (albums_fail) return -1;
    ZuneAlbumObject *a = calloc(3, sizeof(*a));
    for (int i = 0; i < 3; i++) {
        a[i].album_id = 0x06000001u + (uint32_t)i;
        a[i].name = strdup(i == 2 ? "Unknown Album" : i ? "Second" : "First");
        a[i].artist = strdup(i == 2 ? "Unknown Artist" : "Artist");
        a[i].track_count = i == 2 ? 2 : 1;
        a[i].track_ids = malloc(a[i].track_count * sizeof(uint32_t));
        a[i].track_ids[0] = i == 2 ? 0x01000002 : 0x01000001u + (uint32_t)i;
        if (i == 2) a[i].track_ids[1] = 0x01000009;
    }
    *out = a; *count = 3;
    return 0;
}
int mtp_set_object_prop_value_str(ptp_session_t *s, uint32_t handle, uint16_t prop, const char *value) {
    (void)s; ++calls; ++sets; assert(handle == 0x01000003 && prop == MTP_OPC_Genre);
    if (set_fail) { s->last_response = 0x2005; return -1; }
    snprintf(set_genre, sizeof(set_genre), "%s", value); return 0;
}
int mtp_set_object_prop_value_u16(ptp_session_t *s, uint32_t handle, uint16_t prop, uint16_t value) {
    (void)s; ++calls; ++sets; assert(handle == 0x01000003 && prop == MTP_OPC_Track);
    set_track = value; return 0;
}
void zune_free_tracks(ZuneTrack *tracks, int count) {
    if (!tracks) return;
    for (int i = 0; i < count; i++) {
        free(tracks[i].title); free(tracks[i].artist); free(tracks[i].album); free(tracks[i].genre);
    }
    free(tracks);
}

static const uint32_t handles[] = {
    0x08000001, 0x01000001, 0x10000001, 0x01000003, 0x12000001, 0x01000002,
    0x01000004, 0x06000001, 0x01000005, 0x01000006, 0x01000007, 0x01000008,
    0x01000009, 0x06000002, 0x06000003,
};
int mtp_get_object_handles(ptp_session_t *s, uint32_t storage, uint32_t format,
                           uint32_t parent, uint32_t **ids, int *count) {
    (void)s; (void)storage; ++calls;
    assert(format == 0 && parent == 0);          /* wildcard listing only */
    if (handles_fail) { *ids = NULL; *count = 0; return -1; }
    *count = (int)(sizeof(handles) / sizeof(*handles));
    *ids = malloc(sizeof(handles));
    memcpy(*ids, handles, sizeof(handles));
    return 0;
}
int mtp_get_object_info(ptp_session_t *s, uint32_t handle, mtp_object_info_t *info) {
    ++calls;
    if ((handle >> 24) == 0x06) {
        /* The HD refuses GetObjectInfo for its own Unknown Album. */
        if (handle == 0x06000003) { s->last_response = album_info_lost ? PTP_ERROR_IO : 0x2002; return -1; }
        s->last_response = PTP_RC_OK; info->object_format = MTP_OFC_AbstractAudioAlbum; return 0;
    }
    /* Only music handles no real album lists may be inspected. */
    assert((handle >> 24) == 0x01 && handle != 0x01000001 && handle != 0x01000002);
    s->last_response = PTP_RC_OK;
    if ((int)handle == info_fail_id) return -1;
    info->object_format = handle == 0x01000004 ? MTP_OFC_WMA : handle == 0x01000007 ? 0x3001 : MTP_OFC_MP3;
    info->object_compressed_size = 1000 + (handle & 0xff);
    info->filename = strdup("track.mp3");
    return 0;
}
void mtp_free_object_info(mtp_object_info_t *info) { free(info->filename); info->filename = NULL; }

/* Fixture strings: a nonzero marker byte then UTF-8 (UCS-2 decoding is not
 * under test); a lone zero byte is the empty string. */
static int text(const char *value, uint8_t **data, uint32_t *length) {
    size_t n = strlen(value);
    *data = malloc(n + 2);
    (*data)[0] = n ? 1 : 0;
    memcpy(*data + 1, value, n + 1);
    *length = n ? (uint32_t)n + 2 : 1;
    return 0;
}
char *mtp_ucs2_to_string(const uint8_t *data, uint32_t length) {
    (void)length; return strdup((const char *)data + 1);
}
int mtp_get_object_prop_value(ptp_session_t *s, uint32_t id, uint16_t prop,
                              uint8_t **data, uint32_t *length) {
    (void)s; ++calls;
    if (props_read++ == cancel_at_prop) ZUNE_FLAG_SET(current->cancel_requested, 1);
    *data = NULL; *length = 0;
    if (prop == MTP_OPC_Artist && (int)id == artist_fail_id) return -1;
    if (prop == MTP_OPC_Genre && (int)id == genre_fail_id) return -1;
    switch (prop) {
    case MTP_OPC_Name: return text(id == 0x01000003 ? "Song Three" : "Song", data, length);
    case MTP_OPC_Artist: return text(id == 0x01000004 ? "Various Artists" : "Band", data, length);
    case MTP_OPC_AlbumName: return text(id == 0x01000008 ? "" : "Record", data, length);
    case MTP_OPC_Genre: return text("Rock", data, length);
    case MTP_OPC_Duration: *data = calloc(1, 4); (*data)[0] = 0x10; (*data)[1] = 0x27; *length = 4; return 0;
    case MTP_OPC_Track: *data = calloc(1, 2); (*data)[0] = 7; *length = 2; return 0;
    }
    return -1;
}

static ZuneDevice device(void) {
    ZuneDevice d; memset(&d, 0, sizeof(d));
    d.device_family = ZUNE_FAMILY_PAVO; d.mtpz_authenticated = 1; d.storage_id = 0x00010001;
    return d;
}
static void reset(void) {
    calls = albums_fail = handles_fail = 0; info_fail_id = artist_fail_id = genre_fail_id = 0;
    cancel_at_prop = -1; props_read = 0; album_info_lost = sets = set_fail = 0; set_track = 0; set_genre[0] = 0;
}
static const ZuneTrack *find(const ZuneTrack *rows, int n, uint32_t id) {
    for (int i = 0; i < n; i++) if (rows[i].item_id == id) return &rows[i];
    return NULL;
}

int main(void) {
    ZuneDevice d = device(); current = &d;
    ZuneTrack *rows = NULL; int n = -1;

    reset();
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_OK && n == 6 && rows,
          "six songs without a real album listed; podcast, audiobook, album, artist and non-audio handles excluded");
    check(find(rows, n, 0x01000009) && !find(rows, n, 0x01000002),
          "the HD's own Unknown Album gives no song an album; a real album still does");
    const ZuneTrack *three = find(rows, n, 0x01000003), *four = find(rows, n, 0x01000004);
    check(three && !strcmp(three->title, "Song Three") && !strcmp(three->artist, "Band")
          && !strcmp(three->album, "Record") && !strcmp(three->genre, "Rock"),
          "track text comes from its own Name, Artist, AlbumName and Genre");
    check(three->duration_ms == 10000 && three->tracknumber == 7 && three->filesize == 1003 && !three->disc_number,
          "duration, track number and size are read; disc number stays zero");
    check(four && !strcmp(four->artist, "Various Artists"), "WMA songs and compilation album artists are kept");
    check(!find(rows, n, 0x01000001) && !find(rows, n, 0x01000002), "songs an album references are never listed");
    check(!find(rows, n, 0x01000007), "a music-range object that is not audio is left out");
    const ZuneTrack *eight = find(rows, n, 0x01000008);
    check(eight && !strcmp(eight->album, ""), "an empty album name reads back as an empty string");
    zune_free_tracks(rows, n); rows = NULL;

    reset(); info_fail_id = 0x01000005; artist_fail_id = 0x01000006; genre_fail_id = 0x01000003;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_OK && n == 4 && !find(rows, n, 0x01000005)
          && !find(rows, n, 0x01000006),
          "stranded or unreadable songs are skipped, never guessed");
    check(find(rows, n, 0x01000003) && !strcmp(find(rows, n, 0x01000003)->genre, ""),
          "an unreadable genre alone keeps the song with an empty genre");
    zune_free_tracks(rows, n); rows = NULL;

    reset(); album_info_lost = 1;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !rows && !n && strstr(error_text, "album object"),
          "a lost GetObjectInfo answer for an album fails the inventory instead of guessing");
    reset();
    check(zune_rewire_track(&d, 0x01000003, "Metal", 7) == ZUNE_OK && sets == 2 && !strcmp(set_genre, "Metal") && set_track == 7,
          "rewire_track restores genre and track number");
    reset();
    check(zune_rewire_track(&d, 0x01000003, "", 0) == ZUNE_OK && sets == 0, "rewire_track skips an empty genre and track zero");
    reset(); set_fail = 1;
    check(zune_rewire_track(&d, 0x01000003, "Metal", 7) == ZUNE_BLOWN && sets == 1 && strstr(error_text, "genre"),
          "a refused genre fails rewire_track before the track number");
    reset(); d.hd_transport_uncertain = 1;
    check(zune_rewire_track(&d, 0x01000003, "Metal", 7) == ZUNE_BLOWN && !calls, "rewire_track refuses an uncertain transport");
    d = device(); current = &d;
    reset(); albums_fail = 1;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !rows && !n && calls == 1,
          "an incomplete album inventory fails before listing any object");
    reset(); handles_fail = 1;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !rows && !n && strstr(error_text, "list device objects"),
          "a failed object listing fails with no rows");
    reset(); cancel_at_prop = 2;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !rows && !n && strstr(error_text, "cancelled"),
          "cancellation part way returns no partial rows");
    d = device(); current = &d;

    reset(); d.hd_transport_uncertain = 1;
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !calls, "uncertain transport refused before any read");
    d = device(); current = &d; reset(); ZUNE_FLAG_SET(d.disconnecting, 1);
    check(zune_get_orphan_tracks(&d, &rows, &n) == ZUNE_BLOWN && !calls, "disconnecting device refused before any read");
    d = device(); current = &d; reset();
    check(zune_get_orphan_tracks(&d, NULL, &n) == ZUNE_BLOWN && zune_get_orphan_tracks(NULL, &rows, &n) == ZUNE_BLOWN
          && !calls, "missing outputs or device refused");
    printf("Orphan tracks: %d checks passed; no USB\n", checks);
    return 0;
}
