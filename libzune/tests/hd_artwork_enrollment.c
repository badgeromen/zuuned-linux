/* Experimental DA97 binding: strict transaction allowlist, no USB. */
#include "../src/hd_artwork.c"
#include <stdarg.h>
#include <assert.h>
static ZuneDevice device;
static HdArtistBindingSnapshot live;
static unsigned checks, calls, writes, read_fail_at;
static unsigned descriptor_mode, malformed_prop, malformed_mode, cancel_at;
static unsigned write_mode, post_write_change;
static uint8_t next_guid[16];
static void wire_ascii(uint8_t *p, uint16_t *n, const char *text);
static unsigned inventory_mode, reindex_mode, reindexes;
static char error_text[512];
void zune_set_error(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(error_text,sizeof(error_text),fmt,ap); va_end(ap); }
void zune_clear_error(void) { error_text[0] = 0; }
const char *zune_get_error(void) { return error_text; }
int mtp_get_object_handles(ptp_session_t *session,uint32_t storage,uint32_t format,uint32_t parent,uint32_t **ids,int *count) {
    (void)session;(void)storage;(void)format;(void)parent;
    *count=inventory_mode==1?0:inventory_mode>=3?2:1; *ids=*count?calloc((size_t)*count,4):NULL;
    if(*count)(*ids)[0]=7;
    if(*count==2)(*ids)[1]=inventory_mode==3?7:8;
    return inventory_mode==2?-1:0;
}
int mtp_get_object_prop_value(ptp_session_t *session,uint32_t handle,uint16_t prop,uint8_t **data,uint32_t *size) {
    if(handle==8) {
        uint8_t value[511]={0};uint16_t n=16;
        if(prop==MTP_OPC_Name) wire_ascii(value,&n,inventory_mode==4?"Artist":"Different");
        else if(prop==0xda97) memcpy(value,next_guid,16);
        else return -1;
        *data=malloc(n);memcpy(*data,value,n);*size=n;return 0;
    }
    uint32_t params[2]={handle,prop};uint16_t response=0;
    return ptp_transaction(session,MTP_OC_GetObjectPropValue,params,2,PTP_DP_GETDATA,NULL,0,data,size,&response,NULL,NULL);
}
int mtp_get_object_references(ptp_session_t *s,uint32_t id,uint32_t **refs,int *count) {(void)s;(void)id;*refs=NULL;*count=0;return 0;}
int mtp_send_object(ptp_session_t *s,const uint8_t *bytes,uint32_t size) {(void)s;(void)bytes;(void)size;assert(!"unexpected creation");return -1;}
void zune_free_albums(ZuneAlbumObject *albums,int n) {if(albums){for(int i=0;i<n;i++){free(albums[i].name);free(albums[i].artist);free(albums[i].track_ids);}free(albums);}}

