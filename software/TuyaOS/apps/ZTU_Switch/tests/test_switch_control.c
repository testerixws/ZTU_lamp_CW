#include <assert.h>
#include <string.h>

#include "app_config.h"
#include "relay.h"
#include "switch_control.h"
#include "tal_attribute_rw.h"
#include "tal_data_receive.h"
#include "tal_nv_flash.h"
#include "tal_system.h"

static UINT8_T saved[3];
static BOOL_T record_exists;
static BOOL_T request_ok = TRUE;
static BOOL_T requested;
static BOOL_T relay_known;
static BOOL_T relay_on;
static UINT8_T reported = 0xFF;
static UINT8_T published_startup = 0xFF;
static unsigned writes;
static BOOL_T fail_write;
static TUYA_RESET_REASON_E reset_reason = TUYA_RESET_REASON_POWERON;

BOOL_T relay_request(BOOL_T on)
{
    if (!request_ok) return FALSE;
    requested = on;
    return TRUE;
}

BOOL_T relay_toggle(VOID_T)
{
    return relay_request(!requested);
}

BOOL_T relay_get_state(BOOL_T *on)
{
    if (!relay_known) return FALSE;
    *on = relay_on;
    return TRUE;
}

TUYA_RESET_REASON_E tal_system_get_reset_reason(CHAR_T **describe)
{
    assert(!describe);
    return reset_reason;
}

TAL_KV_STATUS_T tal_kv_flash_read(UINT8_T key, UINT16_T len, UINT8_T *record)
{
    assert(key == 0 && len == sizeof(saved));
    if (!record_exists) return TAL_KV_KEY_NO_FOUND;
    memcpy(record, saved, len);
    return TAL_KV_SUCC;
}

TAL_KV_STATUS_T tal_kv_flash_write(UINT8_T key, UINT16_T len, UINT8_T *record)
{
    assert(key == 0 && len == sizeof(saved));
    writes++;
    if (fail_write) return TAL_KV_NORMAL_ERR;
    memcpy(saved, record, len);
    return TAL_KV_SUCC;
}

OPERATE_RET tal_zg_write_attribute(UINT8_T ep, UINT16_T cluster, UINT16_T attr,
                                   VOID_T *data, ZG_ATTR_TYPE_E type)
{
    assert(ep == SWITCH_ENDPOINT && cluster == CLUSTER_ON_OFF_CLUSTER_ID);
    if (attr == SWITCH_ATTR_ON_OFF) {
        assert(type == ATTR_BOOLEAN_ATTRIBUTE_TYPE);
        reported = *(UINT8_T *)data;
    } else {
        if (attr == SWITCH_ATTR_BACKLIGHT) {
            assert(type == ATTR_ENUM8_ATTRIBUTE_TYPE && *(UINT8_T *)data <= 2);
            return OPRT_OK;
        }
        assert(attr == SWITCH_ATTR_STARTUP_ON_OFF && type == ATTR_ENUM8_ATTRIBUTE_TYPE);
        published_startup = *(UINT8_T *)data;
    }
    return OPRT_OK;
}

static void check_commands_and_save(void)
{
    TAL_ZCL_MSG_T msg = {.dst_ep = SWITCH_ENDPOINT, .direction = ZG_ZCL_DATA_CLIENT_TO_SERVER,
                         .cluster = CLUSTER_ON_OFF_CLUSTER_ID, .command = 1};
    UINT8_T value = 3;
    TAL_ATTR_REC_T rec = {SWITCH_ATTR_STARTUP_ON_OFF, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, &value};
    switch_control_start();
    assert(!requested);
    switch_control_service(0);
    assert(published_startup == SWITCH_STARTUP_OFF && reported == 0xFF && !writes);

    msg.length = 1;
    assert(tal_zcl_specific_msg_recv_callback(&msg) == ZCL_MSG_RET_INVALID_VALUE && !requested);
    msg.length = 0;
    assert(tal_zcl_specific_msg_recv_callback(&msg) == ZCL_MSG_RET_SUCCESS && requested);
    switch_control_service(20);
    assert(reported == 0xFF);
    relay_known = relay_on = TRUE;
    switch_control_service(50);
    assert(reported == 1 && !writes);

    assert(tal_zg_pre_write_attribute_callback(SWITCH_ENDPOINT, msg.cluster, &rec) == WRITE_RET_INVALID_VALUE);
    value = SWITCH_STARTUP_PREVIOUS;
    assert(tal_zg_post_write_attribute_callback(SWITCH_ENDPOINT, msg.cluster, &rec) == WRITE_RET_SUCCESS);
    switch_control_service(100);
    switch_control_service(1099);
    assert(!writes);
    fail_write = TRUE;
    switch_control_service(1100);
    assert(writes == 1);
    fail_write = FALSE;
    switch_control_service(6099);
    assert(writes == 1);
    switch_control_service(6100);
    assert(writes == 2 && saved[0] == 2 && saved[1] == SWITCH_STARTUP_PREVIOUS && saved[2] == 3);
    switch_control_service(7100);
    assert(writes == 2);

    msg.command = 2;
    assert(tal_zcl_specific_msg_recv_callback(&msg) == ZCL_MSG_RET_SUCCESS && !requested);
    request_ok = FALSE;
    msg.command = 1;
    assert(tal_zcl_specific_msg_recv_callback(&msg) == ZCL_MSG_RET_FAILED && !requested);
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        check_commands_and_save();
        return 0;
    }
    if (!strcmp(argv[1], "backlight")) {
        UINT8_T v = 0;
        TAL_ATTR_REC_T rec = {SWITCH_ATTR_BACKLIGHT, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, &v};
        switch_control_start();
        assert(!switch_led_state(FALSE) && switch_led_state(TRUE));
        for (; v <= 2; ++v) {
            assert(tal_zg_post_write_attribute_callback(1, CLUSTER_ON_OFF_CLUSTER_ID, &rec) == WRITE_RET_SUCCESS);
            assert(switch_led_state(TRUE) == (v == 1));
            assert(switch_led_state(FALSE) == (v == 2));
            assert(!requested);
        }
        assert(tal_zg_post_write_attribute_callback(1, CLUSTER_ON_OFF_CLUSTER_ID, &rec) == WRITE_RET_INVALID_VALUE);
        switch_control_service(0);
        switch_control_service(1000);
        assert(writes == 1 && saved[0] == 2 && saved[2] == 4);
        return 0;
    }
    record_exists = TRUE;
    saved[0] = 1;
    saved[1] = SWITCH_STARTUP_TOGGLE;
    saved[2] = 1;
    if (strcmp(argv[1], "on") == 0) {
        saved[1] = SWITCH_STARTUP_ON;
        saved[2] = 0;
    } else if (strcmp(argv[1], "previous") == 0) {
        saved[1] = SWITCH_STARTUP_PREVIOUS;
    } else if (strcmp(argv[1], "restart") == 0) {
        reset_reason = TUYA_RESET_REASON_SOFTWARE;
    } else if (strcmp(argv[1], "invalid-record") == 0) {
        saved[0] = 99;
    } else if (!strcmp(argv[1], "restore")) {
        saved[0] = 2;
        saved[1] = SWITCH_STARTUP_PREVIOUS;
        saved[2] = 5;
    }
    switch_control_start();
    assert(switch_led_state(FALSE) == (!strcmp(argv[1], "restore")));
    assert(requested == (strcmp(argv[1], "toggle") != 0 && strcmp(argv[1], "invalid-record") != 0));
    return 0;
}
