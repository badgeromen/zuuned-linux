/* Complete bounded ZMDB transport, shared by music scans and spoken state.
 * A raw 16-byte bulk request is followed by a 12-byte response header and
 * payload in chunks. This vendor 0x9217 sequence is not a standard PTP
 * transaction, so it uses the backend directly. Caller owns serialization.
 * Reading the database never authorizes mutation. Partial payloads fail closed.
 *
 * A busy device (a Classic hard drive, any Zune right after a large sync)
 * builds the database before it answers: the header is awaited in slices for
 * up to ZMDB_HEADER_WAIT_MS. Whatever goes wrong after the request went out,
 * the rest of the device's answer is drained, so the next PTP transaction does
 * not take it as its own. */
#include "zune_internal.h"
#include "zmdb.h"
#include <time.h>

/* The transaction ID the request carries; the device echoes it. */
#define ZMDB_TID             0x001F9203u
#define ZMDB_CHUNK           65536u
/* One header read; reads that only run out of time repeat up to
 * ZMDB_HEADER_WAIT_MS in all. */
#define ZMDB_HEADER_SLICE_MS 5000u
/* Draining after a failure stops when a read waits this long for nothing. */
#define ZMDB_DRAIN_SLICE_MS  2000u
/* Answers to earlier transactions skipped before the header. */
#define ZMDB_STALE_LIMIT     16

static long long zmdb_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* One bulk IN read. *slow says a failed read ran out its time (the device is
 * busy) rather than failing at once (stall, unplug). */
static int zmdb_read(const zune_usb_backend_t *be, zune_usb_handle_t *usb, uint8_t *buf,
                     uint32_t len, uint32_t *got, uint32_t timeout_ms, int *slow) {
    long long start = zmdb_now_ms();
    *got = 0;
    int ret = be->bulk_read(usb, usb->bulk_in_ep, buf, len, got, timeout_ms);
    if (ret != 0) *got = 0;
    if (slow) *slow = ret != 0 && zmdb_now_ms() - start >= (long long)(timeout_ms / 2);
    return ret;
}

/* 1 if buf holds a whole response container (12 to 32 bytes). */
static int zmdb_is_response(const uint8_t *buf, uint32_t got) {
    return got >= 12 && got <= 32 && zune_le32(buf) == got && zune_le16(buf + 4) == 3;
}

/* After a failed read the device may still send the rest of its answer.
 * Read and drop data until the response container, or until a read waits
 * ZMDB_DRAIN_SLICE_MS for nothing; at most about ZMDB_MAX_TOTAL bytes. */
static void zmdb_drain(const zune_usb_backend_t *be, zune_usb_handle_t *usb) {
    uint8_t *sink = malloc(ZMDB_CHUNK);
    if (!sink) return;
    uint64_t dropped = 0;
    const char *end = "nothing more arrived";
    for (uint32_t reads = 0; reads < ZMDB_MAX_TOTAL / ZMDB_CHUNK + 64; reads++) {
        uint32_t got = 0;
        if (zmdb_read(be, usb, sink, ZMDB_CHUNK, &got, ZMDB_DRAIN_SLICE_MS, NULL) != 0)
            break;
        if (got > ZMDB_CHUNK) { end = "the backend overran the buffer"; break; }
        if (zmdb_is_response(sink, got)) {
            ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "response 0x%04X consumed after the failed read",
                 zune_le16(sink + 6));
            end = "response consumed";
            break;
        }
        dropped += got;
    }
    ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "drained %llu bytes after the failed read (%s)",
         (unsigned long long)dropped, end);
    free(sink);
}

/* Read and drop the rest of an earlier transaction's DATA container. */
static int zmdb_discard(const zune_usb_backend_t *be, zune_usb_handle_t *usb,
                        uint8_t *sink, uint64_t remaining) {
    while (remaining > 0) {
        uint32_t want = remaining < ZMDB_CHUNK ? (uint32_t)remaining : ZMDB_CHUNK;
        uint32_t got = 0;
        if (zmdb_read(be, usb, sink, want, &got, 10000, NULL) != 0 || got == 0 || got > want)
            return -1;
        remaining -= got;
    }
    return 0;
}

