/* Artist inventory index for one connection (2026-11-14).
 *
 * zune_forge_artist (album.c) needs every artist object's Name to reuse one;
 * the HD artist identity calls (hd_artwork.c) also need every artist's
 * catalog ID (DA97). Reading them all for every lookup made an album step
 * with A artists cost about A^2 reads. This index keeps what was read:
 *
 * - Every lookup still lists the artist handles (one transaction). When the
 *   set changed since the index was read, every artist is read again, so an
 *   artist the firmware created or removed on its own is never missed.
 * - libzune adds the artists it creates itself, read back from the device.
 * - Anything that may let the firmware create or change artist objects by
 *   itself drops the index (zune_artist_index_invalidate): uploads, deletes,
 *   re-index, finalize, the sync session bracket, HD catalog sessions, any
 *   uncertain write. A dropped index is read again at its next use.
 * - A failed or cancelled read keeps nothing: absence is only ever decided
 *   from a complete inventory.
 *
 * Static helpers shared by album.c and hd_artwork.c (each has its own copy);
 * both work on the same dev->artist_index. Single device owner, like every
 * other libzune call. */
#ifndef ZUNE_HD_ARTIST_INDEX_H
#define ZUNE_HD_ARTIST_INDEX_H
#include "zune_internal.h"

#define ZUNE_ARTIST_INDEX_MAX 65536
#define ZUNE_ARTIST_CATALOG_PROP 0xda97   /* HD catalog ID, UINT128 */

enum {
    ZUNE_ARTIST_INDEX_OK = 0,
    ZUNE_ARTIST_INDEX_READ = -1,      /* a transaction failed: see dev->ptp.last_response */
    ZUNE_ARTIST_INDEX_INVALID = -2,   /* complete answers that cannot be used */
    ZUNE_ARTIST_INDEX_STOPPED = -3    /* cancelled or disconnecting */
};

typedef struct {
    uint32_t handle;
    uint32_t name_size;     /* bytes of the Name value; 0 when the device sent none */
    uint8_t *name;          /* the Name value exactly as read (counted UTF-16) */
    uint8_t  catalog[16];   /* DA97 as read, when has_catalog */
    int      has_catalog;
} ZuneArtistIndexRow;

struct ZuneArtistIndex {
    uint32_t storage_id;
    int count;
    ZuneArtistIndexRow *rows;   /* ascending handles, each once */
};

/* Drop the index; the next lookup reads every artist again (album.c). */
void zune_artist_index_invalidate(ZuneDevice *dev);

static inline void artist_index_free(struct ZuneArtistIndex *ix) {
    if (!ix) return;
    for (int i = 0; i < ix->count; i++) free(ix->rows[i].name);
    free(ix->rows);
    free(ix);
}

static inline void artist_index_drop(ZuneDevice *dev) {
    if (!dev || !dev->artist_index) return;
    artist_index_free(dev->artist_index);
    dev->artist_index = NULL;
}

static inline int artist_index_stopped(ZuneDevice *dev) {
    return ZUNE_FLAG_GET(dev->cancel_requested) || ZUNE_FLAG_GET(dev->disconnecting);
}

