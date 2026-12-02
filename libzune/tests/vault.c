/* zune_open_vault / zune_seal_vault at a fake PTP boundary: the Windows
 * order (0xD217 twice, 0x9217 [1], handshake; then 0x922F, 0x9215), the HD-only
 * scope, guards and failure paths. No USB, no authentication data. */
#include "../src/zune_internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static char trace[512];
static int fail_d217, zmdb_rc, zmdb_response = PTP_RC_OK, handshake_rc, status_rc,
           seal_rc, seal_response = PTP_RC_OK;

void zune_clear_error(void) {}
void zune_set_error(const char *fmt, ...) { (void)fmt; }
static void note(const char *step) { strcat(trace, step); strcat(trace, " "); }

int ptp_get_device_prop_value(ptp_session_t *s, uint16_t code, uint8_t **data, uint32_t *len) {
    (void)s; assert(code == 0xD217);
    note("D217");
    *data = NULL; *len = 0;
    if (fail_d217) return -1;
    *data = calloc(1, 4); (*data)[0] = 7; *len = 4;
    return 0;
}
int ptp_transaction(ptp_session_t *s, uint16_t op, uint32_t *params, int nparams, uint16_t flags,
                    uint8_t *data, uint64_t size, uint8_t **recv, uint32_t *recv_size,
                    uint16_t *response, uint32_t *rparams, int *rcount) {
    (void)s; (void)data; (void)size; (void)rparams; (void)rcount;
    if (op == 0x9217) {
        assert(nparams == 1 && params[0] == 1 && flags == PTP_DP_GETDATA && recv && recv_size);
        note("9217");
        *recv = malloc(64); memcpy(*recv, "ZMDB", 4); *recv_size = 64;
        *response = (uint16_t)zmdb_response;
        return zmdb_rc;
    }
    if (op == 0x922F) {
        assert(nparams == 0 && flags == PTP_DP_GETDATA_OPTIONAL && recv && recv_size);
        note("922F");
        *recv = calloc(1, 1036); (*recv)[0] = 1; *recv_size = 1036;
        *response = PTP_RC_OK;
        return status_rc;
    }
    if (op == 0x9215) {
        assert(nparams == 0 && !params && flags == PTP_DP_NODATA && !recv);
        note("9215");
        *response = (uint16_t)seal_response;
        return seal_rc;
    }
    fprintf(stderr, "unexpected opcode 0x%04X\n", op);
    abort();
}
int mtpz_handshake(ptp_session_t *s) { (void)s; note("9214"); return handshake_rc; }

static void check(int ok, const char *name) {
    ++checks;
    if (!ok) { fprintf(stderr, "FAIL %s (trace: %s)\n", name, trace); exit(1); }
}
static ZuneDevice hd(void) {
    ZuneDevice d; memset(&d, 0, sizeof(d));
    d.device_family = ZUNE_FAMILY_PAVO; d.mtpz_authenticated = 1;
    return d;
}
static void reset(void) {
    trace[0] = 0; fail_d217 = zmdb_rc = handshake_rc = status_rc = seal_rc = 0;
    zmdb_response = seal_response = PTP_RC_OK;
}

