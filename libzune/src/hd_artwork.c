/* Public native HD artist content. All USB belongs to the caller's serial owner. */
#include "zune_internal.h"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "hd/hd_network_probe.h"
#include "hd/hd_http_init.h"
#include "hd/hd_art_gallery.h"
#include "hd/hd_artist_binding.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "hd/hd_artist_index.h"

static int hd_guid(const char *text, uint8_t wire[16]) {
    uint8_t raw[16]; size_t n = 0;
    if (!text || strnlen(text, 37) != 36) return -1;
    for (unsigned i = 0; i < 36;) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (text[i++] != '-') return -1;
            continue;
        }
        unsigned value = 0;
        for (unsigned j = 0; j < 2; j++) {
            unsigned char c = (unsigned char)tolower((unsigned char)text[i++]);
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return -1;
            value = value * 16 + (c <= '9' ? c - '0' : c - 'a' + 10);
        }
        raw[n++] = (uint8_t)value;
    }
    if (n != 16 || !hd_bind_nonzero(raw)) return -1;
    static const unsigned order[16] = {3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
    for (unsigned i = 0; i < 16; i++) wire[i] = raw[order[i]];
    return 0;
}

static int hd_name(const char *name) {
    char escaped[1537];
    if (!name || !*name || hdis_xml_name(name, escaped)) return -1;
    size_t n = strlen(name), i = 0;
    while (i < n && (unsigned char)name[i] <= 32) i++;
    return i == n ? -1 : 0;
}

static int hd_sink_emit(void *opaque, const uint8_t *bytes, size_t size) {
    (void)opaque; (void)bytes; (void)size; return -1;
}

static int hd_prepare(const ZuneHDArtConfig *c, HdImageServer *s,
                      HdImageEmit emit, void *opaque) {
    uint8_t guid[16]; HdImageAsset assets[HDIS_ASSETS] = {0};
    size_t members[HDIS_GALLERY_MAX] = {2,3,4,5,6,7};
    if (!c || c->version != ZUNE_HD_ART_API_VERSION || hd_name(c->artist_name) ||
        hd_guid(c->catalog_guid, guid) || c->gallery_count > ZUNE_HD_ART_GALLERY_MAX ||
        c->duration_ms < 1000 || c->duration_ms > 360000 ||
        (!c->biography && c->biography_size) ||
        (c->biography && (!c->biography_size || c->biography_size > HDIS_BIO_MAX))) return -1;
    size_t count = c->gallery_count + 2;
    for (size_t i = 0; i < count; i++) {
        const ZuneHDArtImage *image = i == 0 ? &c->background : i == 1 ? &c->thumbnail : &c->gallery[i-2];
        if (hd_guid(image->guid, guid) || hd_art_jpeg_decode(image->jpeg, image->size)) return -1;
        memcpy(assets[i].guid, image->guid, 37);
        assets[i].jpeg = image->jpeg; assets[i].jpeg_n = image->size;
    }
    if (hd_image_server_init(s, 0xc0a83764, c->catalog_guid,
            c->background.jpeg, c->background.size, emit, opaque) ||
        strcasecmp(s->image_guid, c->background.guid) ||
        hd_image_server_set_asset_roles(s, assets, count, 0, 1, members, c->gallery_count) ||
        hd_image_server_set_artist(s, c->artist_name)) return -1;
    if (c->biography) {
        size_t i = 0;
        while (i < c->biography_size && (c->biography[i] == ' ' || c->biography[i] == '\t' ||
               c->biography[i] == '\r' || c->biography[i] == '\n')) i++;
        if (i == c->biography_size || hd_image_server_set_biography(s, c->biography, c->biography_size)) return -1;
    }
    return 0;
}

ZuneHDArtStatus zune_hd_art_validate(const ZuneHDArtConfig *config) {
    zune_clear_error();
    HdImageServer *s = calloc(1, sizeof(*s));
    int failed = !s || hd_prepare(config, s, hd_sink_emit, NULL);
    free(s);
    if (failed) zune_set_error("Invalid HD artist content: check UTF-8, UUIDs, JPEGs and limits");
    return failed ? ZUNE_HD_ART_INVALID : ZUNE_HD_ART_OK;
}

typedef struct {
    ZuneDevice *dev;
    HdImageServer server;
    HdNetworkState *network;
    ZuneHDArtReady ready;
    void *ready_context;
    ZuneHDArtProgress progress;
    void *progress_context;
    ZuneHDArtResult *result;
    int ready_failed;
    int biography_required;
    int64_t last_activity;
    unsigned last_completed, last_requests;
    int content_complete_logged;
    int64_t started_at;
    unsigned logged_requests, logged_dns;
    /* Other artists answered in this session (zune_hd_art_serve_with). */
    HdImageServer *others;
    HdImageServer **table;
    size_t other_count;
} HdPublicSession;

static void hd_progress(HdPublicSession *s) {
    ZuneHDArtResult *r = s->result;
    r->asset_count = s->server.asset_count;
    r->http_requests = s->server.requests;
    r->biography_requests = s->server.biography_requests;
    r->biography_acknowledged = s->server.biography_completed;
    for (size_t i = 0; i < r->asset_count; i++) {
        memcpy(r->assets[i].guid, s->server.assets[i].guid, 37);
        r->assets[i].requests = s->server.asset_requests[i];
        r->assets[i].acknowledged = s->server.asset_completed[i];
    }
    if (s->progress) s->progress(r, s->progress_context);
}

static int hd_public_emit(void *opaque, const uint8_t *bytes, size_t size) {
    HdPublicSession *s = opaque;
    return s->network ? hd_network_emit(s->network, 0x21, bytes, size) : -1;
}

static int hd_public_ready(HdPublicSession *s, HdNetworkState *network) {
    s->network = network;
    if (!s->result->ready_called) {
        s->result->ready_called = 1;
        int rc = s->ready(s->dev, s->ready_context);
        if (rc || s->dev->hd_transport_uncertain || ZUNE_FLAG_GET(s->dev->disconnecting) || ZUNE_FLAG_GET(s->dev->cancel_requested)) {
            s->ready_failed = 1;
            if (rc == -2 || s->dev->hd_transport_uncertain) network->callback_transport_uncertain = 1;
            return -1;
        }
        /* READY may finish long before the first HTTP request. Notify the
         * caller of that transition even when every request counter is zero. */
        hd_progress(s);
    }
    return s->ready_failed ? -1 : 0;
}

static int hd_complete(HdPublicSession *s, int64_t now) {
    unsigned done = s->server.image_completed + s->server.biography_completed;
    unsigned others_asked = 0;
    for (size_t i = 0; i < s->other_count; i++) {
        done += s->others[i].image_completed + s->others[i].biography_completed;
        others_asked += s->others[i].catalog_requests;
    }
    if (done != s->last_completed || s->server.requests != s->last_requests) {
        s->last_completed = done; s->last_requests = s->server.requests;
        s->last_activity = now; hd_progress(s);
    }
    if (s->server.distinct_assets_completed != s->server.asset_count ||
        (s->biography_required && !s->server.biography_completed)) return 0;
    if (!s->content_complete_logged) {
        unsigned active = 0;
        for (size_t i = 0; i < HDIS_FLOWS; i++) active += !!s->server.flow[i].active;
        ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "all %zu images acknowledged; elapsed=%lldms active-connections=%u",
             s->server.asset_count, (long long)(now - s->started_at), active);
        s->content_complete_logged = 1;
    }
    /* A refresh of other artists comes as bursts a second or two apart:
     * once one was asked for, wait longer before calling the session quiet. */
    if (now < s->last_activity || now - s->last_activity < (others_asked ? 8000 : 3000)) return 0;
    int active = 0;
    for (size_t i = 0; i < HDIS_FLOWS; i++) {
        HdImageFlow *f = &s->server.flow[i];
        if (!f->active) continue;
        active = 1;
        /* Pavo keeps an established proxy connection open without a request.
         * After full delivery and the quiet period, gracefully FIN only idle
         * connections. Never cut off a partial request or an unacknowledged
         * response. Normal ACK/retransmit handling drains the FIN before the
         * existing orderly PPP teardown. */
        if (f->established && !f->pending && !f->response && !f->request_n && !f->fin_sent) {
            f->fin_sent = 1;
            ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "closing idle connection after acknowledged delivery");
            if (hdis_tcp(&s->server, f, 0x11, NULL, 0, 1) < 0) return -1;
        }
    }
    return !active;
}