int zune_zmdb_read_response(zune_usb_handle_t *usb, uint8_t header[12],
                            uint8_t **out_payload, uint32_t *out_len) {
    if (out_payload) *out_payload = NULL;
    if (out_len) *out_len = 0;
    if (!usb || !out_payload || !out_len || !usb->backend ||
        !usb->backend->bulk_read || !usb->backend->bulk_write) {
        zune_set_error("Invalid ZMDB transport");
        return -1;
    }
    const zune_usb_backend_t *be = usb->backend;
    uint8_t outep = usb->bulk_out_ep;
    uint8_t inep  = usb->bulk_in_ep;

    ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "using endpoints: OUT=0x%02x, IN=0x%02x",
            outep, inep);

    /* Step 1: Build 16-byte ZMDB request */
    uint8_t request[16] = {0};
    request[0]  = 0x10;    /* length (16) */
    request[4]  = 0x01;    /* command marker */
    request[6]  = 0x17;    /* opcode high byte */
    request[7]  = 0x92;    /* opcode low byte -> 0x1792 */
    request[8]  = 0x03;    /* music library object ID */
    request[9]  = 0x92;
    request[10] = 0x1f;
    request[12] = 0x01;    /* trailer */

    /* Step 2: Send request via bulk OUT */
    uint32_t transferred = 0;
    int ret = be->bulk_write(usb, outep, request, 16, &transferred, 5000);
    if (ret != 0 || transferred != 16) {
        zune_set_error("ZMDB request send failed (transferred=%u)", transferred);
        return -1;
    }
    ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "request sent (16 bytes)");

    /* Step 3: Wait 250ms for device to prepare response */
    usleep(250000);

    /* Step 4: Read first chunk (header + initial payload, up to 64KB). A busy
     * device answers late: reads that only run out of time are repeated up to
     * ZMDB_HEADER_WAIT_MS. Zero-length packets and answers to earlier
     * transactions still in the pipe are skipped. */
    uint8_t *first_chunk = malloc(ZMDB_CHUNK);
    if (!first_chunk) {
        zune_set_error("Out of memory for ZMDB first chunk");
        return -1;
    }

    long long started = zmdb_now_ms();
    int skipped = 0;
    for (;;) {
        int slow = 0;
        ret = zmdb_read(be, usb, first_chunk, ZMDB_CHUNK, &transferred, ZMDB_HEADER_SLICE_MS, &slow);
        long long waited = zmdb_now_ms() - started;
        if (ret != 0) {
            if (slow && waited < (long long)ZMDB_HEADER_WAIT_MS) {
                ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "no ZMDB header after %lld s; the device "
                     "may still be building it (waiting up to %u s)", waited / 1000,
                     ZMDB_HEADER_WAIT_MS / 1000);
                continue;
            }
            free(first_chunk);
            zmdb_drain(be, usb);
            if (slow)
                zune_set_error("ZMDB header read failed: no answer in %lld s", waited / 1000);
            else
                zune_set_error("ZMDB header read failed (transport error after %lld ms)", waited);
            return -1;
        }
        if (transferred > ZMDB_CHUNK) break;           /* refused below */
        int stale_data = transferred >= 12 && zune_le16(first_chunk + 4) == 2 &&
                         zune_le16(first_chunk + 6) != 0x9217 && zune_le32(first_chunk + 8) != ZMDB_TID;
        int stale_response = zmdb_is_response(first_chunk, transferred) &&
                             zune_le32(first_chunk + 8) != ZMDB_TID;
        if (transferred != 0 && !stale_data && !stale_response) break;
        if (++skipped > ZMDB_STALE_LIMIT) {
            free(first_chunk);
            zmdb_drain(be, usb);
            zune_set_error("ZMDB header read failed: more than %d stale packets before it",
                           ZMDB_STALE_LIMIT);
            return -1;
        }
        if (transferred == 0) continue;                /* a zero-length packet */
        ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "skipped a late %s 0x%04X of transaction %u "
             "before the ZMDB", stale_data ? "data container" : "response",
             zune_le16(first_chunk + 6), zune_le32(first_chunk + 8));
        uint32_t declared = zune_le32(first_chunk);
        if (stale_data && declared > transferred &&
            zmdb_discard(be, usb, first_chunk, (uint64_t)declared - transferred) != 0) {
            free(first_chunk);
            zmdb_drain(be, usb);
            zune_set_error("ZMDB header read failed: an earlier transaction's data did not end");
            return -1;
        }
    }

    /* The device refused the request: its whole answer is this response. */
    if (zmdb_is_response(first_chunk, transferred)) {
        uint16_t code = zune_le16(first_chunk + 6);
        free(first_chunk);
        zune_set_error("ZMDB read refused by the device (response 0x%04X)", code);
        return -1;
    }

    if (transferred < 12 || transferred > ZMDB_CHUNK) {
        free(first_chunk);
        zmdb_drain(be, usb);
        zune_set_error("ZMDB header read failed (got %u bytes)", transferred);
        return -1;
    }

    /* Step 5: Parse header — totalSize at offset 0 */
    uint32_t total_size = zune_le32(first_chunk);
    if (total_size <= 12 || total_size > ZMDB_MAX_TOTAL ||
        transferred > total_size || zune_le16(first_chunk + 4) != 2 ||
        zune_le16(first_chunk + 6) != 0x9217) {
        free(first_chunk);
        zmdb_drain(be, usb);
        zune_set_error("ZMDB invalid header or total size: %u", total_size);
        return -1;
    }

    uint32_t payload_size = total_size - 12;
    ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "totalSize=%u, payloadSize=%u, first chunk=%u bytes",
            total_size, payload_size, transferred);
    if (header) memcpy(header, first_chunk, 12);

    /* Step 6: Allocate full payload buffer and copy what we already have */
    uint8_t *payload = malloc(payload_size);
    if (!payload) {
        free(first_chunk);
        zmdb_drain(be, usb);
        zune_set_error("Out of memory for ZMDB payload (%u bytes)", payload_size);
        return -1;
    }

    /* The first chunk contains 12-byte header + initial payload data */
    uint32_t first_payload = transferred - 12;
    /* Header validation above guarantees this fits the declared payload. */
    memcpy(payload, first_chunk + 12, first_payload);
    free(first_chunk);

    /* Step 7: Read remaining payload in 64KB chunks. A failed or short read
     * drains the rest of the answer. */
    uint32_t received = first_payload;
    while (received < payload_size) {
        uint32_t chunk = payload_size - received;
        if (chunk > ZMDB_CHUNK) chunk = ZMDB_CHUNK;

        transferred = 0;
        ret = be->bulk_read(usb, inep, payload + received, chunk,
                            &transferred, 10000);
        if (ret != 0 || transferred > chunk || transferred == 0) {
            ZLOG(ZUNE_CHATTER_SCREAM, "libzune-zmdb", "read error at %u/%u",
                    received, payload_size);
            free(payload);
            zmdb_drain(be, usb);
            zune_set_error("ZMDB read incomplete: got %u of %u bytes", received, payload_size);
            return -1;
        }
        received += transferred;
    }

    /* Step 8: Consume the device's 12-byte OK response. A payload that ends on
     * a packet boundary is followed by a zero-length packet first, and a busy
     * device can answer after more than 100 ms. A response left unread is
     * taken by the next PTP transaction as its own, whose real data then
     * blocks the pipe: the device stops accepting commands (Draco,
     * 2026-10-19). Stop at the response, or when nothing more arrives. The
     * PTP layer skips a response that comes later still (its transaction ID
     * is this request's). */
    for (int reads = 0; reads < 4; reads++) {
        uint8_t tail[512];
        uint32_t got = 0;
        if (be->bulk_read(usb, inep, tail, sizeof(tail), &got, 1000) != 0) {
            ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "no response after the payload");
            break;
        }
        if (got == 0) {
            ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "zero-length packet after the payload");
            continue;
        }
        if (got >= 12 && got <= sizeof(tail) && zune_le16(tail + 4) == 3) {
            uint16_t code = zune_le16(tail + 6);
            if (code == 0x2001)
                ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "response OK consumed");
            else
                ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "response 0x%04X after the payload", code);
            break;
        }
        ZLOG(ZUNE_CHATTER_SHOUT, "libzune-zmdb", "discarded %u unexpected bytes after the payload", got);
    }

    ZLOG(ZUNE_CHATTER_WHISPER, "libzune-zmdb", "received %u/%u bytes", received, payload_size);

    *out_payload = payload;
    *out_len = received;
    return 0;
}

int zune_zmdb_read_payload(zune_usb_handle_t *usb, uint8_t **out_payload,
                          uint32_t *out_len) {
    return zune_zmdb_read_response(usb, NULL, out_payload, out_len);
}
