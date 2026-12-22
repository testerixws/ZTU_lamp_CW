#include "app_config.h"
#include "switch_debug.h"
#include "relay.h"
#include "detached.h"
#include "switch_control.h"
#include "tal_attribute_rw.h"
#include "tal_data_receive.h"
#include "tal_nv_flash.h"
#include "tal_reset_factory.h"
#include "tal_system.h"
#include "tal_zcl_identify.h"

#define SETTINGS_KEY 0
/* Same record size as v1. Byte 2: bit 0 logical on/off, bits 1..2 LED mode, bit 3 detached. */
#define SETTINGS_FORMAT 3
static BOOL_T detached;
static BOOL_T saved_detached;
static BOOL_T mode_pending = TRUE;
static UINT8_T mode_value;

/* Some stack paths consume Identify before the application callback.
 * Poll the SDK timer at low frequency as well as handling the command. */
static UINT32_T identify_start_ms, identify_duration_ms;
BOOL_T switch_identifying(UINT32_T now_ms)
{
    static UINT32_T last_poll;
    static BOOL_T sdk_active;
    if (now_ms - last_poll >= 200) {
        UINT16_T remaining = 0;
        last_poll = now_ms;
        sdk_active = tal_zg_identify_time_get(SWITCH_ENDPOINT, &remaining) && remaining;
    }
    if (now_ms - identify_start_ms >= identify_duration_ms) identify_duration_ms = 0;
    return sdk_active || identify_duration_ms != 0;
}

BOOL_T switch_detached(VOID_T)
{
    return detached;
}
#define SETTINGS_QUIET_MS 1000
#define SETTINGS_RETRY_MS 5000

static UINT8_T startup = SWITCH_STARTUP_OFF;
static UINT8_T last_on;
static UINT8_T saved_startup = SWITCH_STARTUP_OFF;
static UINT8_T saved_on;
static UINT8_T published_on = 0xFF;
static BOOL_T startup_publish_pending = TRUE;
static UINT8_T backlight = BACKLIGHT_NORMAL;
static UINT8_T saved_backlight = BACKLIGHT_NORMAL;
static BOOL_T backlight_publish_pending = TRUE;
static BOOL_T changed;

BOOL_T switch_state(VOID_T)
{
    return (detached || (mode_pending && relay_transition_pending())) ? last_on != 0 : relay_is_on();
}

static VOID_T virtual_command(UINT8_T command)
{
    UINT8_T desired = command == 2 ? !last_on : command;
    if (desired != last_on) {
        last_on = desired;
        changed = TRUE;
    }
    SWITCH_TRACE("VIRTUAL cmd=%d state=%d\r\n", command, desired);
    binding_send(desired);
}

BOOL_T switch_set_mode(BOOL_T enabled)
{
    if (enabled == detached) return TRUE;
    if (!relay_set_detached(enabled, last_on)) return FALSE;
    detached = enabled;
    mode_pending = TRUE;
    changed = TRUE;
    return TRUE;
}

VOID_T switch_click(VOID_T)
{
    if (detached) virtual_command(2);
    else relay_toggle();
}

BOOL_T switch_led_state(BOOL_T on)
{
    if (backlight == BACKLIGHT_OFF) return FALSE;
    return backlight == BACKLIGHT_INVERTED ? !on : on;
}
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
        startup_valid(record[1]) &&
        ((record[0] == 1 && record[2] <= 1) ||
         (record[0] == 2 && (record[2] >> 1) <= BACKLIGHT_INVERTED) ||
         (record[0] == SETTINGS_FORMAT && record[2] < 16 && ((record[2] >> 1) & 3) <= BACKLIGHT_INVERTED))) {
        startup = saved_startup = record[1];
        last_on = saved_on = record[2] & 1;
        if (record[0] >= 2) backlight = saved_backlight = (record[2] >> 1) & 3;
        if (record[0] == SETTINGS_FORMAT) detached = saved_detached = (record[2] & 8) != 0;
    }

    target = last_on;
    if (reason == TUYA_RESET_REASON_POWERON || reason == TUYA_RESET_REASON_BROWNOUT) {
        if (startup <= SWITCH_STARTUP_ON) target = startup;
        if (startup == SWITCH_STARTUP_TOGGLE) target = !target;
    }
    if (detached) relay_set_detached(TRUE, last_on);
    else relay_request(target);
}

