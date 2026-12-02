/*
 * libzune — vault.c
 * The trusted sync session ("vault") the Windows client opens before and
 * closes after every sync.
 *
 * Every Windows sync capture (HD: albumsync, photosync, episodepull; Zune 30:
 * album copy, episodesync) brackets the transfers the same way: 0x1015
 * GetDevicePropValue 0xD217 twice, 0x9217 [1] (the ZMDB), 0x9214
 * EnableTrustedFilesOperations with fresh parameters, the 0x922A
 * notifications and transfers, then 0x922F and 0x9215. libzune sent 0x9214
 * only once, at connect, and never 0x9215 (docs/ZUNE_VENDOR_OPS.md,
 * "November 11 lead").
 *
 * The fresh 0x9214 comes from repeating libzune's own MTPZ handshake on the
 * open connection (hardware, November 12: accepted, writes go on). 0x9215
 * ends trusted operations: the HD then refuses uploads with AccessDenied
 * 0x200F until the next reopen or breach. The MTPZ math is not touched here.
 *
 * Zune HD only for now. The Classic already shows its sync percentage, and
 * its captures add 0x9219 that this file does not send; other models get
 * ZUNE_OK with nothing on the wire.
 */

#include "zune_internal.h"
#include "hd/hd_artist_index.h"
#include "mtpz.h"
#include "bytes.h"
#include <stdlib.h>
#include <string.h>

#define VAULT_PROP_D217        0xD217
#define VAULT_OP_ZMDB          0x9217
#define VAULT_OP_STATUS        0x922F
#define VAULT_STATUS_MAX_BYTES 65536u

static int vault_device_ready(ZuneDevice *dev, const char *what) {
    if (!dev->mtpz_authenticated) {
        zune_set_error("%s: the Zune was not authenticated at connect", what);
        return 0;
    }
    if (dev->hd_art_active || dev->hd_transport_uncertain) {
        zune_set_error("%s: an HD artwork session owns the connection", what);
        return 0;
    }
    if (ZUNE_FLAG_GET(dev->disconnecting) || ZUNE_FLAG_GET(dev->cancel_requested)) {
        zune_set_error("%s: the connection is closing or cancelled", what);
        return 0;
    }
    return 1;
}

int zune_open_vault(ZuneDevice *dev) {
    zune_clear_error();
    if (!dev) return ZUNE_BLOWN;
    artist_index_drop(dev);   /* a new sync session: read artists afresh */
    if (dev->device_family != ZUNE_FAMILY_PAVO) return ZUNE_OK;
    if (!vault_device_ready(dev, "open vault")) return ZUNE_BLOWN;

    /* 1. 0xD217, twice, as Windows reads it. Read-only; a refusal is logged
     * and the sync goes on. */
    for (int i = 0; i < 2; ++i) {
        uint8_t *value = NULL;
        uint32_t length = 0;
        int rc = ptp_get_device_prop_value(&dev->ptp, VAULT_PROP_D217, &value, &length);
        if (rc == 0 && value && length >= 4)
            ZLOG(ZUNE_CHATTER_WHISPER, "vault", "0xD217 read %d: %u bytes, first 0x%02X%02X%02X%02X",
                 i + 1, length, value[3], value[2], value[1], value[0]);
        else
            ZLOG(ZUNE_CHATTER_SHOUT, "vault", "0xD217 read %d: rc %d, %u bytes (sync goes on)",
                 i + 1, rc, length);
        free(value);
    }

    /* 2. 0x9217 [1]: the ZMDB, read and dropped (Windows reads it here; the
     * connect-time scan already gave libzune its copy). A transport error
     * stops here: the handshake must not start on a session out of step.
     * A large or busy database may take a while to start: ptp.c waits up to
     * 60 s for this operation's data, as zmdb_io.c does for the raw read. */
    {
        uint32_t params[1] = {1};
        uint8_t *data = NULL;
        uint32_t length = 0;
        uint16_t response = 0;
        int rc = ptp_transaction(&dev->ptp, VAULT_OP_ZMDB, params, 1, PTP_DP_GETDATA,
                                 NULL, 0, &data, &length, &response, NULL, NULL);
        const int zmdb = rc == 0 && response == PTP_RC_OK && data && length >= 4 &&
                         !memcmp(data, "ZMDB", 4);
        free(data);
        if (rc != 0) {
            zune_set_error("open vault: the ZMDB read failed on the wire (rc %d)", rc);
            ZLOG(ZUNE_CHATTER_SCREAM, "vault", "ZMDB read failed on the wire (rc %d); vault not opened", rc);
            return ZUNE_BLOWN;
        }
        if (zmdb)
            ZLOG(ZUNE_CHATTER_WHISPER, "vault", "ZMDB read: %u bytes", length);
        else
            ZLOG(ZUNE_CHATTER_SHOUT, "vault", "ZMDB read answered 0x%04X with %u bytes (sync goes on)",
                 response, length);
    }

    /* 3. A fresh 0x9214: libzune's own handshake once more. */
    if (mtpz_handshake(&dev->ptp) != 0) {
        dev->vault_state = ZUNE_VAULT_NONE;
        zune_set_error("open vault: the secure session did not reopen (last response 0x%04X)",
                       dev->ptp.last_response);
        ZLOG(ZUNE_CHATTER_SCREAM, "vault", "secure session did not reopen; writes may fail until a new connection");
        return ZUNE_BLOWN;
    }
    dev->vault_state = ZUNE_VAULT_OPEN;
    ZLOG(ZUNE_CHATTER_TALK, "vault", "opened (0xD217 x2, ZMDB, 0x9214)");
    return ZUNE_OK;
}

