/* Included from app_ep_cfg.c to reuse its Basic, Identify and Groups attributes. */
#include "ts2_logic.h"
#include "ts2_board.h"
static ts2_channel_t channels[2];
static u8 requested_mode[2];

#include "ts2_runtime.inc"
#include "ts2_flash_check.h"

/* Runs after GPIO setup, before radio, NV and Zigbee stack startup. */
void ts2_preflight(void) {
    ts2_io_init();
    const char *reason=ts2_flash_blocker();
    if (reason) {
        ts2_log("STOP FLASH ");
        ts2_log(reason);
        ts2_log("\r\n");
        for (;;) ts2_flush();
    }
}

static status_t ts2_onoff(zclIncomingAddrInfo_t *addr, u8 cmd, void *payload) {
    (void)payload;
    u8 ep = addr->dstEp;
    if (ep < 1 || ep > 2 || cmd > ZCL_CMD_ONOFF_TOGGLE ||
        addr->dirCluster != ZCL_FRAME_CLIENT_SERVER_DIR) return ZCL_STA_UNSUP_CLUSTER_COMMAND;
    ts2_sync_modes();
    ts2_dispatch(ep,cmd);
    return ZCL_STA_SUCCESS;
}

#define COUNT_TS2(x) (sizeof(x)/sizeof((x)[0]))
#define TS2_ATTRS(i) \
    {ZCL_ATTRID_ONOFF, ZCL_BOOLEAN, RR, &channels[i].on}, \
    {ZCL_ATTRID_START_UP_ONOFF, ZCL_ENUM8, RW, &startup[i]}, \
    {0xF101, ZCL_ENUM8, RW, &led_request.red[i]}, \
    {0xF103, ZCL_ENUM8, R, &gesture[i]}, \
    {0xF100, ZCL_BOOLEAN, RW, &requested_mode[i]}, \
    {ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_UINT16, R, (u8*)&zcl_attr_global_clusterRevision}
static const zclAttrInfo_t attrs1[] = { TS2_ATTRS(0),
    {0xF104, ZCL_BOOLEAN, RW, &led_request.blue} };
static const zclAttrInfo_t attrs2[] = { TS2_ATTRS(1) };
#define TS2_BASIC {ZCL_CLUSTER_GEN_BASIC, MANUFACTURER_CODE_NONE, ZCL_BASIC_ATTR_NUM, basic_attrTbl, zcl_basic_register, app_basicCb}
#define TS2_GROUPS {ZCL_CLUSTER_GEN_GROUPS, MANUFACTURER_CODE_NONE, ZCL_GROUP1_ATTR_NUM, group1_attrTbl, zcl_group_register, NULL}
#define TS2_ONOFF(a) {ZCL_CLUSTER_GEN_ON_OFF, MANUFACTURER_CODE_NONE, COUNT_TS2(a), a, zcl_onOff_register, ts2_onoff}
static const zcl_specClusterInfo_t first[] = {
    TS2_BASIC,
    {ZCL_CLUSTER_GEN_IDENTIFY, MANUFACTURER_CODE_NONE, ZCL_IDENTIFY_ATTR_NUM, identify_attrTbl, zcl_identify_register, app_identifyCb},
    TS2_GROUPS, TS2_ONOFF(attrs1)
};
static const zcl_specClusterInfo_t second[] = {TS2_BASIC, TS2_GROUPS, TS2_ONOFF(attrs2)};
static const zcl_specClusterInfo_t key[] = {TS2_BASIC};
static u16 in1[] = {ZCL_CLUSTER_GEN_BASIC, ZCL_CLUSTER_GEN_IDENTIFY, ZCL_CLUSTER_GEN_GROUPS, ZCL_CLUSTER_GEN_ON_OFF};
static u16 in2[] = {ZCL_CLUSTER_GEN_BASIC, ZCL_CLUSTER_GEN_GROUPS, ZCL_CLUSTER_GEN_ON_OFF};
static u16 inKey[] = {ZCL_CLUSTER_GEN_BASIC};
static u16 otaOut[] = {ZCL_CLUSTER_OTA};
static u16 keyOut[] = {ZCL_CLUSTER_GEN_ON_OFF};
/* HA 0x0000 = On/Off Switch. Only EP1 is an OTA client. */
af_simple_descriptor_t ts2_eps[] = {
    {HA_PROFILE_ID, HA_DEV_ONOFF_OUTPUT, 1, 1, 0, COUNT_TS2(in1), 1, in1, otaOut},
    {HA_PROFILE_ID, HA_DEV_ONOFF_OUTPUT, 2, 1, 0, COUNT_TS2(in2), 0, in2, NULL},
    {HA_PROFILE_ID, 0x0000, 3, 1, 0, COUNT_TS2(inKey), 1, inKey, keyOut},
    {HA_PROFILE_ID, 0x0000, 4, 1, 0, COUNT_TS2(inKey), 1, inKey, keyOut}
};
void ts2_register(void) {
    for (u8 i = 0; i < COUNT_TS2(ts2_eps); ++i)
        af_endpointRegister(i+1, &ts2_eps[i], zcl_rx_handler, NULL);
    zcl_reportingTabInit();
    zcl_register(1, COUNT_TS2(first), (zcl_specClusterInfo_t*)first);
    zcl_register(2, COUNT_TS2(second), (zcl_specClusterInfo_t*)second);
    for (u8 ep = 3; ep <= 4; ++ep)
        zcl_register(ep, COUNT_TS2(key), (zcl_specClusterInfo_t*)key);
    ts2_log("ZIGBEE IEEE=0x");
    const u8 *ieee=ZB_PIB_EXTENDED_ADDRESS();
    for (int i=7;i>=0;--i) {
        const char *digits="0123456789abcdef";
        char pair[3]={digits[ieee[i]>>4],digits[ieee[i]&15],0};
        ts2_log(pair);
    }
    ts2_log("\r\n");
    ts2_load();
    ts2_apply_outputs();
}
