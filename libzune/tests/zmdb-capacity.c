/* Large libraries: a ZMDB scan returns every item its descriptors list, past
 * the former fixed capacities (10,000 tracks, 2,000 albums and artists, 5,000
 * photos, 1,000 videos, 100 photo albums), and a descriptor listing more
 * entries than any ZMDB can hold fails the scan instead of being cut short.
 * Both parsers; zmdb.c is compiled into this translation unit so its static
 * parsers are reachable. No USB. */
#include "../src/zmdb.c"
#include <assert.h>

static int checks, failures;
static char last_error[1024];

void zune_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_error, sizeof(last_error), fmt, ap);
    va_end(ap);
}
void zune_clear_error(void) { last_error[0] = 0; }
const char *zune_get_error(void) { return last_error[0] ? last_error : NULL; }
int zune_zmdb_read_payload(zune_usb_handle_t *usb, uint8_t **payload, uint32_t *length) {
    (void)usb; (void)payload; (void)length;
    return -1;
}
int zune_zmdb_read_response(zune_usb_handle_t *usb, uint8_t header[12], uint8_t **payload,
                            uint32_t *length) {
    (void)usb; (void)header; (void)payload; (void)length;
    return -1;
}
ZunePlaylist *zune_get_playlists(ZuneDevice *dev, int *count) {
    (void)dev;
    *count = 0;
    return NULL;
}
void zune_free_videos(ZuneVideoFile *videos, int count) {
    if (!videos) return;
    for (int i = 0; i < count; i++) {
        free(videos[i].filename);
        free(videos[i].title);
        free(videos[i].object_filename);
    }
    free(videos);
}

static void check(int ok, const char *name) {
    ++checks;
    if (!ok) ++failures;
    printf("%s: %s%s%s\n", ok ? "PASS" : "FAIL", name, ok ? "" : " -- ", ok ? "" : last_error);
}

/* ---- Synthetic database builder ---- */

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

typedef struct {
    uint8_t *data;
    size_t len, cap, next, index_at, index_count;
} Db;

enum { ZARR = 0x30, INDEX = 0x800 };
enum { S_MUSIC = 1, S_VIDEO = 2, S_PICTURE = 3, S_FILENAME = 5, S_ALBUM = 6, S_ARTIST = 8,
       S_GENRE = 9, S_PHOTOALBUM = 0x0B };

static uint32_t atom(int schema, uint32_t i) { return ((uint32_t)schema << 24) | (i + 1); }

static void set_desc(Db *db, int i, uint32_t size, uint32_t count, uint32_t offset) {
    uint8_t *d = db->data + ZARR + (size_t)i * 20;
    put16(d + 6, size);
    put32(d + 8, count);
    put32(d + 16, offset);
}

/* Append a record (header, fixed bytes, NUL-terminated text) and index it. */
static void add(Db *db, uint32_t id, const uint8_t *fixed, size_t fixed_len, const char *text) {
    size_t text_len = text ? strlen(text) + 1 : 0;
    size_t offset = db->next + 4;
    assert(offset + fixed_len + text_len <= db->cap);
    put32(db->data + db->next, (uint32_t)(fixed_len + text_len));
    if (fixed_len) memcpy(db->data + offset, fixed, fixed_len);
    if (text_len) memcpy(db->data + offset + fixed_len, text, text_len);
    db->next = offset + fixed_len + text_len;
    uint8_t *entry = db->data + db->index_at + db->index_count * 8;
    put32(entry, id);
    put32(entry + 4, (uint32_t)offset);
    db->index_count++;
}

/* An array of count atoms of one schema, starting at *at; returns its offset. */
static uint32_t atoms(Db *db, size_t *at, int schema, uint32_t count) {
    uint32_t offset = (uint32_t)*at;
    for (uint32_t i = 0; i < count; i++) put32(db->data + *at + (size_t)i * 4, atom(schema, i));
    *at += (size_t)count * 4;
    return offset;
}

typedef struct { uint32_t tracks, albums, artists, photos, videos, photo_albums; } Counts;