/* Debug detail: what the HD asked for. The server keeps printable ASCII
 * request lines only (catalog paths and IDs, no image or auth bytes). */
static void hd_log_requests(HdPublicSession *s) {
    if (s->server.dns_queries != s->logged_dns) {
        s->logged_dns = s->server.dns_queries;
        ZLOG(ZUNE_CHATTER_WHISPER, "hd-artwork", "dns %s", s->server.last_dns);
    }
    if (s->server.requests != s->logged_requests) {
        s->logged_requests = s->server.requests;
        ZLOG(ZUNE_CHATTER_WHISPER, "hd-artwork", "request %s", s->server.last_request);
    }
}

/* While the HD keeps requesting, the session stays open past its duration
 * (within the network layer's hold cap): no new request or acknowledgement
 * for this long and the duration applies again. */
#define HD_ART_HOLD_GRACE_MS 20000

static int hd_public_packet(HdNetworkState *network, void *opaque, const uint8_t *bytes, size_t size) {
    HdPublicSession *s = opaque;
    if (hd_public_ready(s, network) || hd_image_server_packet(&s->server, bytes, size)) return -1;
    hd_log_requests(s);
    int done = hd_complete(s, HD_TUNNEL_NOW_MS());
    if (s->server.requests) network->hold_until = s->last_activity + HD_ART_HOLD_GRACE_MS;
    return done;
}

static void hd_reply_text(char *out, size_t size, int sent, uint16_t response,
                          int count, const uint32_t reply[5]) {
    if (!sent) { snprintf(out, size, "not sent"); return; }
    if (!response) { snprintf(out, size, "no reply"); return; }
    int used = snprintf(out, size, "0x%04X(", response);
    for (int i = 0; i < count && used > 0 && (size_t)used < size; ++i)
        used += snprintf(out+used, size-(size_t)used, "%s%u", i ? "," : "", reply[i]);
    if (used > 0 && (size_t)used < size) snprintf(out+used, size-(size_t)used, ")");
}

/* One line per session with the stream's own replies: they explain a refused
 * open or a failed close. Header values and counts only, never payloads. */
static void hd_log_control(const HdNetworkControl *c, const char *failure, int64_t elapsed) {
    char open[64], end[32], close[64];
    hd_reply_text(open, sizeof(open), c->open_sent, c->open_response, c->open_count, c->open_reply);
    hd_reply_text(close, sizeof(close), c->close_sent, c->close_response, c->close_count, c->close_reply);
    if (!c->end_sent) snprintf(end, sizeof(end), "not sent");
    else if (!c->end_response) snprintf(end, sizeof(end), "no reply");
    else snprintf(end, sizeof(end), "0x%04X", c->end_response);
    int odd = strcmp(failure, "complete") && strcmp(failure, "deadline") && strcmp(failure, "observation-incomplete");
    ZLOG(odd ? ZUNE_CHATTER_SHOUT : ZUNE_CHATTER_TALK, "hd-artwork",
         "stream open %s; mode end %s; close %s; polls=%u sends=%u elapsed=%lldms held=%lldms outcome=%s",
         open, end, close, c->polls, c->sends, (long long)elapsed, (long long)c->held_ms, failure);
}

static int hd_public_tick(HdNetworkState *network, void *opaque, int64_t now) {
    HdPublicSession *s = opaque;
    if (now < 0) return -1;
    if (!network->local_ipcp || !network->peer_ipcp || network->frame_length || network->frame_escaped) return 0;
    if (hd_public_ready(s, network) || hd_image_server_tick(&s->server, (uint64_t)now)) return -1;
    int done = hd_complete(s, now);
    if (s->server.requests) network->hold_until = s->last_activity + HD_ART_HOLD_GRACE_MS;
    return done;
}

/* A Zune HD can answer the stream open OK with a nonzero second parameter
 * while it is still busy after the previous session: (0,65536,2) and
 * (0,196608,2) were seen, after 8 to 14 back-to-back sessions. Nothing opens
 * (no READY, no requests) and the stream close is accepted. On hardware
 * (October 23) the same session opened normally after a 10 s pause and
 * delivered every image, so the whole session is retried after growing
 * pauses. Cancellation and disconnection end a pause at once. */
static const unsigned hd_busy_pause_ms[] = {5000, 10000, 20000, 40000};

/* After a session ended by its deadline, or one whose link never came up,
 * the next session on this connection starts only after this rest: a cut
 * mid-transfer left the HD unable to start the next one (October 27 harness,
 * October 31 sync), and a 10 s pause cleared a busy HD (October 23). */
#define HD_ART_REST_MS 10000

static int hd_pause(ZuneDevice *dev, unsigned ms) {
    int64_t start = HD_TUNNEL_NOW_MS();
    if (start < 0) return -1;
    for (;;) {
        if (ZUNE_FLAG_GET(dev->cancel_requested) || ZUNE_FLAG_GET(dev->disconnecting)) return -1;
        int64_t now = HD_TUNNEL_NOW_MS();
        if (now < start) return -1;
        if (now - start >= (int64_t)ms) return 0;
        HD_TUNNEL_PAUSE();
    }
}

/* Report another catalog's requests and acknowledgements; the session's own
 * outcome stands for one that the HD never asked for or only partly got. */
static void hd_other_result(const HdImageServer *o, const ZuneHDArtConfig *c,
                            const ZuneHDArtResult *session, ZuneHDArtResult *r) {
    memset(r, 0, sizeof(*r));
    r->ready_called = session->ready_called;
    r->network_closed = session->network_closed;
    r->transport_uncertain = session->transport_uncertain;
    r->safe_to_continue = session->safe_to_continue;
    r->http_requests = o->catalog_requests;
    r->biography_requests = o->biography_requests;
    r->biography_acknowledged = o->biography_completed;
    r->asset_count = o->asset_count;
    for (size_t i = 0; i < o->asset_count; i++) {
        memcpy(r->assets[i].guid, o->assets[i].guid, 37);
        r->assets[i].requests = o->asset_requests[i];
        r->assets[i].acknowledged = o->asset_completed[i];
    }
    int complete = o->distinct_assets_completed == o->asset_count &&
        (!c->biography || o->biography_completed);
    r->status = complete ? ZUNE_HD_ART_OK
        : session->status == ZUNE_HD_ART_OK ? ZUNE_HD_ART_PARTIAL : session->status;
}

ZuneHDArtStatus zune_hd_art_serve(ZuneDevice *dev, const ZuneHDArtConfig *config,
    ZuneHDArtReady ready, void *ready_context, ZuneHDArtProgress progress,
    void *progress_context, ZuneHDArtResult *result) {
    zune_clear_error();
    return zune_hd_art_serve_with(dev, config, NULL, 0, ready, ready_context,
                                  progress, progress_context, result, NULL);
}