VOID_T switch_control_service(UINT32_T now_ms)
{
    BOOL_T on;
    if (backlight_publish_pending &&
        tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                               SWITCH_ATTR_BACKLIGHT, &backlight, ATTR_ENUM8_ATTRIBUTE_TYPE) == OPRT_OK) {
        backlight_publish_pending = FALSE;
        SWITCH_TRACE("LED mode=%d\r\n", backlight, 0);
    }
    if (startup_publish_pending &&
        tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                               SWITCH_ATTR_STARTUP_ON_OFF, &startup, ATTR_ENUM8_ATTRIBUTE_TYPE) == OPRT_OK) {
        startup_publish_pending = FALSE;
    }
    if (detached || (!(mode_pending && relay_transition_pending()) && relay_get_state(&on))) {
        if (detached) on = last_on;
        UINT8_T completed_on = on ? 1 : 0;
        if (last_on != completed_on) changed = TRUE;
        last_on = completed_on;
        if (published_on != last_on &&
            tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                                   SWITCH_ATTR_ON_OFF, &last_on, ATTR_BOOLEAN_ATTRIBUTE_TYPE) == OPRT_OK) {
            published_on = last_on;
            SWITCH_TRACE("STATE on=%d\r\n", last_on, 0);
        }
    }
    if (relay_transition_pending()) return;
    if (mode_pending) {
        mode_value = detached ? 1 : 0;
        if (tal_zg_write_attribute(SWITCH_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                                   SWITCH_ATTR_MODE, &mode_value, ATTR_ENUM8_ATTRIBUTE_TYPE) == OPRT_OK) {
            mode_pending = FALSE;
            SWITCH_TRACE("MODE detached=%d\r\n", mode_value, 0);
        }
    }
    if (changed) {
        changed = FALSE;
        changed_at = now_ms;
        save_delay = saved_detached != detached ? 0 : SETTINGS_QUIET_MS;
    }

    if ((saved_detached != detached || saved_startup != startup || saved_on != last_on || saved_backlight != backlight) && now_ms - changed_at >= save_delay) {
        UINT8_T record[] = {SETTINGS_FORMAT, startup, (UINT8_T)((detached ? 8 : 0) | (backlight << 1) | last_on)};
        if (tal_kv_flash_write(SETTINGS_KEY, sizeof(record), record) == TAL_KV_SUCC) {
            saved_detached = detached;
            saved_startup = startup;
            saved_on = last_on;
            saved_backlight = backlight;
        } else {
            changed_at = now_ms;
            save_delay = SETTINGS_RETRY_MS;
        }
    }
}

TAL_MSG_RET_E tal_zcl_specific_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    BOOL_T accepted;
    if (msg) SWITCH_TRACE("ZCL specific cluster=%d cmd=%d\r\n", msg->cluster, msg->command);
    if (!msg || msg->dst_ep != SWITCH_ENDPOINT || msg->direction != ZG_ZCL_DATA_CLIENT_TO_SERVER) {
        return ZCL_MSG_RET_UNSUP_COMMAND;
    }
    if (msg->cluster == CLUSTER_IDENTIFY_CLUSTER_ID) {
        if (msg->command == 0) {
            if (msg->length != 2 || !msg->payload) return ZCL_MSG_RET_INVALID_VALUE;
            identify_start_ms = (UINT32_T)tal_system_get_millisecond();
            identify_duration_ms = 1000UL * (msg->payload[0] | ((UINT16_T)msg->payload[1] << 8));
            SWITCH_TRACE("IDENTIFY seconds=%d\r\n", identify_duration_ms / 1000, 0);
        }
        return ZCL_MSG_RET_SUCCESS;
    }
    if (msg->cluster != CLUSTER_ON_OFF_CLUSTER_ID) return ZCL_MSG_RET_UNSUP_CLUSTER;
    if (msg->command > 2) return ZCL_MSG_RET_UNSUP_COMMAND;
    if (msg->length != 0) return ZCL_MSG_RET_INVALID_VALUE;
    if (detached) {
        virtual_command(msg->command);
        return ZCL_MSG_RET_SUCCESS;
    }
    accepted = msg->command == 2 ? relay_toggle() : relay_request(msg->command == 1);
    return accepted ? ZCL_MSG_RET_SUCCESS : ZCL_MSG_RET_FAILED;
}

TAL_MSG_RET_E tal_zcl_general_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    if (msg) SWITCH_TRACE("ZCL general cluster=%d cmd=%d\r\n", msg->cluster, msg->command);
    /* Read, Write and Configure Reporting are handled by the SDK. */
    return msg ? ZCL_MSG_RET_SUCCESS : ZCL_MSG_RET_INVALID_VALUE;
}

TAL_WRITE_RET_E tal_zg_pre_write_attribute_callback(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec)
{
    if (!rec) return WRITE_RET_INVALID_VALUE;
    if (ep != SWITCH_ENDPOINT || cluster != CLUSTER_ON_OFF_CLUSTER_ID) return WRITE_RET_SUCCESS;
    if (rec->attr_id == SWITCH_ATTR_MODE &&
        (rec->data_type != ATTR_ENUM8_ATTRIBUTE_TYPE || rec->data_len != 1 ||
         !rec->attr_data || rec->attr_data[0] > 1)) return WRITE_RET_INVALID_VALUE;
    if (rec->attr_id == SWITCH_ATTR_BACKLIGHT &&
        (rec->data_type != ATTR_ENUM8_ATTRIBUTE_TYPE || rec->data_len != 1 ||
         !rec->attr_data || rec->attr_data[0] > BACKLIGHT_INVERTED)) return WRITE_RET_INVALID_VALUE;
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
    if (ret == WRITE_RET_SUCCESS && ep == SWITCH_ENDPOINT && cluster == CLUSTER_ON_OFF_CLUSTER_ID &&
        rec->attr_id == SWITCH_ATTR_BACKLIGHT && backlight != rec->attr_data[0]) {
        backlight = rec->attr_data[0];
        changed = TRUE;
        SWITCH_TRACE("LED mode=%d\r\n", backlight, 0);
    }
    if (ret == WRITE_RET_SUCCESS && ep == SWITCH_ENDPOINT && cluster == CLUSTER_ON_OFF_CLUSTER_ID &&
        rec->attr_id == SWITCH_ATTR_MODE && detached != rec->attr_data[0]) {
        if (!switch_set_mode(rec->attr_data[0])) return WRITE_RET_INVALID_VALUE;
    }
    return ret;
}

VOID_T tal_zg_reset_factory_default_callback(TAL_RESET_TYPE_T type)
{
    (void)type;
    mode_pending = TRUE;
    startup_publish_pending = TRUE;
    backlight_publish_pending = TRUE;
    published_on = 0xFF;
}
