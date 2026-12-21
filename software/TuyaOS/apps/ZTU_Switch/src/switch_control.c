#include "app_config.h"
#include "relay.h"
#include "switch_control.h"
#include "tal_attribute_rw.h"
#include "tal_data_receive.h"
#include "tal_nv_flash.h"
#include "tal_reset_factory.h"
#include "tal_system.h"

#define SETTINGS_KEY 0
#define SETTINGS_FORMAT 1
#define SETTINGS_QUIET_MS 1000
#define SETTINGS_RETRY_MS 5000

static UINT8_T startup = SWITCH_STARTUP_OFF;
static UINT8_T last_on;
static UINT8_T saved_startup = SWITCH_STARTUP_OFF;
static UINT8_T saved_on;
static UINT8_T published_on = 0xFF;
static BOOL_T startup_publish_pending = TRUE;
static BOOL_T changed;
static UINT32_T changed_at;
static UINT32_T save_delay;

static BOOL_T startup_valid(UINT8_T value)
{
    return value <= SWITCH_STARTUP_TOGGLE || value == SWITCH_STARTUP_PREVIOUS;
}

VOID_T switch_control_start(VOID_T)
{
    UINT8_T record[3];
    BOOL_T target;
    TUYA_RESET_REASON_E reason = tal_system_get_reset_reason(NULL);

    if (tal_kv_flash_read(SETTINGS_KEY, sizeof(record), record) == TAL_KV_SUCC &&
        record[0] == SETTINGS_FORMAT && startup_valid(record[1]) && record[2] <= 1) {
        startup = saved_startup = record[1];
        last_on = saved_on = record[2];
    }

    target = last_on;
    if (reason == TUYA_RESET_REASON_POWERON || reason == TUYA_RESET_REASON_BROWNOUT) {
        if (startup <= SWITCH_STARTUP_ON) target = startup;
        if (startup == SWITCH_STARTUP_TOGGLE) target = !target;
    }
    relay_request(target);
}

VOID_T switch_control_service(UINT32_T now_ms)
{
    BOOL_T on;
    if (startup_publish_pending &&
        tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                               SWITCH_ATTR_STARTUP_ON_OFF, &startup, ATTR_ENUM8_ATTRIBUTE_TYPE) == OPRT_OK) {
        startup_publish_pending = FALSE;
    }
    if (relay_get_state(&on)) {
        UINT8_T completed_on = on ? 1 : 0;
        if (last_on != completed_on) changed = TRUE;
        last_on = completed_on;
        if (published_on != last_on &&
            tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                                   SWITCH_ATTR_ON_OFF, &last_on, ATTR_BOOLEAN_ATTRIBUTE_TYPE) == OPRT_OK) {
            published_on = last_on;
        }
    }
    if (changed) {
        changed = FALSE;
        changed_at = now_ms;
        save_delay = SETTINGS_QUIET_MS;
    }
    if ((saved_startup != startup || saved_on != last_on) && now_ms - changed_at >= save_delay) {
        UINT8_T record[] = {SETTINGS_FORMAT, startup, last_on};
        if (tal_kv_flash_write(SETTINGS_KEY, sizeof(record), record) == TAL_KV_SUCC) {
            saved_startup = startup;
            saved_on = last_on;
        } else {
            changed_at = now_ms;
            save_delay = SETTINGS_RETRY_MS;
        }
    }
}

TAL_MSG_RET_E tal_zcl_specific_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    BOOL_T accepted;
    if (!msg || msg->dst_ep != SWITCH_ENDPOINT || msg->direction != ZG_ZCL_DATA_CLIENT_TO_SERVER) {
        return ZCL_MSG_RET_UNSUP_COMMAND;
    }
    if (msg->cluster == CLUSTER_IDENTIFY_CLUSTER_ID) return ZCL_MSG_RET_SUCCESS;
    if (msg->cluster != CLUSTER_ON_OFF_CLUSTER_ID) return ZCL_MSG_RET_UNSUP_CLUSTER;
    if (msg->command > 2) return ZCL_MSG_RET_UNSUP_COMMAND;
    if (msg->length != 0) return ZCL_MSG_RET_INVALID_VALUE;
    accepted = msg->command == 2 ? relay_toggle() : relay_request(msg->command == 1);
    return accepted ? ZCL_MSG_RET_SUCCESS : ZCL_MSG_RET_FAILED;
}

TAL_MSG_RET_E tal_zcl_general_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    /* Read, Write and Configure Reporting are handled by the SDK. */
    return msg ? ZCL_MSG_RET_SUCCESS : ZCL_MSG_RET_INVALID_VALUE;
}

TAL_WRITE_RET_E tal_zg_pre_write_attribute_callback(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec)
{
    if (!rec) return WRITE_RET_INVALID_VALUE;
    if (ep != SWITCH_ENDPOINT || cluster != CLUSTER_ON_OFF_CLUSTER_ID) return WRITE_RET_SUCCESS;
    if (rec->attr_id == SWITCH_ATTR_ON_OFF) return WRITE_RET_UNSUP_ATTR;
    if (rec->attr_id == SWITCH_ATTR_STARTUP_ON_OFF &&
        (rec->data_type != ATTR_ENUM8_ATTRIBUTE_TYPE || rec->data_len != 1 ||
         !rec->attr_data || !startup_valid(rec->attr_data[0]))) {
        return WRITE_RET_INVALID_VALUE;
    }
    return WRITE_RET_SUCCESS;
}

TAL_WRITE_RET_E tal_zg_post_write_attribute_callback(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec)
{
    TAL_WRITE_RET_E ret = tal_zg_pre_write_attribute_callback(ep, cluster, rec);
    if (ret == WRITE_RET_SUCCESS && ep == SWITCH_ENDPOINT && cluster == CLUSTER_ON_OFF_CLUSTER_ID &&
        rec->attr_id == SWITCH_ATTR_STARTUP_ON_OFF && startup != rec->attr_data[0]) {
        startup = rec->attr_data[0];
        changed = TRUE;
    }
    return ret;
}

VOID_T tal_zg_reset_factory_default_callback(TAL_RESET_TYPE_T type)
{
    (void)type;
    startup_publish_pending = TRUE;
    published_on = 0xFF;
}