static void build(Db *db, int hd, Counts c) {
    size_t entries = c.tracks + c.albums + c.artists + 1 + 2 * (size_t)c.photos + c.videos + c.photo_albums;
    size_t arrays = INDEX + entries * 8;
    size_t records = arrays + 4 * ((size_t)c.tracks + c.albums + c.artists + c.photos + c.videos + c.photo_albums);
    db->cap = records + entries * 80 + 4096;
    db->data = calloc(1, db->cap);
    assert(db->data);
    memcpy(db->data, "ZMDB", 4);
    memcpy(db->data + 0x20, "ZMed", 4);
    put16(db->data + 0x24, hd ? 5 : 2);
    for (int i = 0; i < 96; i++) memcpy(db->data + ZARR + i * 20, "ZArr", 4);
    db->index_at = INDEX;
    db->index_count = 0;
    db->next = records;

    size_t at = arrays;
    set_desc(db, 1, 4, c.tracks, atoms(db, &at, S_MUSIC, c.tracks));
    set_desc(db, 3, 4, c.albums, atoms(db, &at, S_ALBUM, c.albums));
    set_desc(db, 4, 4, c.artists, atoms(db, &at, S_ARTIST, c.artists));
    set_desc(db, 11, 4, c.photo_albums, atoms(db, &at, S_PHOTOALBUM, c.photo_albums));
    set_desc(db, 12, 4, c.videos, atoms(db, &at, S_VIDEO, c.videos));
    set_desc(db, 16, 4, c.photos, atoms(db, &at, S_PICTURE, c.photos));
    assert(at == records);

    char text[64];
    uint8_t fixed[40];
    uint8_t genre = 0;
    add(db, atom(S_GENRE, 0), &genre, 1, "Rock");
    for (uint32_t i = 0; i < c.artists; i++) {
        memset(fixed, 0, sizeof(fixed));
        snprintf(text, sizeof(text), "Artist %u", i + 1);
        add(db, atom(S_ARTIST, i), fixed, hd ? 4 : 1, text);
    }
    for (uint32_t i = 0; i < c.albums; i++) {
        memset(fixed, 0, sizeof(fixed));
        put32(fixed, atom(S_ARTIST, i % c.artists));
        snprintf(text, sizeof(text), "Album %u", i + 1);
        add(db, atom(S_ALBUM, i), fixed, hd ? 20 : 12, text);
    }
    for (uint32_t i = 0; i < c.tracks; i++) {
        memset(fixed, 0, sizeof(fixed));
        put32(fixed + 0, atom(S_ALBUM, i % c.albums));
        put32(fixed + 4, atom(S_ARTIST, i % c.artists));
        put32(fixed + 8, atom(S_GENRE, 0));
        put32(fixed + 16, 200000 + i);
        put32(fixed + 20, 4000000);
        put16(fixed + 24, i % 20 + 1);
        snprintf(text, sizeof(text), "Song %u", i + 1);
        add(db, atom(S_MUSIC, i), fixed, hd ? 32 : 28, text);
    }
    for (uint32_t i = 0; i < c.photo_albums; i++) {
        memset(fixed, 0, sizeof(fixed));
        snprintf(text, sizeof(text), "Roll %u", i + 1);
        add(db, atom(S_PHOTOALBUM, i), fixed, 8, text);
    }
    for (uint32_t i = 0; i < c.photos; i++) {
        memset(fixed, 0, sizeof(fixed));
        snprintf(text, sizeof(text), "IMG_%u.jpg", i + 1);
        add(db, atom(S_FILENAME, i), fixed, 8, text);
        memset(fixed, 0, sizeof(fixed));
        put32(fixed + 0, c.photo_albums ? atom(S_PHOTOALBUM, i % c.photo_albums) : 1);
        put32(fixed + 8, atom(S_FILENAME, i));
        put32(fixed + 12, 50000);
        add(db, atom(S_PICTURE, i), fixed, 24, NULL);
    }
    for (uint32_t i = 0; i < c.videos; i++) {
        memset(fixed, 0, sizeof(fixed));
        put32(fixed + 0, 1);
        put32(fixed + 16, 9000000);
        put16(fixed + 32, 0xB981);
        put16(fixed + 38, 0x0004);
        snprintf(text, sizeof(text), "Video %u", i + 1);
        add(db, atom(S_VIDEO, i), fixed, 40, text);
    }
    set_desc(db, 0, 8, (uint32_t)db->index_count, (uint32_t)db->index_at);
    db->len = db->next;
}

static int named(const char *got, const char *fmt, uint32_t n) {
    char want[64];
    snprintf(want, sizeof(want), fmt, n);
    return got && !strcmp(got, want);
}