static void put16(uint8_t *p, unsigned v) { p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8); }
static void put32(uint8_t *p, uint32_t v) { put16(p,v);put16(p+2,v>>16); }
static void wire_ascii(uint8_t *p, uint16_t *n, const char *text) {
    size_t count=strlen(text); assert(count<=254); *n=(uint16_t)(3+2*count);p[0]=(uint8_t)(count+1);
    for(size_t i=0;i<count;++i) put16(p+1+2*i,(unsigned char)text[i]);
    put16(p+1+2*count,0);
}
static void check(int ok,const char *label) {
    if(!ok){fprintf(stderr,"FAIL %s\n",label);exit(1);}++checks;
}
static void reset(void) {
    inventory_mode=reindex_mode=reindexes=0;
    artist_index_drop(&device);   /* a fresh connection */
    memset(&device,0,sizeof(device));memset(&live,0,sizeof(live));
    device.device_family=ZUNE_FAMILY_PAVO;device.mtpz_authenticated=1;
    device.storage_id=0x10001;device.serial="TEST-DEVICE-A";
    live.version=1;live.handle=7;live.storage_id=device.storage_id;live.format=0xb218;
    strcpy(live.serial,device.serial);wire_ascii(live.name_wire,&live.name_len,"Artist");
    wire_ascii(live.filename_wire,&live.filename_len,"Artist.art");
    live.persistent_id[0]=0x51;live.da99[0]=0x72; /* preserved, not necessarily zero */
    memset(next_guid,0x42,16);calls=writes=read_fail_at=descriptor_mode=malformed_prop=malformed_mode=cancel_at=write_mode=post_write_change=0;
}
int ptp_transaction(ptp_session_t *session,uint16_t op,uint32_t *params,int count,
                    uint16_t flags,uint8_t *send,uint64_t send_len,uint8_t **data,uint32_t *len,
                    uint16_t *response,uint32_t *response_params,int *response_count) {
    if(op==0x9108) {
        assert(!count&&!params&&flags==PTP_DP_NODATA&&!send&&!send_len&&!data&&!len);
        reindexes++;*response=session->last_response=reindex_mode==1?0x2005:reindex_mode==2?PTP_ERROR_IO:PTP_RC_OK;
        *response_count=reindex_mode==3?2:0;
        if(reindex_mode==4)device.cancel_requested=1;
        return reindex_mode==2?-1:0;
    }
    assert(session==&device.ptp && count==2 && params && !response_params && !response_count);
    ++calls;*response=session->last_response=0x2001;
    if(op==MTP_OC_SetObjectPropValue) {
        assert(flags==PTP_DP_SENDDATA&&params[0]==7&&params[1]==0xda97&&send&&send_len==16&&!data&&!len);
        ++writes;
        if(write_mode==1){*response=session->last_response=0x2005;return -1;}
        if(write_mode==2){*response=session->last_response=PTP_ERROR_IO;return -1;}
        if(write_mode!=4)memcpy(live.original_da97,send,16);
        if(write_mode==3){*response=session->last_response=0x2002;return -1;}
        if(write_mode==5){*response=session->last_response=0x2005;return -1;}
        if(write_mode==6){read_fail_at=calls+1;return 0;}
        if(write_mode==7){device.cancel_requested=1;return 0;}
        if(write_mode==8){device.serial="TEST-DEVICE-B";return 0;}
        if(write_mode==9){read_fail_at=calls+1;*response=session->last_response=0x2005;return -1;}
        switch(post_write_change) {
        case 1:live.name_wire[1]^=1;break;
        case 2:live.filename_wire[1]^=1;break;
        case 3:live.persistent_id[0]^=1;break;
        case 4:live.da99[0]^=1;break;
        case 5:live.storage_id++;break;
        case 6:live.format=0x3009;break;
        default:break;
        }
        return 0;
    }
    assert(flags==PTP_DP_GETDATA&&!send&&!send_len&&data&&len);
    *data=NULL;*len=0;
    if(calls==read_fail_at){*response=session->last_response=PTP_ERROR_IO;return -1;}
    uint8_t value[1024]={0};uint32_t size=0;
    if(op==MTP_OC_GetObjectPropDesc) {
        assert(params[0]==0xda97&&params[1]==0xb218);
        put16(value,0xda97);put16(value+2,0xa);value[4]=1;size=26;
        if(descriptor_mode==1)value[0]^=1;
        if(descriptor_mode==2)put16(value+2,6);
        if(descriptor_mode==3)value[4]=0;
        if(descriptor_mode==4)value[25]=1;
        if(descriptor_mode==5)size=25;
        if(descriptor_mode==6)size=27;
    } else {
        assert(op==MTP_OC_GetObjectPropValue&&params[0]==7);
        switch(params[1]) {
        case 0xdc02:put16(value,live.format);size=2;break;
        case 0xdc01:put32(value,live.storage_id);size=4;break;
        case 0xdc44:memcpy(value,live.name_wire,live.name_len);size=live.name_len;break;
        case 0xdc07:memcpy(value,live.filename_wire,live.filename_len);size=live.filename_len;break;
        case 0xdc41:memcpy(value,live.persistent_id,16);size=16;break;
        case 0xda99:memcpy(value,live.da99,16);size=16;break;
        case 0xda97:memcpy(value,live.original_da97,16);size=16;break;
        default:assert(!"nonallowlisted property");
        }
        if(params[1]==malformed_prop) {
            if(malformed_mode==1)--size;
            if(malformed_mode==2)++size;
            if(malformed_mode==3){value[0]=255;size=5;}
            if(malformed_mode==4)put16(value+size-2,1);
            if(malformed_mode==5)put16(value+1,0xd800);
            if(malformed_mode==6)put16(value+1,0);
        }
    }
    *data=malloc(size);assert(*data);memcpy(*data,value,size);*len=size;
    if(calls==cancel_at)device.cancel_requested=1;
    return 0;
}

