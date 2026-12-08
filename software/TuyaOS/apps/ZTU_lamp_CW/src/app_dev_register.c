#include "lamp.h"
#include "tal_endpoint_register.h"
#include "tal_reporting.h"
#include "tal_zcl_identify.h"
#include "lamp_debug.h"
#include "app_config.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
/* Как в demo SDK, скалярный default закодирован ЗНАЧЕНИЕМ указателя, а не
 * адресом переменной. Таблицы полные: Basic не сливается с шаблоном SDK.
 * Все таблицы статические: SDK может хранить их адреса весь срок работы. */
#define ATTR(id, type, size, mask, value) \
    {id, type, size, mask, 0, (VOID_T *)(UINT32_T)(value)}
#define REV ATTR(0xFFFD, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 1)
/* На 8258 READ=0x01 и WRITE=0x02 независимы. WRITE сам по себе не даёт чтение. */
#define RW (ATTR_MASK_READABLE | ATTR_MASK_WRITABLE)

/* Точное ZCL-представление: длина, затем ASCII без завершающего NUL.
 * Сгенерировано из того же Version, что UART, Basic appVersion и OTA JSON. */
STATIC UINT8_T sw_build_id[] = LAMP_SW_BUILD_ID_ZCL;
/* Сохранён штатный шаблон Basic установленного Router TAL (17 атрибутов).
 * Явный cluster 0000 подавляет автоматическое добавление Basic в TAL:
 * регистрируется ровно один экземпляр. Частные FFC0/FFxx необходимы SDK.
 * ApplicationVersion обновляет tal_inner_firmware_info_write; Stack/HW и
 * DateCode сохраняют штатные значения. У SWBuildID нет TOKEN — записи NV нет. */
