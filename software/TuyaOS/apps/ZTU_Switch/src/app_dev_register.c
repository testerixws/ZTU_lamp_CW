#include "app_config.h"
#include "tal_endpoint_register.h"
#include "tal_network_mgr.h"
#include "tal_reporting.h"
#include "tal_zcl_identify.h"
#include "version_generated.h"
#include "switch_debug.h"

#define BASIC_ATTR(id, type, size, mask, value) \
    {id, type, size, mask, 0, (VOID_T *)(UINT32_T)(value)}

static UINT8_T sw_build_id[] = SWITCH_SW_BUILD_ID;
/* Explicit Basic replaces the Router TAL defaults. Keep the vendor
 * attributes used by the SDK alongside the switch's own build ID. */
static TAL_ATTR_T basic[] = {
    BASIC_ATTR(0x0000, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 3),
    BASIC_ATTR(0x0001, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, SWITCH_BASIC_VERSION),
    BASIC_ATTR(0x0002, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 1),
    BASIC_ATTR(0x0003, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 2),
    BASIC_ATTR(0x0004, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, 0x20, 0),
    BASIC_ATTR(0x0005, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(0x0006, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 17, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(0x0007, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 1),
    {0x4000, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, sizeof(sw_build_id), ATTR_MASK_READABLE, 0, sw_build_id},
    BASIC_ATTR(0xFFC0, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, 0x20, 0),
    BASIC_ATTR(0xFFCF, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 180),
    BASIC_ATTR(0xFFDE, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_WRITABLE, 13),
    BASIC_ATTR(0xFFFD, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 2),
    BASIC_ATTR(0xFFFE, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(0xFFE0, ATTR_ARRAY_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(0xFFE1, ATTR_ARRAY_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(0xFFE2, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 64),
    BASIC_ATTR(0xFFE3, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
};

static TAL_ATTR_T identify[] = {
    BASIC_ATTR(0x0000, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE | ATTR_MASK_WRITABLE, 0),
    BASIC_ATTR(0xFFFD, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 1),
};

static TAL_ATTR_T on_off[] = {
    BASIC_ATTR(SWITCH_ATTR_MODE, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE | ATTR_MASK_WRITABLE, 0),
    BASIC_ATTR(SWITCH_ATTR_ON_OFF, ATTR_BOOLEAN_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 0),
    BASIC_ATTR(SWITCH_ATTR_BACKLIGHT, ATTR_ENUM8_ATTRIBUTE_TYPE, 1,
               ATTR_MASK_READABLE | ATTR_MASK_WRITABLE, BACKLIGHT_NORMAL),
    BASIC_ATTR(SWITCH_ATTR_STARTUP_ON_OFF, ATTR_ENUM8_ATTRIBUTE_TYPE, 1,
               ATTR_MASK_READABLE | ATTR_MASK_WRITABLE, SWITCH_STARTUP_OFF),
    BASIC_ATTR(0xFFFD, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 2),
};

static TAL_CLUSTER_T clusters[] = {
    {CLUSTER_BASIC_CLUSTER_ID, basic, sizeof(basic) / sizeof(basic[0])},
    {CLUSTER_IDENTIFY_CLUSTER_ID, identify, sizeof(identify) / sizeof(identify[0])},
    {CLUSTER_ON_OFF_CLUSTER_ID, on_off, sizeof(on_off) / sizeof(on_off[0])},
};

/* Isolate lamp bindings from the coordinator's EP1 reporting binding. */
static TAL_CLUSTER_T clients[] = {{CLUSTER_ON_OFF_CLUSTER_ID, NULL, 0}};
static TAL_ENDPOINT_T endpoints[] = {{
    .ep_id = SWITCH_ENDPOINT,
    .profile = ZHA_PROFILE_ID,
    .dev_id = ZG_DEVICE_ID_ON_OFF_LIGHT_SWITCH,
    .server_cluster_sums = sizeof(clusters) / sizeof(clusters[0]),
    .server_cluster_list = clusters,
}, {
    .ep_id = SWITCH_CLIENT_EP,
    .profile = ZHA_PROFILE_ID,
    .dev_id = ZG_DEVICE_ID_ON_OFF_LIGHT_SWITCH,
    .client_cluster_sums = 1,
    .client_cluster_list = clients,
}};

static TAL_REPORT_TABLE_T report = {
    .direction = TAL_REPORT_DIRECTION_REPORTED,
    .ep_id = SWITCH_ENDPOINT,
    .cluster_id = CLUSTER_ON_OFF_CLUSTER_ID,
    .attr_id = SWITCH_ATTR_ON_OFF,
    .mask = ZG_CLUSTER_MASK_SERVER,
    .data.reported = {1, 300, 1},
};

OPERATE_RET tuya_init_second(VOID_T)
{
    TAL_ZG_NODE_CFG_T node = {
        .node_type = ZG_ROUTER,
        .tx_power = 10,
        .scan_duration = ZG_SCAN_DURATION_3,
        .scan_interval = 200,
    };
    TAL_ZG_JOIN_CFG_T join = {
        .auto_join_power_on_flag = FALSE,
        .auto_join_remote_leave_flag = FALSE,
        .join_timeout = SWITCH_JOIN_TIMEOUT_MS,
    };
    OPERATE_RET ret;
    SWITCH_LOG("BOOT second\r\n");
    ret = tal_zg_endpoint_register(endpoints, sizeof(endpoints) / sizeof(endpoints[0]));
    SWITCH_LOG("BOOT tal_zg_endpoint_register=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_node_config(&node);
    SWITCH_LOG("BOOT tal_zg_node_config=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_join_config(&join);
    SWITCH_LOG("BOOT tal_zg_join_config=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_reporting_init(&report, 1);
    SWITCH_LOG("BOOT tal_zg_reporting_init=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_identify_init();
    SWITCH_LOG("BOOT tal_zg_identify_init=%d\r\n", (int)ret);
    return ret;
}
