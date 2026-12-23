/* Included from app_ep_cfg.c to reuse its Basic, Identify and Groups attributes. */
#include "ts2_logic.h"
#include "ts2_board.h"
static ts2_channel_t channels[2];
static u8 requested_mode[2];

void ts2_sync_modes(void) {
    for (unsigned i = 0; i < 2; ++i) {
        if (requested_mode[i] > 1) requested_mode[i] = channels[i].detached;
        if (requested_mode[i] != channels[i].detached)
            ts2_mode(&channels[i], requested_mode[i]);
    }
}

static status_t ts2_onoff(zclIncomingAddrInfo_t *addr, u8 cmd, void *payload) {
    (void)payload;
    u8 ep = addr->dstEp;
    if (ep < 1 || ep > 2 || cmd > ZCL_CMD_ONOFF_TOGGLE ||
        addr->dirCluster != ZCL_FRAME_CLIENT_SERVER_DIR) return ZCL_STA_UNSUP_CLUSTER_COMMAND;
    ts2_sync_modes();
    int action = ts2_command(channels, ep, cmd);
    wrk_rpt.extraSend = 1;
    if (action >= 0 && zb_isDeviceJoinedNwk()) {
        epInfo_t dst;
        TL_SETSTRUCTCONTENT(dst, 0);
        dst.profileId = HA_PROFILE_ID;
        dst.dstAddrMode = APS_DSTADDR_EP_NOTPRESETNT;
        if (action) zcl_onOff_onCmd(ep + 2, &dst, FALSE);
        else zcl_onOff_offCmd(ep + 2, &dst, FALSE);
    }
    return ZCL_STA_SUCCESS;
}

#define COUNT_TS2(x) (sizeof(x)/sizeof((x)[0]))
#define TS2_ATTRS(i) { \
    {ZCL_ATTRID_ONOFF, ZCL_BOOLEAN, RR, &channels[i].on}, \
    {0xF100, ZCL_BOOLEAN, RW, &requested_mode[i]}, \
    {ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_UINT16, R, (u8*)&zcl_attr_global_clusterRevision} }
static const zclAttrInfo_t attrs1[] = TS2_ATTRS(0);
static const zclAttrInfo_t attrs2[] = TS2_ATTRS(1);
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
}