ZuneHDArtStatus zune_hd_art_serve_with(ZuneDevice *dev, const ZuneHDArtConfig *config,
    const ZuneHDArtConfig *others, size_t other_count,
    ZuneHDArtReady ready, void *ready_context, ZuneHDArtProgress progress,
    void *progress_context, ZuneHDArtResult *result, ZuneHDArtResult *other_results) {
    zune_clear_error();
    if (!result) return ZUNE_HD_ART_INVALID;
    memset(result, 0, sizeof(*result)); result->status = ZUNE_HD_ART_INVALID;
    /* Validate the count before touching the caller's results array. */
    if (other_count && (!others || !other_results || other_count >= HDIS_CATALOGS_MAX)) {
        zune_set_error("Other HD catalogs need content and results, at most %d", HDIS_CATALOGS_MAX - 1);
        return result->status;
    }
    if (other_count) memset(other_results, 0, other_count * sizeof(*other_results));
    for (size_t i = 0; i < other_count; i++) other_results[i].status = ZUNE_HD_ART_INVALID;
    result->safe_to_continue = dev && !dev->hd_transport_uncertain && !ZUNE_FLAG_GET(dev->disconnecting);
    if (!dev || !ready) return result->status;
    if (dev->hd_art_active || dev->hd_transport_uncertain || ZUNE_FLAG_GET(dev->disconnecting)) {
        result->safe_to_continue = 0;
        result->transport_uncertain = dev->hd_transport_uncertain;
        return result->status;
    }
    if (dev->device_family != ZUNE_FAMILY_PAVO) return result->status = ZUNE_HD_ART_UNSUPPORTED;
    if (ZUNE_FLAG_GET(dev->cancel_requested)) return result->status = ZUNE_HD_ART_CANCELLED;
    if (!dev->mtpz_authenticated) return result->status;
    HdPublicSession *s = calloc(1, sizeof(*s));
    if (!s) return result->status;
    s->dev = dev; s->ready = ready; s->ready_context = ready_context;
    s->progress = progress; s->progress_context = progress_context; s->result = result;
    if (hd_prepare(config, &s->server, hd_public_emit, s)) {
        zune_set_error("Invalid HD artist content"); free(s); return result->status;
    }
    if (other_count) {
        s->others = calloc(other_count, sizeof(*s->others));
        s->table = calloc(other_count + 1, sizeof(*s->table));
        int bad = !s->others || !s->table;
        for (size_t i = 0; !bad && i < other_count; i++)
            bad = hd_prepare(&others[i], &s->others[i], hd_sink_emit, NULL) != 0;
        if (!bad) {
            s->table[0] = &s->server;
            for (size_t i = 0; i < other_count; i++) s->table[i + 1] = &s->others[i];
            bad = hd_image_server_bind_catalogs(&s->server, s->table, other_count + 1) != 0;
        }
        if (bad) {
            zune_set_error("Invalid HD content for another artist, or catalog and image IDs repeat across artists");
            free(s->others); free(s->table); free(s); return result->status;
        }
        s->other_count = other_count;
    }
    s->biography_required = config->biography != NULL;
    s->last_activity = HD_TUNNEL_NOW_MS();
    s->started_at = s->last_activity;
    if (s->last_activity < 0) { free(s->others); free(s->table); free(s); return result->status; }
    s->server.now = (uint64_t)s->last_activity;
    /* Protocol diagnostics contain no auth material; private payloads never logged.
     * /dev/null avoids growing temp files or exposing artists via default stdout. */
    FILE *out = fopen("/dev/null", "w");
    if (!out) { free(s->others); free(s->table); free(s); return result->status = ZUNE_HD_ART_IO_ERROR; }
    dev->hd_art_active = 1;
    result->status = ZUNE_HD_ART_PARTIAL; result->safe_to_continue = 0;
    hd_progress(s);
    int uncertain = 0, clean = 0;
    const char *failure = "initialization";
    char diagnostic[256] = {0};
    const unsigned retries = sizeof(hd_busy_pause_ms) / sizeof(*hd_busy_pause_ms);
    {
        int64_t now = HD_TUNNEL_NOW_MS();
        if (now >= 0 && dev->hd_art_rest_until > now) {
            unsigned rest = (unsigned)(dev->hd_art_rest_until - now);
            ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "the previous session was cut short; "
                 "waiting %u s before opening the next", (rest + 999) / 1000);
            if (hd_pause(dev, rest)) {
                result->status = ZUNE_HD_ART_CANCELLED;
                result->safe_to_continue = !ZUNE_FLAG_GET(dev->disconnecting);
                goto finished;
            }
        }
        dev->hd_art_rest_until = 0;
    }
    for (unsigned attempt = 0;; ++attempt) {
        uncertain = 0; clean = 0; failure = "initialization"; diagnostic[0] = 0;
        int64_t attempt_start = HD_TUNNEL_NOW_MS();
        if (attempt_start < 0) { result->status = ZUNE_HD_ART_IO_ERROR; result->safe_to_continue = 1; break; }
        s->last_activity = attempt_start; s->server.now = (uint64_t)attempt_start;
        if (hd_http_init_full_ex(dev, out, NULL, &uncertain)) {
            snprintf(diagnostic, sizeof(diagnostic), "response=0x%04X", dev->ptp.last_response);
            result->status = ZUNE_FLAG_GET(dev->cancel_requested) ? ZUNE_HD_ART_CANCELLED : ZUNE_HD_ART_IO_ERROR;
            result->safe_to_continue = !uncertain && !ZUNE_FLAG_GET(dev->disconnecting) && !ZUNE_FLAG_GET(dev->cancel_requested);
            break;
        }
        failure = "not-started";
        HdNetworkControl control;
        int rc = hd_network_probe_run_control(dev, out, NULL, hd_public_packet, hd_public_tick,
                s, 1, config->duration_ms, &uncertain, &clean, &failure, diagnostic, sizeof(diagnostic), &control);
        int64_t finished = HD_TUNNEL_NOW_MS();
        hd_log_control(&control, failure, finished >= attempt_start ? finished - attempt_start : 0);
        result->network_closed = clean;
        result->safe_to_continue = clean && !uncertain && !ZUNE_FLAG_GET(dev->disconnecting) && !ZUNE_FLAG_GET(dev->cancel_requested);
        int busy = !strcmp(failure, "tunnel-open-unexpected") && result->safe_to_continue && !result->ready_called;
        /* The stream opened but the HD never brought the link up: nothing
         * was served and the stream closed in order. Same retries. */
        int linkless = !strcmp(failure, "link-not-started") && result->safe_to_continue && !result->ready_called;
        if ((busy || linkless) && attempt < retries) {
            ZLOG(ZUNE_CHATTER_SHOUT, "hd-artwork", "%s; nothing was served; retrying in %u s (retry %u of %u)",
                 busy ? "the Zune HD is still busy and refused the stream open"
                      : "the Zune HD opened the stream but did not start its network link",
                 hd_busy_pause_ms[attempt] / 1000, attempt + 1, retries);
            if (!hd_pause(dev, hd_busy_pause_ms[attempt])) continue;
            failure = "cancelled";
        }
        if (!strcmp(failure, "deadline") || !strcmp(failure, "link-not-started")) {
            int64_t now = HD_TUNNEL_NOW_MS();
            if (now >= 0) dev->hd_art_rest_until = now + HD_ART_REST_MS;
        }
        if (ZUNE_FLAG_GET(dev->cancel_requested)) result->status = ZUNE_HD_ART_CANCELLED;
        else if (!result->ready_called || s->ready_failed || uncertain || !clean || (rc && strcmp(failure, "deadline") &&
                 strcmp(failure, "observation-incomplete"))) result->status = ZUNE_HD_ART_IO_ERROR;
        else if (s->server.distinct_assets_completed == s->server.asset_count &&
                 (!s->biography_required || s->server.biography_completed)) result->status = ZUNE_HD_ART_OK;
        else result->status = ZUNE_HD_ART_PARTIAL;
        break;
    }