int main(void) {
    ZuneDevice d = hd();
    reset();
    check(zune_open_vault(&d) == ZUNE_OK, "open succeeds");
    check(!strcmp(trace, "D217 D217 9217 9214 "), "open: 0xD217 twice, ZMDB [1], then the handshake (Windows order)");
    check(d.vault_state == ZUNE_VAULT_OPEN, "open: vault recorded open");
    reset();
    check(zune_seal_vault(&d) == ZUNE_OK, "seal succeeds");
    check(!strcmp(trace, "922F 9215 "), "seal: 0x922F then 0x9215");
    check(d.vault_state == ZUNE_VAULT_SEALED, "seal: vault recorded sealed");
    reset();
    check(zune_seal_vault(&d) == ZUNE_OK && !trace[0], "a sealed vault is not sealed twice");
    check(zune_open_vault(&d) == ZUNE_OK && d.vault_state == ZUNE_VAULT_OPEN, "a sealed vault opens again");
    reset();
    check(zune_open_vault(&d) == ZUNE_OK && !strcmp(trace, "D217 D217 9217 9214 "), "an open vault reopens");

    ZuneDevice n = hd(); reset();
    check(zune_seal_vault(&n) == ZUNE_OK && !trace[0], "seal without open: nothing sent");

    const uint8_t others[] = {ZUNE_FAMILY_KEEL, ZUNE_FAMILY_DRACO, ZUNE_FAMILY_SCORPIUS, ZUNE_FAMILY_UNKNOWN};
    for (unsigned i = 0; i < sizeof(others); ++i) {
        ZuneDevice c = hd(); c.device_family = others[i]; reset();
        check(zune_open_vault(&c) == ZUNE_OK && zune_seal_vault(&c) == ZUNE_OK && !trace[0],
              "other models: ZUNE_OK, nothing on the wire");
    }

    ZuneDevice u = hd(); u.mtpz_authenticated = 0; reset();
    check(zune_open_vault(&u) == ZUNE_BLOWN && !trace[0], "unauthenticated: refused, nothing sent");
    ZuneDevice a = hd(); a.hd_art_active = 1; reset();
    check(zune_open_vault(&a) == ZUNE_BLOWN && !trace[0], "inside an artwork session: refused, nothing sent");
    ZuneDevice t = hd(); t.hd_transport_uncertain = 1; reset();
    check(zune_open_vault(&t) == ZUNE_BLOWN && !trace[0], "uncertain transport: refused, nothing sent");
    ZuneDevice x = hd(); ZUNE_FLAG_SET(x.disconnecting, 1); reset();
    check(zune_open_vault(&x) == ZUNE_BLOWN && !trace[0], "closing connection: refused, nothing sent");
    ZuneDevice k = hd(); ZUNE_FLAG_SET(k.cancel_requested, 1); reset();
    check(zune_open_vault(&k) == ZUNE_BLOWN && !trace[0], "cancelled: refused, nothing sent");
    reset();
    check(zune_open_vault(NULL) == ZUNE_BLOWN && zune_seal_vault(NULL) == ZUNE_BLOWN && !trace[0], "NULL handle");

    ZuneDevice r = hd(); reset(); fail_d217 = 1;
    check(zune_open_vault(&r) == ZUNE_OK && !strcmp(trace, "D217 D217 9217 9214 "), "0xD217 refused: the open goes on");
    r = hd(); reset(); zmdb_response = 0x2005;
    check(zune_open_vault(&r) == ZUNE_OK && r.vault_state == ZUNE_VAULT_OPEN, "ZMDB refused: the open goes on");
    r = hd(); reset(); zmdb_rc = -1;
    check(zune_open_vault(&r) == ZUNE_BLOWN && !strcmp(trace, "D217 D217 9217 ") && r.vault_state == ZUNE_VAULT_NONE,
          "ZMDB wire failure: no handshake, vault not open");
    r = hd(); reset(); handshake_rc = -1;
    check(zune_open_vault(&r) == ZUNE_BLOWN && r.vault_state == ZUNE_VAULT_NONE, "failed handshake: vault not open");
    reset();
    check(zune_seal_vault(&r) == ZUNE_OK && !trace[0], "after a failed open, seal sends nothing");

    ZuneDevice s = hd(); zune_open_vault(&s); reset(); status_rc = -1;
    check(zune_seal_vault(&s) == ZUNE_BLOWN && !strcmp(trace, "922F ") && s.vault_state == ZUNE_VAULT_OPEN,
          "0x922F wire failure: 0x9215 not sent, still open");
    reset(); seal_response = 0x2005;
    check(zune_seal_vault(&s) == ZUNE_BLOWN && s.vault_state == ZUNE_VAULT_OPEN, "0x9215 refused: still open");
    reset();
    check(zune_seal_vault(&s) == ZUNE_OK && s.vault_state == ZUNE_VAULT_SEALED, "a later seal closes it");
    zune_open_vault(&s); reset(); seal_rc = -1;
    check(zune_seal_vault(&s) == ZUNE_BLOWN && s.vault_state == ZUNE_VAULT_SEALED, "0x9215 wire failure: treated as sealed");
    zune_open_vault(&s); ZUNE_FLAG_SET(s.disconnecting, 1); reset();
    check(zune_seal_vault(&s) == ZUNE_BLOWN && !trace[0], "closing connection: seal sends nothing");

    printf("Sync session vault: %u checks passed; no USB\n", checks);
    return 0;
}