static const char *catalog="42424242-4242-4242-4242-424242424242";
static ZuneHDArtistSnapshot snapshot(void) {
    ZuneHDArtistSnapshot state;unsigned before=writes;
    check(zune_hd_art_inspect_artist(&device,"Artist",&state)==ZUNE_HD_ART_OK,"public snapshot succeeds");
    check(state.handle==7&&writes==before,"snapshot preserves artist without writes");return state;
}
int main(void) {
    ZuneHDArtistSnapshot state;ZuneHDArtistResult result;ZuneHDReindexResult reindex;
    reset();inventory_mode=1;
    check(zune_hd_art_inspect_artist(&device,"Artist",&state)==ZUNE_HD_ART_OK&&!state.handle&&!writes,"absent artist never created");
    reset();device.hd_art_active=1;state=snapshot();
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_INVALID&&!writes,"readonly inspect allowed in READY but enrollment forbidden");
    device.hd_art_active=0;
    check(state.persistent_id[0]==0x51&&state.da99[0]==0x72&&!strcmp(state.serial,"TEST-DEVICE-A"),"exact identity evidence retained");
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_OK,"zero-only enrollment succeeds");
    check(result.handle==7&&result.write_attempted&&!result.created&&!result.transport_uncertain&&writes==1,"one guarded metadata assignment only");
    check(!memcmp(live.original_da97,next_guid,16)&&live.persistent_id[0]==0x51&&live.da99[0]==0x72,"unrelated identities unchanged");
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_IDENTITY_CONFLICT&&writes==1,"stale zero snapshot never repeated");
    state=snapshot();
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_OK&&!result.write_attempted&&writes==1,"already bound same GUID reused");
    check(zune_hd_art_enroll_artist(&device,&state,"11223344-1122-3344-5566-778899aabbcc",&result)==ZUNE_HD_ART_IDENTITY_CONFLICT&&writes==1,"nonzero catalog never replaced");
    for(unsigned mode=2;mode<=5;mode++) {
        reset();state=snapshot();inventory_mode=mode;
        check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)!=ZUNE_HD_ART_OK&&!writes&&!result.write_attempted,"incomplete duplicate or colliding inventory refuses write");
    }
    for(unsigned field=0;field<6;field++) {
        reset();state=snapshot();
        switch(field){case 0:live.name_wire[1]^=1;break;case 1:live.filename_wire[1]^=1;break;
            case 2:live.persistent_id[0]^=1;break;case 3:live.da99[0]^=1;break;
            case 4:device.serial="ANOTHER";break;case 5:live.storage_id++;break;}
        check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)!=ZUNE_HD_ART_OK&&!writes&&!result.write_attempted,"stale exact identity rejected");
    }
    for(unsigned mode=1;mode<=6;mode++) {
        reset();descriptor_mode=mode;
        check(zune_hd_art_inspect_artist(&device,"Artist",&state)!=ZUNE_HD_ART_OK&&!state.handle&&!writes,"malformed descriptor rejected");
    }
    for(unsigned mode=1;mode<=6;mode++) {
        reset();malformed_prop=0xdc44;malformed_mode=mode;
        check(zune_hd_art_inspect_artist(&device,"Artist",&state)!=ZUNE_HD_ART_OK&&!state.handle&&!writes,"malformed wire strings rejected");
    }
    reset();state=snapshot();state.name_len=512;
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_INVALID&&!writes,"oversized snapshot length rejected");
    reset();state=snapshot();memset(state.serial,'x',sizeof(state.serial));
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_INVALID&&!writes,"unterminated snapshot serial rejected");
    reset();state=snapshot();state.version=2;
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_INVALID&&!writes,"unsupported snapshot version rejected");
    reset();state=snapshot();device.cancel_requested=1;
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_CANCELLED&&!writes&&!result.write_attempted,"pre-write cancel performs no USB write");
    reset();state=snapshot();cancel_at=calls+1;
    check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)==ZUNE_HD_ART_CANCELLED&&!writes&&!result.write_attempted,"inventory cancellation does not write");
    for(unsigned mode=1;mode<=9;mode++) {
        reset();state=snapshot();write_mode=mode;
        check(zune_hd_art_enroll_artist(&device,&state,catalog,&result)!=ZUNE_HD_ART_OK&&writes==1&&result.write_attempted,"unverified assignment never retried");
        if(mode==1)check(!result.transport_uncertain&&!device.hd_transport_uncertain,"definite refusal with unchanged readback remains usable");
        else check(result.transport_uncertain&&device.hd_transport_uncertain,"uncertain write requires reconnect and retained journal");
    }
    reset();check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_OK&&reindex.accepted&&reindex.safe_to_continue&&reindexes==1,"checked reindex performs one accepted operation");
    reset();reindex_mode=1;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_IO_ERROR&&!reindex.accepted&&reindex.safe_to_continue&&reindexes==1,"definite reindex refusal reported");
    reset();reindex_mode=2;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_IO_ERROR&&reindex.transport_uncertain&&!reindex.safe_to_continue&&reindexes==1,"unanswered reindex no retry");
    reset();reindex_mode=3;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_IO_ERROR&&reindex.transport_uncertain&&!reindex.safe_to_continue,"malformed reindex ACK no continuation");
    reset();device.hd_transport_uncertain=1;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_INVALID&&reindex.transport_uncertain&&!reindex.safe_to_continue&&!reindex.attempted&&!reindexes,"early uncertain connection remains explicitly uncertain");
    reset();device.cancel_requested=1;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_CANCELLED&&!reindex.attempted&&!reindex.safe_to_continue&&!reindexes,"pre-reindex cancellation sends nothing");
    reset();reindex_mode=4;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_CANCELLED&&reindex.attempted&&reindex.accepted&&!reindex.safe_to_continue&&!reindex.transport_uncertain&&reindexes==1,"post-ACK cancellation preserves accepted result but refuses continuation");
    reset();device.hd_art_active=1;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_INVALID&&!reindex.attempted&&!reindexes,"reindex forbidden inside catalog");
    reset();device.device_family=ZUNE_FAMILY_KEEL;check(zune_hd_art_reindex(&device,&reindex)==ZUNE_HD_ART_UNSUPPORTED&&!reindexes,"classic unaffected");
    artist_index_drop(&device);
    printf("HD enrollment public API: %u checks passed\n",checks);return 0;
}