finished:
    /* The HD may file, prune or update artist entries during or after a
     * catalog session: read every artist again at the next lookup. */
    artist_index_drop(dev);
    if (!result->safe_to_continue) dev->hd_transport_uncertain = 1;
    result->transport_uncertain = uncertain || dev->hd_transport_uncertain;
    dev->hd_art_active = 0;
    hd_progress(s);
    unsigned asked = 0, delivered = 0;
    for (size_t i = 0; i < s->other_count; i++) {
        hd_other_result(&s->others[i], &others[i], result, &other_results[i]);
        asked += s->others[i].catalog_requests != 0;
        delivered += other_results[i].status == ZUNE_HD_ART_OK;
    }
    if (asked)
        ZLOG(ZUNE_CHATTER_TALK, "hd-artwork", "the HD also asked for %u other artist%s; %u got every image",
             asked, asked == 1 ? "" : "s", delivered);
    fclose(out); free(s->others); free(s->table); free(s);
    if (result->status == ZUNE_HD_ART_IO_ERROR)
        zune_set_error("HD artwork session failed: %s (ready=%d; %s)", failure, result->ready_called, diagnostic);
    return result->status;
}

static int hd_equal_name(const char *a, const char *b) {
    while (*a && (unsigned char)*a <= 32) a++;
    while (*b && (unsigned char)*b <= 32) b++;
    size_t na = strlen(a), nb = strlen(b);
    while (na && (unsigned char)a[na-1] <= 32) na--;
    while (nb && (unsigned char)b[nb-1] <= 32) nb--;
    if (na != nb) return 0;
    for (size_t i = 0; i < na; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 'a'-'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a'-'A';
        if (ca != cb) return 0;
    }
    return 1;
}

/* Strict conversion preserves supplementary Unicode rather than normalizing an
 * identity through the legacy UCS-2 replacement behavior. */
static char *hd_read_name(const uint8_t *p, size_t n) {
    size_t used = 0;
    if (hd_art_string(p, n, &used) || used != n) return NULL;
    char *text = calloc(1, 1021); if (!text) return NULL;
    size_t out = 0;
    for (size_t i = 0; i+1 < p[0]; i++) {
        uint32_t cp = hd_art_u16(p+1+2*i);
        if (cp >= 0xd800 && cp <= 0xdbff) cp = 0x10000 + ((cp-0xd800)<<10) + (hd_art_u16(p+1+2*++i)-0xdc00);
        if (cp < 0x80) text[out++] = (char)cp;
        else if (cp < 0x800) { text[out++] = (char)(0xc0|(cp>>6)); text[out++] = (char)(0x80|(cp&63)); }
        else if (cp < 0x10000) { text[out++] = (char)(0xe0|(cp>>12)); text[out++] = (char)(0x80|((cp>>6)&63)); text[out++] = (char)(0x80|(cp&63)); }
        else { text[out++] = (char)(0xf0|(cp>>18)); text[out++] = (char)(0x80|((cp>>12)&63)); text[out++] = (char)(0x80|((cp>>6)&63)); text[out++] = (char)(0x80|(cp&63)); }
    }
    return text;
}

static int hd_name_wire(const char *text, uint8_t wire[511], size_t *size) {
    size_t at = 1, count = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p;) {
        uint32_t cp = *p++; unsigned tail = 0;
        if (cp >= 0xf0) { cp &= 7; tail = 3; }
        else if (cp >= 0xe0) { cp &= 15; tail = 2; }
        else if (cp >= 0xc0) { cp &= 31; tail = 1; }
        while (tail--) cp = (cp<<6) | (*p++ & 63);
        if (count + (cp >= 0x10000 ? 2 : 1) > 254) return -1;
        if (cp >= 0x10000) {
            cp -= 0x10000; uint16_t high = (uint16_t)(0xd800 | (cp>>10));
            wire[at++] = (uint8_t)high; wire[at++] = (uint8_t)(high>>8); count++;
            cp = 0xdc00 | (cp & 1023);
        }
        wire[at++] = (uint8_t)cp; wire[at++] = (uint8_t)(cp>>8); count++;
    }
    wire[at++] = 0; wire[at++] = 0; wire[0] = (uint8_t)(count+1); *size = at; return 0;
}

static void hd_prop(uint8_t *data, size_t *pos, uint16_t prop, uint16_t type, const void *bytes, size_t size) {
    memset(data+*pos, 0, 4); *pos += 4;
    data[(*pos)++] = (uint8_t)prop; data[(*pos)++] = (uint8_t)(prop>>8);
    data[(*pos)++] = (uint8_t)type; data[(*pos)++] = (uint8_t)(type>>8);
    memcpy(data+*pos, bytes, size); *pos += size;
}

/* Keep transport failures distinct from a fully received but invalid property. */
static int hd_artist_read(ZuneDevice *dev, uint32_t handle, uint16_t prop,
    uint8_t **data, uint32_t *size, ZuneHDArtistResult *result) {
    int rc = mtp_get_object_prop_value(&dev->ptp, handle, prop, data, size);
    if (rc && hd_cli_transaction_uncertain(rc, dev->ptp.last_response))
        result->transport_uncertain = 1;
    return rc;
}

/* Prefer the research graph's existing Artists association. Ordinary Zuuned
 * creates artists at storage root, which is also valid after complete verified
 * absence of that association. Never invent a shared folder or bypass a read
 * failure. No USB writes occur during this lookup. */
static int hd_artist_parent(ZuneDevice *dev, uint32_t *parent, ZuneHDArtistResult *result) {
    uint32_t *ids = NULL; int count = 0; *parent = 0;
    int rc = mtp_get_object_handles(&dev->ptp, dev->storage_id, MTP_OFC_Association, 0, &ids, &count);
    if (rc && hd_cli_transaction_uncertain(rc, dev->ptp.last_response)) result->transport_uncertain = 1;
    if (rc || count < 0 || count > 65536 || (count && !ids)) { free(ids); return -1; }
    for (int i = 0; i < count; i++) {
        uint8_t *data = NULL; uint32_t n = 0;
        if (!ids[i] || ids[i] == UINT32_MAX || ZUNE_FLAG_GET(dev->cancel_requested)) { free(ids); return -1; }
        for (int j = 0; j < i; j++) if (ids[i] == ids[j]) { free(ids); return -1; }
        if (hd_artist_read(dev, ids[i], MTP_OPC_ObjectFileName, &data, &n, result)) { free(data); free(ids); return -1; }
        char *name = hd_read_name(data, n); free(data); data = NULL;
        if (!name) { free(ids); return -1; }
        int match = !strcmp(name, "Artists"); free(name);
        if (!match) continue;
        if (hd_artist_read(dev, ids[i], MTP_OPC_ParentObject, &data, &n, result) || !data || n != 4) { free(data); free(ids); return -1; }
        uint32_t value = hd_art_u32(data); free(data);
        if (!value || value == UINT32_MAX) { if (*parent) { free(ids); return -1; } *parent = ids[i]; }
    }
    free(ids);
    if (!*parent) return 0;
    const uint16_t props[2] = {MTP_OPC_StorageID, MTP_OPC_ObjectFormat};
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *data = NULL; uint32_t n = 0;
        rc = hd_artist_read(dev, *parent, props[i], &data, &n, result);
        int valid = !rc && data && (i ? n == 2 && hd_art_u16(data) == MTP_OFC_Association : n == 4 && hd_art_u32(data) == dev->storage_id);
        free(data); if (!valid) return -1;
    }
    return 0;
}