static inline int artist_index_compare(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

/* The live artist handles in ascending order. A zero, UINT32_MAX or repeated
 * handle makes the whole list unusable. */
static inline int artist_index_list(ZuneDevice *dev, uint32_t **out, int *count) {
    uint32_t *ids = NULL;
    int n = 0;
    *out = NULL;
    *count = 0;
    if (artist_index_stopped(dev)) return ZUNE_ARTIST_INDEX_STOPPED;
    if (mtp_get_object_handles(&dev->ptp, dev->storage_id, MTP_OFC_AbstractArtist, 0, &ids, &n)) {
        free(ids);
        return ZUNE_ARTIST_INDEX_READ;
    }
    if (n < 0 || n > ZUNE_ARTIST_INDEX_MAX || (n && !ids)) {
        free(ids);
        return ZUNE_ARTIST_INDEX_INVALID;
    }
    if (n > 1) qsort(ids, (size_t)n, sizeof(*ids), artist_index_compare);
    for (int i = 0; i < n; i++)
        if (!ids[i] || ids[i] == UINT32_MAX || (i && ids[i] == ids[i - 1])) {
            free(ids);
            return ZUNE_ARTIST_INDEX_INVALID;
        }
    *out = ids;
    *count = n;
    return ZUNE_ARTIST_INDEX_OK;
}

static inline int artist_index_read_name(ZuneDevice *dev, ZuneArtistIndexRow *row) {
    uint8_t *data = NULL;
    uint32_t size = 0;
    if (artist_index_stopped(dev)) return ZUNE_ARTIST_INDEX_STOPPED;
    if (mtp_get_object_prop_value(&dev->ptp, row->handle, MTP_OPC_Name, &data, &size)) {
        free(data);
        return ZUNE_ARTIST_INDEX_READ;
    }
    free(row->name);
    row->name = NULL;
    row->name_size = 0;
    if (data && size) {
        row->name = data;
        row->name_size = size;
    } else {
        free(data);
    }
    return ZUNE_ARTIST_INDEX_OK;
}

static inline int artist_index_read_catalog(ZuneDevice *dev, ZuneArtistIndexRow *row) {
    uint8_t *data = NULL;
    uint32_t size = 0;
    if (artist_index_stopped(dev)) return ZUNE_ARTIST_INDEX_STOPPED;
    if (mtp_get_object_prop_value(&dev->ptp, row->handle, ZUNE_ARTIST_CATALOG_PROP, &data, &size)) {
        free(data);
        return ZUNE_ARTIST_INDEX_READ;
    }
    if (!data || size != 16) {
        free(data);
        return ZUNE_ARTIST_INDEX_INVALID;
    }
    memcpy(row->catalog, data, 16);
    row->has_catalog = 1;
    free(data);
    return ZUNE_ARTIST_INDEX_OK;
}

/* The index for this connection, current with the live handle list: one
 * transaction when nothing changed, otherwise every artist's Name (and, with
 * catalog, its DA97) read again. *reused is 1 when the rows were read before
 * this call. NULL with *status on failure; nothing partial is kept. */
static inline struct ZuneArtistIndex *artist_index_get(ZuneDevice *dev, int catalog,
                                                       int *status, int *reused) {
    uint32_t *ids = NULL;
    int n = 0;
    *reused = 0;
    /* Framing may be lost: nothing read before it is trusted again. */
    if (dev->hd_transport_uncertain) artist_index_drop(dev);
    *status = artist_index_list(dev, &ids, &n);
    if (*status) {
        artist_index_drop(dev);
        return NULL;
    }
    struct ZuneArtistIndex *ix = dev->artist_index;
    if (ix) {
        int same = ix->storage_id == dev->storage_id && ix->count == n;
        for (int i = 0; same && i < n; i++) same = ix->rows[i].handle == ids[i];
        if (!same) {
            ZLOG(ZUNE_CHATTER_TALK, "libzune", "artist objects changed since they were read "
                 "(%d now, %d before); reading every artist again", n, ix->count);
            artist_index_drop(dev);
            ix = NULL;
        }
    }
    if (ix) {
        free(ids);
        *reused = 1;
        for (int i = 0; catalog && i < ix->count; i++) {
            if (ix->rows[i].has_catalog) continue;
            *status = artist_index_read_catalog(dev, &ix->rows[i]);
            if (*status) {
                artist_index_drop(dev);
                return NULL;
            }
        }
        return ix;
    }
    ix = calloc(1, sizeof(*ix));
    ZuneArtistIndexRow *rows = n ? calloc((size_t)n, sizeof(*rows)) : NULL;
    if (!ix || (n && !rows)) {
        free(ix);
        free(rows);
        free(ids);
        *status = ZUNE_ARTIST_INDEX_INVALID;
        return NULL;
    }
    ix->storage_id = dev->storage_id;
    ix->rows = rows;
    for (int i = 0; i < n; i++) {
        rows[i].handle = ids[i];
        ix->count = i + 1;
        *status = artist_index_read_name(dev, &rows[i]);
        if (!*status && catalog) *status = artist_index_read_catalog(dev, &rows[i]);
        if (*status) {
            free(ids);
            artist_index_free(ix);
            return NULL;
        }
    }
    free(ids);
    dev->artist_index = ix;
    ZLOG(ZUNE_CHATTER_WHISPER, "libzune", "read %d artist object%s%s", n, n == 1 ? "" : "s",
         catalog ? " with catalog IDs" : "");
    return ix;
}

static inline ZuneArtistIndexRow *artist_index_row(ZuneDevice *dev, uint32_t handle) {
    struct ZuneArtistIndex *ix = dev->artist_index;
    int lo = 0, hi = ix ? ix->count - 1 : -1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (ix->rows[mid].handle == handle) return &ix->rows[mid];
        if (ix->rows[mid].handle < handle) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

/* 1 when the index holds handle with exactly this Name and catalog ID (a
 * NULL catalog is not compared; an unread one never agrees). */
static inline int artist_index_agrees(ZuneDevice *dev, uint32_t handle, const uint8_t *name,
                                      uint32_t name_size, const uint8_t *catalog) {
    const ZuneArtistIndexRow *row = artist_index_row(dev, handle);
    if (!row || row->name_size != name_size || (name_size && memcmp(row->name, name, name_size)))
        return 0;
    return !catalog || (row->has_catalog && !memcmp(row->catalog, catalog, 16));
}

/* An artist libzune created and read back. Without a current index there is
 * nothing to add to; when the row does not fit, the index is dropped. */
static inline void artist_index_add(ZuneDevice *dev, uint32_t handle, const uint8_t *name,
                                    uint32_t name_size, const uint8_t *catalog) {
    struct ZuneArtistIndex *ix = dev->artist_index;
    if (!ix) return;
    int at = 0;
    while (at < ix->count && ix->rows[at].handle < handle) at++;
    uint8_t *copy = name_size ? malloc(name_size) : NULL;
    ZuneArtistIndexRow *rows = ix->count < ZUNE_ARTIST_INDEX_MAX
        ? realloc(ix->rows, ((size_t)ix->count + 1) * sizeof(*rows)) : NULL;
    if (rows) ix->rows = rows;
    if (!handle || handle == UINT32_MAX || ix->storage_id != dev->storage_id || !rows ||
        (name_size && (!name || !copy)) || (at < ix->count && ix->rows[at].handle == handle)) {
        free(copy);
        artist_index_drop(dev);
        return;
    }
    if (name_size) memcpy(copy, name, name_size);
    memmove(&ix->rows[at + 1], &ix->rows[at], (size_t)(ix->count - at) * sizeof(*rows));
    memset(&ix->rows[at], 0, sizeof(*rows));
    ix->rows[at].handle = handle;
    ix->rows[at].name = copy;
    ix->rows[at].name_size = name_size;
    if (catalog) {
        memcpy(ix->rows[at].catalog, catalog, 16);
        ix->rows[at].has_catalog = 1;
    }
    ix->count++;
}

#endif
