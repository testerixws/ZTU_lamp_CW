#include "app_config.h"
#include "detached.h"
#include "switch_debug.h"
#include "tal_network_mgr.h"
#include "tal_system.h"
#include "tal_attribute_rw.h"
#include "tkl_data_transceiver.h"

static BOOL_T failed;
static UINT32_T failed_at;

static VOID_T mark_failed(VOID_T)
{
    failed_at = tal_system_get_millisecond();
    failed = TRUE;
}

BOOL_T detached_error(UINT32_T now)
{
    if (failed && now - failed_at >= 600) failed = FALSE;
    return failed;
}

VOID_T binding_send(UINT8_T command)
{
    TKL_ZG_AUX_T aux = {0};
    TKL_ZCL_FRAME_T frame = {.zcl_hdr = {.disable_rsp = 1}};
    UINT8_T empty = 0;
    OPERATE_RET ret;
    TKL_NWK_BASIC_STATE_E network;
    if (command > 1) return;
    network = tal_zg_nwk_base_status_get();
    if (network != TKL_NODE_JOINED_NETWORK) {
        SWITCH_TRACE("BIND EP2 skipped cmd=%d network=%d\r\n", command, network);
        mark_failed();
        return;
    }
    /* TuyaOS 3.12 TAL filters command IDs 0/1 on non-Tuya centralized
     * networks. Use the same APS binding lookup as TAL, with no payload. */
    aux.mode = ZG_BINDING_MODE;
    aux.src_ep = SWITCH_CLIENT_EP;
    aux.profile = ZHA_PROFILE_ID;
    aux.cluster = CLUSTER_ON_OFF_CLUSTER_ID;
    frame.zcl_hdr.frame_type = ZG_ZCL_FRAME_TYPE_SPEC_TO_CLUSTER;
    frame.zcl_hdr.direction = ZG_ZCL_DATA_CLIENT_TO_SERVER;
    frame.zcl_hdr.seq_number = tkl_zcl_seq_num_get();
    frame.zcl_hdr.command_id = command;
    frame.payload = &empty;
    SWITCH_TRACE("BIND EP2 seq=%d cmd=%d\r\n", frame.zcl_hdr.seq_number, command);
    ret = tkl_zg_aps_send(&aux, &frame);
    SWITCH_TRACE("TX EP2 seq=%d aps=%d\r\n", frame.zcl_hdr.seq_number, ret);
    if (ret != OPRT_OK) mark_failed();
}

static VOID_T report_enum(UINT16_T attr, UINT8_T code)
{
    OPERATE_RET ret;
    UINT8_T payload[] = {attr & 0xff, attr >> 8,
                         ATTR_ENUM8_ATTRIBUTE_TYPE, 0};
    TKL_ZG_AUX_T aux = {0};
    TKL_ZCL_FRAME_T frame = {.zcl_hdr = {.disable_rsp = 1}};
    aux.mode = ZG_UNICAST_MODE;
    aux.src_ep = SWITCH_ENDPOINT;
    aux.dst_ep = 1;
    aux.profile = ZHA_PROFILE_ID;
    aux.cluster = CLUSTER_ON_OFF_CLUSTER_ID;
    aux.addr.send.dst_addr = 0;
    frame.zcl_hdr.frame_type = ZG_ZCL_FRAME_TYPE_GLOBAL;
    frame.zcl_hdr.direction = ZG_ZCL_DATA_SERVER_TO_CLIENT;
    frame.zcl_hdr.seq_number = tkl_zcl_seq_num_get();
    frame.zcl_hdr.command_id = CMD_REPORT_ATTRIBUTES_COMMAND_ID;
    payload[3] = code;
    frame.payload = payload;
    frame.payload_len = sizeof(payload);
    ret = tkl_zg_aps_send(&aux, &frame);
    SWITCH_TRACE("REPORT attr=%d aps=%d\r\n", attr, ret);
    if (attr == SWITCH_ATTR_ACTION && ret != OPRT_OK) mark_failed();
}

VOID_T report_mode(BOOL_T detached)
{
    if (tal_zg_nwk_base_status_get() == TKL_NODE_JOINED_NETWORK)
        report_enum(SWITCH_ATTR_MODE, detached ? 1 : 0);
}

/* Explicit Report Attributes on EP1. No binding, reporting timer or retained
 * value: two equal gestures must produce two separate transactions. */
VOID_T button_send_event(BUTTON_EVENT_E event, BOOL_T detached)
{
    UINT8_T code;
    if (!detached && event != BUTTON_SHORT) return;
    switch (event) {
    case BUTTON_SHORT: code = 4; break; /* Keep codes 1..3 compatible with 0.2.0. */
    case BUTTON_DOUBLE: code = 1; break;
    case BUTTON_TRIPLE: code = 2; break;
    case BUTTON_LONG: code = 3; break;
    default: return;
    }
    if (tal_zg_nwk_base_status_get() != TKL_NODE_JOINED_NETWORK) {
        mark_failed();
        return;
    }
    report_enum(SWITCH_ATTR_ACTION, code);
}