ZuneHDArtStatus zune_hd_art_ensure_artist(ZuneDevice *dev, const char *name,
    const char *catalog_guid, ZuneHDArtistResult *result) {
    zune_clear_error();
    uint8_t guid[16], name_wire[511]; size_t name_size = 0;
    if (!result) return ZUNE_HD_ART_INVALID;
    memset(result, 0, sizeof(*result));
    if (!dev || hd_name(name) || hd_guid(catalog_guid, guid) || hd_name_wire(name, name_wire, &name_size)) return ZUNE_HD_ART_INVALID;
    if (dev->device_family != ZUNE_FAMILY_PAVO) return ZUNE_HD_ART_UNSUPPORTED;
    if (ZUNE_FLAG_GET(dev->cancel_requested)) return ZUNE_HD_ART_CANCELLED;
    if (!dev->mtpz_authenticated || dev->hd_transport_uncertain || ZUNE_FLAG_GET(dev->disconnecting) || !dev->storage_id || !dev->serial || !*dev->serial) return ZUNE_HD_ART_INVALID;
    const char *stage = "artist inventory";
    /* Every artist's name and catalog ID from the connection's index: one
     * handle listing when nothing changed (src/hd/hd_artist_index.h). */
    for (int attempt = 0;; attempt++) {
        int status = 0, reused = 0, conflict = 0;
        uint32_t found = 0;
        struct ZuneArtistIndex *ix = artist_index_get(dev, 1, &status, &reused);
        if (!ix) {
            if (status == ZUNE_ARTIST_INDEX_READ && hd_cli_transaction_uncertain(-1, dev->ptp.last_response))
                result->transport_uncertain = 1;
            goto failure;
        }
        for (int i = 0; i < ix->count; i++) {
            const ZuneArtistIndexRow *row = &ix->rows[i];
            char *candidate = hd_read_name(row->name, row->name_size);
            if (!candidate || !*candidate) { free(candidate); artist_index_drop(dev); goto failure; }
            int same = hd_equal_name(candidate, name); free(candidate);
            int same_guid = !memcmp(row->catalog, guid, 16);
            if (same) {
                if (found || !same_guid) conflict = 1;
                found = row->handle;
            } else if (same_guid) conflict = 1;
        }
        if (conflict) { zune_set_error("Artist catalog identity conflicts with existing device objects; no changes made"); return ZUNE_HD_ART_IDENTITY_CONFLICT; }
        if (ZUNE_FLAG_GET(dev->cancel_requested)) return ZUNE_HD_ART_CANCELLED;
        if (!found) break;
        /* Albums are linked to the artist this returns: its name and catalog
         * ID are read live. One that differs from the index means the index
         * is stale: read every artist again, once. */
        uint8_t *live_name = NULL, *live_guid = NULL; uint32_t name_length = 0, guid_length = 0;
        if (hd_artist_read(dev, found, MTP_OPC_Name, &live_name, &name_length, result) ||
            hd_artist_read(dev, found, 0xda97, &live_guid, &guid_length, result)) {
            free(live_name); free(live_guid); goto failure;
        }
        int agrees = live_name && live_guid && guid_length == 16 &&
            artist_index_agrees(dev, found, live_name, name_length, live_guid);
        free(live_name); free(live_guid);
        if (agrees) { result->handle = found; return ZUNE_HD_ART_OK; }
        artist_index_drop(dev);
        if (!reused || attempt) goto failure;   /* changed while being read */
    }
    uint8_t props[1200] = {4,0,0,0}, filename[511], zero = 0;
    uint32_t parent = 0;
    stage = "artist parent inventory";
    if (hd_artist_parent(dev, &parent, result)) goto failure;
    char filename_text[261]; size_t pos = 4, filename_size = 0;
    snprintf(filename_text, sizeof(filename_text), "%s.art", name);
    if (hd_name_wire(filename_text, filename, &filename_size)) return ZUNE_HD_ART_INVALID;
    hd_prop(props, &pos, 0xdab0, PTP_DTC_UINT8, &zero, 1);
    hd_prop(props, &pos, MTP_OPC_ObjectFileName, PTP_DTC_STR, filename, filename_size);
    hd_prop(props, &pos, MTP_OPC_Name, PTP_DTC_STR, name_wire, name_size);
    hd_prop(props, &pos, 0xda97, 0x000a, guid, 16);
    uint32_t params[5] = {dev->storage_id,parent,MTP_OFC_AbstractArtist,0,0}, reply[5] = {0};
    int n = 0; uint16_t response = 0;
    if (ZUNE_FLAG_GET(dev->cancel_requested) || ZUNE_FLAG_GET(dev->disconnecting)) return ZUNE_HD_ART_CANCELLED;
    stage = "artist creation";
    result->write_attempted = 1;
    int rc = ptp_transaction(&dev->ptp, MTP_OC_SendObjectPropList, params, 5,
            PTP_DP_SENDDATA, props, pos, NULL, NULL, &response, reply, &n);
    if (n >= 3 && n <= 5) result->handle = reply[2];
    if (rc || response != PTP_RC_OK || (n < 3 || n > 5) || reply[0] != dev->storage_id || reply[1] != parent || !reply[2] || reply[2] == UINT32_MAX) {
        result->transport_uncertain = hd_cli_transaction_uncertain(rc, response) || (response == PTP_RC_OK);
        goto failure;
    }
    result->created = 1;
    if (ZUNE_FLAG_GET(dev->cancel_requested) || ZUNE_FLAG_GET(dev->disconnecting)) { result->transport_uncertain = 1; goto failure; }
    stage = "artist commit";
    int commit_rc = mtp_send_object(&dev->ptp, NULL, 0);
    if (commit_rc) {
        result->transport_uncertain = hd_cli_transaction_uncertain(commit_rc, dev->ptp.last_response);
        goto failure;
    }
    stage = "artist readback";
    /* Exact readback is required. Never delete or retry an ambiguous creation. */
    uint8_t *data = NULL; uint32_t length = 0;
    if (hd_artist_read(dev, result->handle, MTP_OPC_Name, &data, &length, result) ||
        length != name_size || !data || memcmp(data, name_wire, name_size)) { free(data); goto failure; }
    free(data); data = NULL;
    if (hd_artist_read(dev, result->handle, 0xda97, &data, &length, result) ||
        length != 16 || !data || memcmp(data, guid, 16)) { free(data); goto failure; }
    free(data);
    const uint16_t proof_props[] = { MTP_OPC_ParentObject, MTP_OPC_StorageID, MTP_OPC_ObjectFormat };
    for (unsigned i = 0; i < 3; ++i) {
        data = NULL; length = 0;
        if (hd_artist_read(dev, result->handle, proof_props[i], &data, &length, result)) { free(data); goto failure; }
        int valid = data && (i == 2 ? length == 2 && hd_art_u16(data) == MTP_OFC_AbstractArtist
            : length == 4 && (i == 1 ? hd_art_u32(data) == dev->storage_id
                : hd_art_u32(data) == parent || (!parent && hd_art_u32(data) == UINT32_MAX)));
        free(data); if (!valid) goto failure;
    }
    /* Proven by the readback above: keep it in the index. */
    artist_index_add(dev, result->handle, name_wire, (uint32_t)name_size, guid);
    if (ZUNE_FLAG_GET(dev->cancel_requested)) return ZUNE_HD_ART_CANCELLED;
    return ZUNE_HD_ART_OK;
failure:
    /* An attempted creation may have left an artist: read them all again. */
    if (result->write_attempted || result->transport_uncertain) artist_index_drop(dev);
    if (result->transport_uncertain) dev->hd_transport_uncertain = 1;
    zune_set_error("HD %s could not be verified (response=0x%04X, handle=%u, write=%d); preserve returned handle and do not blindly retry",
        stage, dev->ptp.last_response, result->handle, result->write_attempted);
    return ZUNE_FLAG_GET(dev->cancel_requested) ? ZUNE_HD_ART_CANCELLED : ZUNE_HD_ART_IO_ERROR;
}

/* Public identity evidence deliberately copies fields instead of exposing the
 * research struct layout as ABI or serializing compiler padding. */