STATIC TAL_ATTR_T basic[] = {
    ATTR(0x0000, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 3),
    ATTR(0x0001, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, FW_VERSION_HEX),
    ATTR(0x0002, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 1),
    ATTR(0x0003, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 2),
    ATTR(0x0004, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, 0x20, 0),
    ATTR(0x0005, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, ATTR_MASK_READABLE, 0),
    ATTR(0x0006, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 17, ATTR_MASK_READABLE, 0),
    ATTR(0x0007, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 1),
    {0x4000, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, sizeof(sw_build_id), ATTR_MASK_READABLE, 0, sw_build_id},
    ATTR(0xFFC0, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 33, 0x20, 0),
    ATTR(0xFFCF, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 180),
    ATTR(0xFFDE, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_WRITABLE, 13),
    ATTR(0xFFFD, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 2),
    ATTR(0xFFFE, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 0),
    ATTR(0xFFE0, ATTR_ARRAY_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
    ATTR(0xFFE1, ATTR_ARRAY_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
    ATTR(0xFFE2, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 64),
    ATTR(0xFFE3, ATTR_CHAR_STRING_ATTRIBUTE_TYPE, 41, ATTR_MASK_READABLE, 0),
};

STATIC TAL_ATTR_T identify[] = {
    ATTR(0x0000, ATTR_INT16U_ATTRIBUTE_TYPE, 2, RW, 0), REV
};
/* OnOff/CurrentLevel/CCT доступны по Read Attributes; управление идёт командами,
 * поэтому прямой Write для этих рабочих значений намеренно запрещён.
 * TOKEN/TOKEN_FAST не заданы: локальные обновления атрибутов не пишут Flash. */
STATIC TAL_ATTR_T onoff[] = {
    ATTR(0x0000, ATTR_BOOLEAN_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 1),
    /* Без TOKEN: единственный владелец сохранения — KV=3 приложения. */
    ATTR(LAMP_ATTR_STARTUP_ONOFF, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, RW, LAMP_STARTUP_PREVIOUS_ONOFF), REV
};
STATIC TAL_ATTR_T level[] = {
    ATTR(0x0000, ATTR_INT8U_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, LAMP_LEVEL_DEFAULT),
    ATTR(0x0001, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 0),
    ATTR(0x000F, ATTR_BITMAP8_ATTRIBUTE_TYPE, 1, RW, 0), REV
};
STATIC TAL_ATTR_T color[] = {
    ATTR(0x0002, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 0),
    ATTR(0x0007, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, LAMP_CCT_DEFAULT),
    ATTR(0x0008, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 2),
    ATTR(0x000F, ATTR_BITMAP8_ATTRIBUTE_TYPE, 1, RW, 0),
    ATTR(0x4001, ATTR_ENUM8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 2),
    ATTR(0x400A, ATTR_BITMAP16_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, 0x0010),
    ATTR(0x400B, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, LAMP_CCT_MIN),
    ATTR(0x400C, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, LAMP_CCT_MAX),
    ATTR(0x400D, ATTR_INT16U_ATTRIBUTE_TYPE, 2, ATTR_MASK_READABLE, LAMP_CCT_MIN),
    ATTR(LAMP_ATTR_STARTUP_CCT, ATTR_INT16U_ATTRIBUTE_TYPE, 2, RW, LAMP_STARTUP_PREVIOUS_CCT), REV
};
STATIC TAL_ATTR_T groups[] = {
    ATTR(0x0000, ATTR_BITMAP8_ATTRIBUTE_TYPE, 1, ATTR_MASK_READABLE, 0), REV
};
STATIC TAL_CLUSTER_T clusters[] = {
    {CLUSTER_BASIC_CLUSTER_ID, basic, COUNT(basic)},
    {CLUSTER_IDENTIFY_CLUSTER_ID, identify, COUNT(identify)},
    {CLUSTER_GROUPS_CLUSTER_ID, groups, COUNT(groups)},
    {CLUSTER_ON_OFF_CLUSTER_ID, onoff, COUNT(onoff)},
    {CLUSTER_LEVEL_CONTROL_CLUSTER_ID, level, COUNT(level)},
    {CLUSTER_COLOR_CONTROL_CLUSTER_ID, color, COUNT(color)},
};
/* Один HA endpoint; Basic задан здесь однократно, OTA по-прежнему добавляет SDK. */
STATIC TAL_ENDPOINT_T endpoints[] = {
    {LAMP_ENDPOINT, ZHA_PROFILE_ID, ZG_DEVICE_ID_COLOR_TEMPERATURE_LIGHT,
     COUNT(clusters), clusters, 0, NULL}
};
STATIC TAL_REPORT_TABLE_T reports[] = {
    {.direction = TAL_REPORT_DIRECTION_REPORTED, .ep_id = LAMP_ENDPOINT,
     .cluster_id = CLUSTER_ON_OFF_CLUSTER_ID, .attr_id = 0x0000,
     .mask = ZG_CLUSTER_MASK_SERVER, .manuf_code = 0,
     .data.reported = {1, 300, 1}},
    {.direction = TAL_REPORT_DIRECTION_REPORTED, .ep_id = LAMP_ENDPOINT,
     .cluster_id = CLUSTER_LEVEL_CONTROL_CLUSTER_ID, .attr_id = 0x0000,
     .mask = ZG_CLUSTER_MASK_SERVER, .manuf_code = 0,
     .data.reported = {1, 300, 1}},
    {.direction = TAL_REPORT_DIRECTION_REPORTED, .ep_id = LAMP_ENDPOINT,
     .cluster_id = CLUSTER_COLOR_CONTROL_CLUSTER_ID, .attr_id = 0x0007,
     .mask = ZG_CLUSTER_MASK_SERVER, .manuf_code = 0,
     .data.reported = {1, 300, 1}},
};

/** @brief Однократно регистрирует endpoint, Router, commissioning и reporting.
 * @param Нет.
 * @return OPRT_OK либо первый код ошибки SDK.
 * @note Таблицы статические, живут весь сеанс. Вызывает tuya_init_second до запуска commissioning; порядок соответствует demo SDK.
 */
OPERATE_RET lamp_register(VOID_T)
{
    OPERATE_RET ret;
    UINT8_T i;
    TAL_ZG_NODE_CFG_T node = {
        .node_type = ZG_ROUTER, .tx_power = 10,
        .scan_duration = ZG_SCAN_DURATION_3, .scan_interval = 200,
    };
    TAL_ZG_JOIN_CFG_T join = {
        /* Автоматика SDK выключена: приложение начинает ОДНУ попытку только
         * после POWER_ON_LEAVE. POWER_ON_ONLINE и LOST не стирают сеть. */
        .auto_join_power_on_flag = FALSE,
        .auto_join_remote_leave_flag = FALSE,
        .join_timeout = LAMP_JOIN_TIMEOUT_MS,
    };
    LAMP_LOG("ZIGBEE INIT Router tx_dbm=%d scan_duration=%u interval_ms=%u", node.tx_power, node.scan_duration, node.scan_interval);
    LAMP_LOG("ZIGBEE endpoint=%u profile=%04x device=%04x", LAMP_ENDPOINT, ZHA_PROFILE_ID, ZG_DEVICE_ID_COLOR_TEMPERATURE_LIGHT);
    for (i = 0; i < COUNT(clusters); i++) {
        LAMP_LOG("ZIGBEE server_cluster=%04x attributes=%u", clusters[i].cluster_id, clusters[i].attr_sums);
    }
    ret = tal_zg_endpoint_register(endpoints, COUNT(endpoints));
    LAMP_RESULT("tal_zg_endpoint_register", ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_node_config(&node);
    LAMP_RESULT("tal_zg_node_config", ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_join_config(&join);
    LAMP_LOG("ZIGBEE commissioning auto_power=%u auto_remote_leave=%u timeout_ms=%u", join.auto_join_power_on_flag, join.auto_join_remote_leave_flag, join.join_timeout);
    LAMP_RESULT("tal_zg_join_config", ret);
    if (ret != OPRT_OK) return ret;
    ret = tal_zg_reporting_init(reports, COUNT(reports));
    LAMP_RESULT("tal_zg_reporting_init", ret);
    if (ret != OPRT_OK) return ret;
    tal_zg_nwk_join_by_installcode_only_enable(FALSE);
    LAMP_LOG("SDK tal_zg_nwk_join_by_installcode_only_enable=FALSE (void)");
    ret = tal_zg_identify_init();
    LAMP_RESULT("tal_zg_identify_init", ret);
    return ret;
}
