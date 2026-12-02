/* Production encoder at a fake PTP boundary. No USB or authentication data.
 * HD golden fields: photosync.pcapng DATA frame157; albumsync DATA
 * frames761,1069,2177. The public API remains one-based. */
#include "../src/zune_internal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned calls, checks;
static uint8_t captured[530];
static uint16_t reply = PTP_RC_OK;
static int transport_result;
void zune_clear_error(void) {}
void zune_set_error(const char *fmt, ...) { (void)fmt; }
int ptp_transaction(ptp_session_t *session, uint16_t opcode,
    uint32_t *params, int nparams, uint16_t flags,
    uint8_t *data, uint64_t size, uint8_t **recv, uint32_t *recv_size,
    uint16_t *response, uint32_t *response_params, int *response_count) {
    (void)session;
    assert(opcode == 0x922a && !params && !nparams && flags == PTP_DP_SENDDATA);
    assert(size == sizeof(captured) && !recv && !recv_size && !response_params && !response_count);
    memcpy(captured, data, sizeof(captured));
    ++calls; *response = reply;
    return transport_result;
}
static void check(int ok, const char *name) {
    ++checks;
    if (!ok) { fprintf(stderr, "FAIL %s\n", name); exit(1); }
}
static void expected(uint8_t *out, const uint32_t fields[5], const char *name) {
    memset(out, 0, 530);
    for (unsigned i=0; i<5; ++i)
        for (unsigned j=0; j<4; ++j) out[i*4+j] = (uint8_t)(fields[i] >> (j*8));
    for (size_t i=0; name[i]; ++i) out[20+2*i] = (uint8_t)name[i];
}
static void notify(ZuneDevice *dev, const char *name, uint32_t index,
    uint32_t count, uint32_t before, uint32_t after, const uint32_t fields[5]) {
    uint8_t golden[530]; expected(golden, fields, name);
    unsigned previous=calls;
    check(zune_sync_notify(dev,name,0,index,count,before,after)==ZUNE_OK,"notify succeeds");
    check(calls==previous+1,"exactly one notification, no extra device operations");
    check(!memcmp(captured,golden,sizeof(golden)),"all 530 payload bytes match fixture");
}
int main(void) {
    ZuneDevice dev={0}; dev.device_family=ZUNE_FAMILY_PAVO;
    notify(&dev,"anime21",1,1,0,100,(uint32_t[]){0,0,100,0,1});
    notify(&dev,"Broken Man",1,12,0,8,(uint32_t[]){0,0,8,0,12});
    notify(&dev,"Dance Hall Drug",2,12,8,16,(uint32_t[]){0,8,16,1,12});
    notify(&dev,"Up Against the Wall",12,12,91,100,(uint32_t[]){0,91,100,11,12});
    notify(&dev,"Sync complete",12,12,100,100,(uint32_t[]){0,100,100,11,12});
    notify(&dev,"Sync complete",1,1,100,100,(uint32_t[]){0,100,100,0,1});
    notify(&dev,"",0,1,0,100,(uint32_t[]){0,0,100,0,1});
    const uint8_t families[]={ZUNE_FAMILY_KEEL,ZUNE_FAMILY_DRACO,ZUNE_FAMILY_SCORPIUS,ZUNE_FAMILY_UNKNOWN};
    for (unsigned i=0;i<sizeof(families);++i) {
        dev.device_family=families[i];
        notify(&dev,"Broken Man",1,12,0,8,(uint32_t[]){0,0,8,1,12});
        notify(&dev,"Sync complete",12,12,100,100,(uint32_t[]){0,100,100,12,12});
    }
    dev.device_family=ZUNE_FAMILY_PAVO;
    reply=0x2002; unsigned previous=calls;
    check(zune_sync_notify(&dev,"test",0,1,1,0,100)==ZUNE_BLOWN&&calls==previous+1,"refusal returns failure without retry");
    reply=0;transport_result=-1;previous=calls;
    check(zune_sync_notify(&dev,"test",0,1,1,0,100)==ZUNE_BLOWN&&calls==previous+1,"transport error returns failure without retry");
    previous=calls;
    check(zune_sync_notify(NULL,"test",0,1,1,0,100)==ZUNE_BLOWN&&calls==previous,"null handle does not send");
    printf("Sync notification: %u checks passed; no USB\n",checks);
    return 0;
}