static void hd_snapshot_export(const HdArtistBindingSnapshot *in, ZuneHDArtistSnapshot *out) {
    memset(out, 0, sizeof(*out));
    out->version = in->version; out->handle = in->handle; out->storage_id = in->storage_id;
    out->format = in->format; out->name_len = in->name_len; out->filename_len = in->filename_len;
    memcpy(out->name_wire, in->name_wire, sizeof(out->name_wire));
    memcpy(out->filename_wire, in->filename_wire, sizeof(out->filename_wire));
    memcpy(out->persistent_id, in->persistent_id, 16); memcpy(out->da99, in->da99, 16);
    memcpy(out->original_da97, in->original_da97, 16); memcpy(out->serial, in->serial, sizeof(out->serial));
}
static int hd_snapshot_import(const ZuneHDArtistSnapshot *in, HdArtistBindingSnapshot *out) {
    if (!in) return -1;
    memset(out, 0, sizeof(*out));
    out->version = in->version; out->handle = in->handle; out->storage_id = in->storage_id;
    out->format = in->format; out->name_len = in->name_len; out->filename_len = in->filename_len;
    memcpy(out->name_wire, in->name_wire, sizeof(out->name_wire));
    memcpy(out->filename_wire, in->filename_wire, sizeof(out->filename_wire));
    memcpy(out->persistent_id, in->persistent_id, 16); memcpy(out->da99, in->da99, 16);
    memcpy(out->serial, in->serial, sizeof(out->serial));
    /* The research validator deliberately only accepts zero enrollment state.
     * Validate all structural fields first, then restore the observed GUID. */
    if (!hd_bind_valid_snapshot(out)) return -1;
    memcpy(out->original_da97, in->original_da97, 16);
    return 0;
}
static ZuneHDArtStatus hd_existing_ready(ZuneDevice *dev) {
    if (!dev) return ZUNE_HD_ART_INVALID;
    if (dev->device_family != ZUNE_FAMILY_PAVO) return ZUNE_HD_ART_UNSUPPORTED;
    if (ZUNE_FLAG_GET(dev->cancel_requested)) return ZUNE_HD_ART_CANCELLED;
    if (!hd_bind_ready(dev) || dev->hd_transport_uncertain)
        return ZUNE_HD_ART_INVALID;
    return ZUNE_HD_ART_OK;
}
static ZuneHDArtStatus hd_existing_failure(ZuneDevice *dev) {
    if (dev->ptp.last_response != PTP_RC_OK && hd_cli_transaction_uncertain(-1, dev->ptp.last_response)) dev->hd_transport_uncertain = 1;
    zune_set_error("Could not verify complete HD artist identity; no automatic retry is safe");
    return ZUNE_FLAG_GET(dev->cancel_requested) ? ZUNE_HD_ART_CANCELLED : ZUNE_HD_ART_IO_ERROR;
}
/* Full inventory must establish unique name and no desired-GUID collision.
 * Names and catalog IDs come from the connection's artist index (one handle
 * listing when nothing changed); *reused says they were read before. */
static ZuneHDArtStatus hd_existing_inventory_ex(ZuneDevice *dev, const char *name,
                                                const uint8_t *guid, uint32_t *found, int *reused) {
    int conflict = 0, status = 0;
    *found = 0; *reused = 0;
    struct ZuneArtistIndex *ix = artist_index_get(dev, 1, &status, reused);
    if (!ix) return hd_existing_failure(dev);
    for (int i = 0; i < ix->count; i++) {
        const ZuneArtistIndexRow *row = &ix->rows[i];
        char *candidate = hd_read_name(row->name, row->name_size);
        if (!candidate || !*candidate) { free(candidate); artist_index_drop(dev); return hd_existing_failure(dev); }
        int same = hd_equal_name(name, candidate); free(candidate);
        if (same) { if (*found) conflict = 1; *found = row->handle; }
        else if (guid && !memcmp(row->catalog, guid, 16)) conflict = 1;
    }
    if (conflict) {
        zune_set_error("HD artist name or catalog identity is ambiguous; no changes made");
        return ZUNE_HD_ART_IDENTITY_CONFLICT;
    }
    return hd_existing_ready(dev);
}
static ZuneHDArtStatus hd_existing_inventory(ZuneDevice *dev, const char *name,
                                             const uint8_t *guid, uint32_t *found) {
    int reused = 0;
    return hd_existing_inventory_ex(dev, name, guid, found, &reused);
}

ZuneHDArtStatus zune_hd_art_inspect_artist(ZuneDevice *dev, const char *name,
                                          ZuneHDArtistSnapshot *snapshot) {
    zune_clear_error();
    if (!snapshot) return ZUNE_HD_ART_INVALID;
    memset(snapshot, 0, sizeof(*snapshot));
    ZuneHDArtStatus status = hd_existing_ready(dev);
    if (status != ZUNE_HD_ART_OK) return status;
    if (hd_name(name)) return ZUNE_HD_ART_INVALID;
    uint32_t found = 0;
    HdArtistBindingSnapshot state;
    for (int attempt = 0;; attempt++) {
        int reused = 0;
        status = hd_existing_inventory_ex(dev, name, NULL, &found, &reused);
        if (status != ZUNE_HD_ART_OK || !found) return status;
        if (hd_bind_read_state(dev, found, &state)) return hd_existing_failure(dev);
        /* The artist read live must be what the index holds; otherwise the
         * index is stale: read every artist again, once. */
        if (artist_index_agrees(dev, found, state.name_wire, state.name_len, state.original_da97)) break;
        artist_index_drop(dev);
        if (!reused || attempt) break;
    }
    char *actual = hd_read_name(state.name_wire, state.name_len);
    if (!actual || !hd_equal_name(name, actual)) { free(actual); return ZUNE_HD_ART_IDENTITY_CONFLICT; }
    free(actual);
    if (hd_bind_nonzero(state.original_da97)) {
        uint32_t checked = 0;
        status = hd_existing_inventory(dev, name, state.original_da97, &checked);
        if (status != ZUNE_HD_ART_OK) return status;
        if (checked != found) return ZUNE_HD_ART_IDENTITY_CONFLICT;
    }
    if (hd_existing_ready(dev) != ZUNE_HD_ART_OK) return hd_existing_ready(dev);
    hd_snapshot_export(&state, snapshot);
    return ZUNE_HD_ART_OK;
}