static void large(int hd) {
    Counts c = hd ? (Counts){ 10500, 2100, 2050, 5100, 0, 120 }
                  : (Counts){ 12345, 2345, 2100, 5432, 1234, 150 };
    const char *model = hd ? "HD" : "Classic";
    char name[200];
    Db db;
    build(&db, hd, c);

    last_error[0] = 0;
    ZuneDBLibrary *lib = zmdb_parse_full(db.data, db.len);
    snprintf(name, sizeof(name), "%s: full scan returns all %u tracks, %u albums, %u artists, %u photos, "
             "%u videos, %u photo albums", model, c.tracks, c.albums, c.artists, c.photos,
             hd ? 0 : c.videos, c.photo_albums);
    check(lib && lib->track_count == (int)c.tracks && lib->album_count == (int)c.albums &&
          lib->artist_count == (int)c.artists && lib->photo_count == (int)c.photos &&
          lib->video_count == (int)(hd ? 0 : c.videos) && lib->photo_album_count == (int)c.photo_albums &&
          lib->playlists && lib->playlist_count == 0, name);

    if (lib && lib->track_count == (int)c.tracks) {
        uint32_t t = c.tracks - 1;
        const ZuneTrack *last = &lib->tracks[t];
        snprintf(name, sizeof(name), "%s: the last track keeps its title, artist, album and genre", model);
        check(named(last->title, "Song %u", c.tracks) &&
              named(last->artist, "Artist %u", t % c.artists + 1) &&
              named(last->album, "Album %u", t % c.albums + 1) && !strcmp(last->genre, "Rock") &&
              last->item_id == atom(S_MUSIC, t) && last->duration_ms == 200000 + t, name);
    }
    if (lib && lib->album_count == (int)c.albums && lib->artist_count == (int)c.artists &&
        lib->photo_count == (int)c.photos && lib->photo_album_count == (int)c.photo_albums) {
        snprintf(name, sizeof(name), "%s: the last album, artist, photo and photo album are intact", model);
        check(named(lib->albums[c.albums - 1].title, "Album %u", c.albums) &&
              named(lib->artists[c.artists - 1].name, "Artist %u", c.artists) &&
              named(lib->photos[c.photos - 1].filename, "IMG_%u.jpg", c.photos) &&
              named(lib->photo_albums[c.photo_albums - 1].name, "Roll %u", c.photo_albums), name);
    }
    if (!hd && lib && lib->video_count == (int)c.videos) {
        check(named(lib->videos[c.videos - 1].title, "Video %u", c.videos) &&
              lib->videos[c.videos - 1].metagenre == 0x26, "Classic: the last video is intact");
    }
    zune_free_scan(lib);

    ZuneLibrary *legacy = zmdb_parse(db.data, db.len);
    snprintf(name, sizeof(name), "%s: legacy scan returns all tracks, photos and videos", model);
    check(legacy && legacy->track_count == (int)c.tracks && legacy->photo_count == (int)c.photos &&
          legacy->video_count == (int)(hd ? 0 : c.videos) &&
          named(legacy->tracks[c.tracks - 1].title, "Song %u", c.tracks), name);
    zune_free_library(legacy);
    free(db.data);
}

/* A music descriptor listing one entry more than any ZMDB can hold (every
 * entry the same track): both parsers fail, nothing is returned. */
static void over_bound(void) {
    Counts c = { 1, 1, 1, 0, 0, 0 };
    Db db;
    build(&db, 1, c);
    size_t count = (size_t)ZMDB_MAX_ENTRIES + 1;
    size_t at = db.len;
    uint8_t *grown = realloc(db.data, at + count * 4);
    assert(grown);
    db.data = grown;
    for (size_t i = 0; i < count; i++) put32(db.data + at + i * 4, atom(S_MUSIC, 0));
    set_desc(&db, 1, 4, (uint32_t)count, (uint32_t)at);
    db.len = at + count * 4;

    last_error[0] = 0;
    ZuneDBLibrary *lib = zmdb_parse_full(db.data, db.len);
    int full = !lib && strstr(last_error, "ZMDB rejected") && strstr(last_error, "more entries");
    zune_free_scan(lib);
    last_error[0] = 0;
    ZuneLibrary *legacy = zmdb_parse(db.data, db.len);
    int old = !legacy && strstr(last_error, "ZMDB rejected") && strstr(last_error, "more entries");
    zune_free_library(legacy);
    check(full && old, "a descriptor listing more entries than a ZMDB can hold fails both scans");

    /* Still within the bound: the same database with a 4-entry list parses
     * all four (duplicate) entries, as before. */
    set_desc(&db, 1, 4, 4, (uint32_t)at);
    lib = zmdb_parse_full(db.data, at + 16);
    check(lib && lib->track_count == 4, "a short list of repeated entries still parses every entry");
    zune_free_scan(lib);
    free(db.data);
}

int main(void) {
    zune_set_chatter(ZUNE_CHATTER_SILENT);
    large(0);
    large(1);
    over_bound();
    printf("ZMDB capacity: %d checks, %d failures; no USB\n", checks, failures);
    return failures ? 1 : 0;
}