int zune_seal_vault(ZuneDevice *dev) {
    zune_clear_error();
    if (!dev) return ZUNE_BLOWN;
    artist_index_drop(dev);
    if (dev->vault_state != ZUNE_VAULT_OPEN) return ZUNE_OK;
    if (ZUNE_FLAG_GET(dev->disconnecting) || dev->hd_transport_uncertain) {
        zune_set_error("seal vault: the connection is closing");
        return ZUNE_BLOWN;
    }

    /* 1. 0x922F: a fixed 1036-byte dataset whose meaning is unresolved; the
     * first four values are logged, the rest dropped. */
    {
        uint8_t *data = NULL;
        uint32_t length = 0;
        uint16_t response = 0;
        int rc = ptp_transaction(&dev->ptp, VAULT_OP_STATUS, NULL, 0, PTP_DP_GETDATA_OPTIONAL,
                                 NULL, 0, &data, &length, &response, NULL, NULL);
        if (rc == 0 && data && length >= 16 && length <= VAULT_STATUS_MAX_BYTES)
            ZLOG(ZUNE_CHATTER_TALK, "vault", "0x922F: %u bytes (%u,%u,%u,%u)", length,
                 zune_le32(data), zune_le32(data + 4), zune_le32(data + 8), zune_le32(data + 12));
        else if (rc == 0)
            ZLOG(ZUNE_CHATTER_SHOUT, "vault", "0x922F answered 0x%04X with %u bytes", response, length);
        free(data);
        if (rc != 0) {
            zune_set_error("seal vault: 0x922F failed on the wire (rc %d)", rc);
            return ZUNE_BLOWN;
        }
    }

    /* 2. 0x9215: ends trusted operations until the next open or breach. */
    uint16_t response = 0;
    int rc = ptp_transaction(&dev->ptp, MTP_OC_WMDRMPD_DisableTrustedFilesOperations, NULL, 0,
                             PTP_DP_NODATA, NULL, 0, NULL, NULL, &response, NULL, NULL);
    if (rc != 0) {
        /* Unknown whether the device closed it: treat it as sealed. */
        dev->vault_state = ZUNE_VAULT_SEALED;
        zune_set_error("seal vault: 0x9215 failed on the wire (rc %d)", rc);
        return ZUNE_BLOWN;
    }
    if (response != PTP_RC_OK) {
        zune_set_error("seal vault: 0x9215 refused (0x%04X)", response);
        ZLOG(ZUNE_CHATTER_SHOUT, "vault", "0x9215 refused (0x%04X); the vault stays open", response);
        return ZUNE_BLOWN;
    }
    dev->vault_state = ZUNE_VAULT_SEALED;
    ZLOG(ZUNE_CHATTER_TALK, "vault", "sealed (0x922F, 0x9215)");
    return ZUNE_OK;
}