typedef struct { ZuneDevice *dev; ZuneHDArtistResult *result; } HdEnrollGuard;
static int hd_enroll_write_allowed(void *opaque) {
    HdEnrollGuard *guard = opaque;
    if (hd_existing_ready(guard->dev) != ZUNE_HD_ART_OK || guard->dev->hd_art_active) return 0;
    guard->result->write_attempted = 1;
    return 1;
}
ZuneHDArtStatus zune_hd_art_enroll_artist(ZuneDevice *dev,
    const ZuneHDArtistSnapshot *snapshot, const char *catalog_guid, ZuneHDArtistResult *result) {
    zune_clear_error();
    if (!result) return ZUNE_HD_ART_INVALID;
    memset(result, 0, sizeof(*result));
    if (dev && dev->hd_art_active) return ZUNE_HD_ART_INVALID;
    ZuneHDArtStatus status = hd_existing_ready(dev);
    if (status != ZUNE_HD_ART_OK) {
        result->transport_uncertain = dev && dev->hd_transport_uncertain; return status;
    }
    HdArtistBindingSnapshot expected, current; uint8_t guid[16];
    if (hd_snapshot_import(snapshot, &expected) || hd_guid(catalog_guid, guid)) return ZUNE_HD_ART_INVALID;
    if (!hd_bind_same_device(dev, &expected)) return ZUNE_HD_ART_IDENTITY_CONFLICT;
    char *name = hd_read_name(expected.name_wire, expected.name_len);
    if (!name) return ZUNE_HD_ART_INVALID;
    uint32_t found = 0;
    for (int attempt = 0;; attempt++) {
        int reused = 0;
        status = hd_existing_inventory_ex(dev, name, guid, &found, &reused);
        if (status != ZUNE_HD_ART_OK) {
            free(name); result->transport_uncertain = dev && dev->hd_transport_uncertain; return status;
        }
        if (found != expected.handle) { free(name); return ZUNE_HD_ART_IDENTITY_CONFLICT; }
        if (hd_bind_read_state(dev, found, &current)) {
            free(name); status = hd_existing_failure(dev);
            result->transport_uncertain = dev->hd_transport_uncertain; return status;
        }
        /* A stale index could hide a collision: read every artist again, once. */
        if (artist_index_agrees(dev, found, current.name_wire, current.name_len, current.original_da97)) break;
        artist_index_drop(dev);
        if (!reused || attempt) break;
    }
    free(name);
    if (!hd_bind_matches(&expected, &current, expected.original_da97)) {
        zune_set_error("HD artist identity changed since its snapshot; no changes made");
        return ZUNE_HD_ART_IDENTITY_CONFLICT;
    }
    result->handle = found;
    if (hd_bind_nonzero(expected.original_da97)) {
        if (!memcmp(expected.original_da97, guid, 16)) return ZUNE_HD_ART_OK;
        zune_set_error("Existing nonzero HD catalog identities are never overwritten");
        return ZUNE_HD_ART_IDENTITY_CONFLICT;
    }
    HdEnrollGuard guard = {dev, result};
    HdArtistBindingResult outcome = hd_bind_write_guarded(dev, &expected,
        expected.original_da97, guid, hd_enroll_write_allowed, &guard);
    /* Whatever the outcome, the artist's catalog ID may have changed. */
    if (result->write_attempted) artist_index_drop(dev);
    if (outcome == HD_ART_BIND_CONFIRMED) return ZUNE_HD_ART_OK;
    if (outcome == HD_ART_BIND_UNCERTAIN) {
        result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        zune_set_error("HD artist enrollment outcome is uncertain; retain the journal and reconnect before recovery");
    } else if (outcome == HD_ART_BIND_REFUSED) {
        zune_set_error("HD artist enrollment was refused; original identity was verified unchanged");
    } else {
        zune_set_error("HD artist enrollment was rejected before writing; refresh identity evidence");
        if (dev->ptp.last_response != PTP_RC_OK && hd_cli_transaction_uncertain(-1, dev->ptp.last_response)) {
            result->transport_uncertain = 1; dev->hd_transport_uncertain = 1;
        }
    }
    return ZUNE_FLAG_GET(dev->cancel_requested) ? ZUNE_HD_ART_CANCELLED : ZUNE_HD_ART_IO_ERROR;
}

ZuneHDArtStatus zune_hd_art_reindex(ZuneDevice *dev, ZuneHDReindexResult *result) {
    zune_clear_error();
    if (!result) return ZUNE_HD_ART_INVALID;
    memset(result, 0, sizeof(*result));
    result->transport_uncertain = dev && dev->hd_transport_uncertain;
    if (dev && dev->hd_art_active) return ZUNE_HD_ART_INVALID;
    ZuneHDArtStatus status = hd_existing_ready(dev);
    if (status != ZUNE_HD_ART_OK) return status;
    uint32_t reply[5] = {0}; int count = 0; uint16_t response = 0;
    result->attempted = 1;
    int rc = ptp_transaction(&dev->ptp, 0x9108, NULL, 0, PTP_DP_NODATA,
                             NULL, 0, NULL, NULL, &response, reply, &count);
    /* A re-index may file, prune or change artist entries by itself. */
    artist_index_drop(dev);
    result->response = response;
    result->accepted = !rc && response == PTP_RC_OK && count >= 0 && count <= 1;
    result->transport_uncertain = hd_cli_transaction_uncertain(rc, response)
        || (response == PTP_RC_OK && !result->accepted);
    if (result->transport_uncertain) dev->hd_transport_uncertain = 1;
    result->safe_to_continue = !result->transport_uncertain && !ZUNE_FLAG_GET(dev->cancel_requested)
        && !ZUNE_FLAG_GET(dev->disconnecting);
    if (ZUNE_FLAG_GET(dev->cancel_requested)) return ZUNE_HD_ART_CANCELLED;
    if (!result->accepted) {
        zune_set_error("HD CleanDataStore failed (response=0x%04X); no retry was attempted", response);
        return ZUNE_HD_ART_IO_ERROR;
    }
    return ZUNE_HD_ART_OK;
}

/* Identity-sensitive consumers need a complete snapshot, not the legacy
 * best-effort browser inventory. This operation never mutates device state.
 * Any failed read still fails the whole list: a caller must never merge into
 * an album whose references it could not read. An album whose Name or Artist
 * is read back empty or not valid UTF-16 is left out instead (2026-11-14):
 * it used to fail the list, and with it every album of the sync. Left out,
 * no caller can merge into it. */
int zune_get_albums_checked(ZuneDevice *dev, ZuneAlbumObject **out, int *count) {
    zune_clear_error();
    if (out) *out = NULL;
    if (count) *count = 0;
    if (!dev || !out || !count || ZUNE_FLAG_GET(dev->disconnecting) || ZUNE_FLAG_GET(dev->cancel_requested) || dev->hd_transport_uncertain) return ZUNE_BLOWN;
    uint32_t *ids = NULL; int n = 0, kept = 0, left_out = 0; ZuneAlbumObject *albums = NULL;
    if (mtp_get_object_handles(&dev->ptp, dev->storage_id, MTP_OFC_AbstractAudioAlbum, 0, &ids, &n) ||
        n < 0 || n > 65536 || (n && !ids)) goto fail;
    if (!n) { free(ids); return ZUNE_OK; }
    albums = calloc((size_t)n, sizeof(*albums));
    if (!albums) goto fail;
    for (int i = 0; i < n; i++) {
        if (!ids[i] || ids[i] == UINT32_MAX || ZUNE_FLAG_GET(dev->cancel_requested)) goto fail;
        for (int j = 0; j < i; j++) if (ids[j] == ids[i]) goto fail;
        ZuneAlbumObject *album = &albums[kept];
        album->album_id = ids[i];
        const uint16_t props[2] = {MTP_OPC_Name, MTP_OPC_Artist};
        int usable = 1;
        for (unsigned j = 0; j < 2; j++) {
            uint8_t *data = NULL; uint32_t size = 0;
            if (mtp_get_object_prop_value(&dev->ptp, ids[i], props[j], &data, &size)) { free(data); goto fail; }
            char *text = hd_read_name(data, size);
            free(data);
            if (!text || !*text) usable = 0;
            if (!j) album->name = text; else album->artist = text;
        }
        if (!usable) {
            ZLOG(ZUNE_CHATTER_WHISPER, "libzune", "album %u: empty or undecodable %s; left out of the album list",
                 ids[i], album->name && *album->name ? "artist" : "name");
            free(album->name); free(album->artist);
            memset(album, 0, sizeof(*album));
            left_out++;
            continue;
        }
        uint32_t *refs = NULL; int refs_count = 0;
        if (mtp_get_object_references(&dev->ptp, ids[i], &refs, &refs_count) ||
            refs_count < 0 || refs_count > 1000000 || (refs_count && !refs)) { free(refs); goto fail; }
        for (int j = 0; j < refs_count; j++) if (!refs[j] || refs[j] == UINT32_MAX) { free(refs); goto fail; }
        album->track_ids = refs; album->track_count = (uint32_t)refs_count;
        kept++;
    }
    free(ids);
    if (ZUNE_FLAG_GET(dev->cancel_requested) || ZUNE_FLAG_GET(dev->disconnecting)) { zune_free_albums(albums, n); return ZUNE_BLOWN; }
    if (left_out)
        ZLOG(ZUNE_CHATTER_SHOUT, "libzune", "%d album%s with an empty or undecodable name or artist left out "
             "of the album list; nothing will be merged into %s", left_out, left_out == 1 ? "" : "s",
             left_out == 1 ? "it" : "them");
    if (!kept) { free(albums); albums = NULL; }
    *out = albums; *count = kept; return ZUNE_OK;
fail:
    free(ids); zune_free_albums(albums, n > 0 && n <= 65536 ? n : 0);
    zune_set_error("Could not read complete album identities and references; creation must be deferred");
    return ZUNE_BLOWN;
}

/* Existing-artist catalog ID repair; uses the artist helpers above. */
#include "hd/hd_artist_replace.h"

ZuneHDArtStatus zune_hd_art_list_artists(ZuneDevice *dev, ZuneHDArtistEntry **artists, size_t *count) {
    zune_clear_error();
    if (!artists || !count) return ZUNE_HD_ART_INVALID;
    *artists = NULL; *count = 0;
    ZuneHDArtStatus status = hd_existing_ready(dev);
    if (status != ZUNE_HD_ART_OK) return status;
    uint32_t *ids = NULL; int n = 0;
    int rc = mtp_get_object_handles(&dev->ptp, dev->storage_id, MTP_OFC_AbstractArtist, 0, &ids, &n);
    if (rc || n < 0 || n > 65536 || (n && !ids)) { free(ids); hd_rp_transport(dev, rc); return hd_existing_failure(dev); }
    if (n) qsort(ids, (size_t)n, sizeof(*ids), hd_rp_cmp_u32);
    ZuneHDArtistEntry *out = calloc((size_t)n + 1, sizeof(*out));
    if (!out) { free(ids); zune_set_error("Out of memory listing HD artists"); return ZUNE_HD_ART_IO_ERROR; }
    for (int i = 0; i < n; i++) {
        HdArtistBindingSnapshot state;
        if (!ids[i] || ids[i] == UINT32_MAX || (i && ids[i] == ids[i-1]) || hd_bind_read_state(dev, ids[i], &state)) goto fail;
        char *name = hd_read_name(state.name_wire, state.name_len);
        if (!name || !*name || strlen(name) >= sizeof(out[i].name)) { free(name); goto fail; }
        memcpy(out[i].name, name, strlen(name) + 1); free(name);
        hd_snapshot_export(&state, &out[i].snapshot);
    }
    free(ids);
    if (hd_art_stopped(dev)) { free(out); return ZUNE_HD_ART_CANCELLED; }
    *artists = out; *count = (size_t)n;
    return ZUNE_HD_ART_OK;
fail:
    free(ids); free(out);
    return hd_existing_failure(dev);
}

void zune_hd_art_free_artists(ZuneHDArtistEntry *artists) { free(artists); }

ZuneHDArtStatus zune_hd_art_replace_plan(ZuneDevice *dev, const char *name,
    const char *catalog_guid, uint8_t **plan, size_t *plan_size, ZuneHDArtistPlanSummary *summary) {
    zune_clear_error();
    if (!plan || !plan_size) return ZUNE_HD_ART_INVALID;
    *plan = NULL; *plan_size = 0;
    if (summary) memset(summary, 0, sizeof(*summary));
    if (dev && dev->hd_art_active) return ZUNE_HD_ART_INVALID;
    ZuneHDArtistPlanOutcome out;
    memset(&out, 0, sizeof(out));
    hd_rp_plan_batch(dev, &name, &catalog_guid, 1, &out);
    if (out.message[0]) zune_set_error("%s", out.message); else zune_clear_error();
    if (out.status != ZUNE_HD_ART_OK) { zune_hd_art_free_plan(out.plan); return out.status; }
    *plan = out.plan; *plan_size = out.plan_size;
    if (summary) *summary = out.summary;
    return ZUNE_HD_ART_OK;
}

ZuneHDArtStatus zune_hd_art_replace_plan_many(ZuneDevice *dev, const char *const *artist_names,
    const char *const *catalog_guids, size_t count, ZuneHDArtistPlanOutcome *outcomes) {
    zune_clear_error();
    if (!outcomes || !count || count > HD_RP_MAX_BATCH) return ZUNE_HD_ART_INVALID;
    memset(outcomes, 0, count * sizeof(*outcomes));
    if (!artist_names || !catalog_guids || (dev && dev->hd_art_active)) {
        for (size_t i = 0; i < count; i++) outcomes[i].status = ZUNE_HD_ART_INVALID;
        return ZUNE_HD_ART_INVALID;
    }
    ZuneHDArtStatus status = hd_rp_plan_batch(dev, artist_names, catalog_guids, count, outcomes);
    size_t refused = 0;
    for (size_t i = 0; i < count; i++) refused += outcomes[i].status != ZUNE_HD_ART_OK;
    if (status == ZUNE_HD_ART_PARTIAL)
        zune_set_error("%zu of %zu artists could not be planned; each outcome says why; nothing was changed", refused, count);
    else if (status == ZUNE_HD_ART_OK) zune_clear_error();
    return status;
}

void zune_hd_art_free_plan(uint8_t *plan) { free(plan); }

ZuneHDArtStatus zune_hd_art_read_plan(const uint8_t *plan, size_t plan_size,
                                      ZuneHDArtistPlanSummary *summary) {
    zune_clear_error();
    if (!summary) return ZUNE_HD_ART_INVALID;
    memset(summary, 0, sizeof(*summary));
    HdRpPlan p;
    if (hd_rp_parse(plan, plan_size, &p)) {
        zune_set_error("HD artist replacement plan is damaged or from another version");
        return ZUNE_HD_ART_INVALID;
    }
    hd_rp_summarize(&p, summary);
    hd_rp_free(&p);
    return ZUNE_HD_ART_OK;
}

ZuneHDArtStatus zune_hd_art_replace_run(ZuneDevice *dev, const uint8_t *plan, size_t plan_size,
                                        ZuneHDArtistReplaceResult *result) {
    zune_clear_error();
    if (!result) return ZUNE_HD_ART_INVALID;
    memset(result, 0, sizeof(*result));
    if (dev && dev->hd_art_active) return ZUNE_HD_ART_INVALID;
    ZuneHDArtistReplaceOutcome out;
    memset(&out, 0, sizeof(out));
    hd_rp_run_batch(dev, &plan, &plan_size, 1, &out);
    artist_index_drop(dev);   /* new entries, moved links */
    if (out.message[0]) zune_set_error("%s", out.message); else zune_clear_error();
    *result = out.result;
    return out.status;
}

ZuneHDArtStatus zune_hd_art_replace_run_many(ZuneDevice *dev, const uint8_t *const *plans,
    const size_t *plan_sizes, size_t count, ZuneHDArtistReplaceOutcome *outcomes) {
    zune_clear_error();
    if (!outcomes || !count || count > HD_RP_MAX_BATCH) return ZUNE_HD_ART_INVALID;
    memset(outcomes, 0, count * sizeof(*outcomes));
    if (!plans || !plan_sizes || (dev && dev->hd_art_active)) {
        for (size_t i = 0; i < count; i++) outcomes[i].status = ZUNE_HD_ART_INVALID;
        return ZUNE_HD_ART_INVALID;
    }
    ZuneHDArtStatus status = hd_rp_run_batch(dev, plans, plan_sizes, count, outcomes);
    artist_index_drop(dev);   /* new entries, moved links */
    size_t open = 0;
    for (size_t i = 0; i < count; i++) open += outcomes[i].status != ZUNE_HD_ART_OK;
    if (status == ZUNE_HD_ART_PARTIAL)
        zune_set_error("%zu of %zu artist repairs did not complete; each outcome says why", open, count);
    else if (status == ZUNE_HD_ART_OK) zune_clear_error();
    return status;
}
