#include "lamp.h"
#include "tal_log.h"
#include "tal_reset_factory.h"
#include "lamp_debug.h"
#include "app_config.h"
#if defined(LAMP_DEBUG) && LAMP_DEBUG
#include "tal_uart.h"
#include "tal_system.h"
#include "tlPrintf.h"

/** @brief Расшифровка tal_system_get_reset_reason по tuya_cloud_types.h.
 * @param reason Причина reset от SDK. @return Статическое имя; без побочных эффектов.
 * Вызывается единожды из первого этапа загрузки.
 */
static CONST CHAR_T *reset_name(TUYA_RESET_REASON_E reason)
{
    switch (reason) {
#define RESET(name) case TUYA_RESET_REASON_##name: return #name
    RESET(POWERON); RESET(HW_WDOG); RESET(FAULT); RESET(SW_WDOG);
    RESET(SOFTWARE); RESET(DEEPSLEEP); RESET(EXTERNAL); RESET(UNKNOWN);
    RESET(BOOTLOADER); RESET(CRASH); RESET(FLASH); RESET(FATAL);
    RESET(BROWNOUT); RESET(UNSUPPORT);
#undef RESET
    default: return "UNRECOGNIZED";
    }
}

/** @brief Отправляет готовую строку TAL через программный UART Telink на PC4.
 * @param str: строка с завершающим нулём, принадлежит TAL.
 * @return Нет.
 * @note Синхронный вывод в Debug, не из ISR; вызывается менеджером TAL. Формат фиксирован, строка не трактуется как формат.
 */
static VOID_T lamp_log_output(CONST CHAR_T *str)
{
    Tl_printf("%s", str);
}

/** @brief Открывает UART SDK 115200 8N1, совместимый с производственным тестом.
 * @param Нет.
 * @return Код tal_uart_init.
 * @note Выделяет RX-буфер SDK. PC4 программного TX задаётся отдельно app_print_get_cfg. Вызывается first/last только Debug.
 */
static OPERATE_RET lamp_debug_uart_init(VOID_T)
{
    TAL_UART_CFG_T cfg = {
        .rx_buffer_size = 128,
        .base_cfg = {
            .baudrate = 115200,
            .parity = TUYA_UART_PARITY_TYPE_NONE,
            .databits = TUYA_UART_DATA_LEN_8BIT,
            .stopbits = TUYA_UART_STOP_LEN_1BIT,
            .flowctrl = TUYA_UART_FLOWCTRL_NONE,
        },
    };
    return tal_uart_init(TUYA_UART_NUM_0, &cfg);
}
#endif

/** @brief Выполняет раннее безопасное состояние GPIO и Debug-журнал.
 * @param Нет.
 * @return OPRT_OK либо код ранней ошибки GPIO/UART/логгера.
 * @note Первый пользовательский hook SDK; Zigbee API здесь не вызываются. Пишет BOOT до последующих стадий.
 */
OPERATE_RET tuya_init_first(VOID_T)
{
    OPERATE_RET result = lamp_early_init();
#if defined(LAMP_DEBUG) && LAMP_DEBUG
    OPERATE_RET uart_ret = lamp_debug_uart_init();
    OPERATE_RET log_ret = tal_log_create_manage_and_init(TAL_LOG_LEVEL_INFO, 192, lamp_log_output);
    if (log_ret != OPRT_OK) {
        Tl_printf("ERROR tal_log_create_manage_and_init ret=%d\r\n", (int)log_ret);
        return log_ret;
    }
    LAMP_LOG("BOOT %s version=%s module=%s", LAMP_MODEL, LAMP_FW_VERSION, MODULE_NAME);
    LAMP_LOG("BOOT reset=%u(%s) CW=PC2 WW=PC3 UART=PC4 115200 8N1",
             tal_system_get_reset_reason(NULL), reset_name(tal_system_get_reset_reason(NULL)));
    LAMP_RESULT("tal_uart_init(first)", uart_ret);
    LAMP_RESULT("tal_log_create_manage_and_init", log_ret);
    LAMP_RESULT("lamp_early_init", result);
    if (result == OPRT_OK) result = uart_ret;
    LAMP_RESULT("tuya_init_first", result);
#endif
    return result;
}
/** @brief Регистрирует прикладное Zigbee-устройство на стадии конфигурации SDK.
 * @param Нет.
 * @return Код lamp_register.
 * @note Меняет конфигурацию endpoint/Router/commissioning. Вызывается из tkl_init_first; первый Join здесь не запускается.
 */
OPERATE_RET tuya_init_second(VOID_T)
{
    OPERATE_RET ret;
    LAMP_LOG("BOOT tuya_init_second begin");
    ret = lamp_register();
    LAMP_RESULT("tuya_init_second", ret);
    return ret;
}
/** @brief Отмечает стадию перед производственным тестом SDK.
 * @param Нет.
 * @return OPRT_OK.
 * @note Только Debug-сообщение. Вызывается SDK после подготовки групп/сцен, до выхода из manufacturing test.
 */
OPERATE_RET tuya_init_third(VOID_T)
{
    LAMP_RESULT("tuya_init_third", OPRT_OK);
    return OPRT_OK;
}
/** @brief Запускает лампу после выхода из производственного теста.
 * @param Нет.
 * @return Код ошибки UART/lamp_start либо OPRT_OK.
 * @note Переоткрывает Debug UART после теста SDK, восстанавливает свет/таймер. Вызывается __mf_test_exit_cb.
 */
OPERATE_RET tuya_init_last(VOID_T)
{
    OPERATE_RET result;
    LAMP_LOG("BOOT tuya_init_last begin (manufacturing test finished)");
#if defined(LAMP_DEBUG) && LAMP_DEBUG
    result = tal_uart_deinit(TUYA_UART_NUM_0);
    LAMP_RESULT("tal_uart_deinit(last)", result);
    /* Производственный тест SDK мог изменить UART. Как в demo, переоткрываем. */
    result = lamp_debug_uart_init();
    LAMP_RESULT("tal_uart_init(last)", result);
    if (result != OPRT_OK) return result;
#endif
    result = lamp_start();
    LAMP_RESULT("lamp_start", result);
    LAMP_RESULT("tuya_init_last", result);
    return result;
}
/** @brief Пользовательский hook кооперативного цикла SDK.
 * @param Нет.
 * @return OPRT_OK.
 * @note Только Debug heartbeat раз в 60 с. Таймеры уже обслуживает tkl_main_loop; повторно их не вызывает.
 */
OPERATE_RET tuya_main_loop(VOID_T)
{
#if defined(LAMP_DEBUG) && LAMP_DEBUG
    static BOOL_T entered;
    if (!entered) { entered = TRUE; LAMP_LOG("BOOT tuya_main_loop entered"); }
    lamp_debug_heartbeat();
#endif
    return OPRT_OK;
}
/** @brief Наблюдает общие ZCL-команды, сохраняя обработку атрибутов в SDK.
 * @param msg: полученное сообщение, допускается NULL.
 * @return SUCCESS для наблюдения, INVALID_VALUE для NULL; observer_ret не результат выполнения внутренней операции SDK.
 * @note Только UART в Debug. Вызывает TAL при Read/Write Attributes и других general-командах; ответ формирует стек.
 */
TAL_MSG_RET_E tal_zcl_general_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    /* Read/Write Attributes, Bind and Configure Reporting remain SDK services. */
    if (!msg) return ZCL_MSG_RET_INVALID_VALUE;
    LAMP_LOG("ZCL general ep=%u cluster=%04x cmd=%02x len=%u observer_ret=0", msg->dst_ep, msg->cluster, msg->command, msg->length);
    return ZCL_MSG_RET_SUCCESS;
}
/** @brief Передаёт команды кластеров лампе и пишет метаданные/результат.
 * @param msg: сообщение SDK или NULL.
 * @return Результат lamp_command для Default Response.
 * @note Меняет лампу через lamp_command, журналирует один раз на команду; вызывается TAL.
 */
TAL_MSG_RET_E tal_zcl_specific_msg_recv_callback(TAL_ZCL_MSG_T *msg)
{
    TAL_MSG_RET_E ret = lamp_command(msg);
    if (msg) {
        LAMP_LOG("ZCL specific ep=%u cluster=%04x cmd=%02x len=%u ret=%02x",
                    (unsigned)msg->dst_ep, (unsigned)msg->cluster,
                    (unsigned)msg->command, (unsigned)msg->length, (unsigned)ret);
    }
    if (ret == ZCL_MSG_RET_SUCCESS) lamp_debug_state();
    return ret;
}
/** @brief Проверяет стандартные startup-атрибуты до изменения RAM SDK.
 * @param ep_id Endpoint; cluster_id кластер; attr_rec запись SDK, может быть NULL.
 * @return SUCCESS либо INVALID_VALUE для неверного типа/длины/значения startup.
 * @note Вызывается TAL из pre-write; не пишет Flash и не меняет свет.
 * Другие атрибуты остаются под контролем встроенного обработчика SDK.
 */
TAL_WRITE_RET_E tal_zg_pre_write_attribute_callback(UINT8_T ep_id, UINT16_T cluster_id, TAL_ATTR_REC_T *attr_rec)
{
    TAL_WRITE_RET_E ret = lamp_startup_validate(ep_id, cluster_id, attr_rec);
    if (attr_rec) LAMP_LOG("ZCL pre_write ep=%u cluster=%04x attr=%04x len=%u ret=%02x",
                          ep_id, cluster_id, attr_rec->attr_id, attr_rec->data_len, ret);
    return ret;
}
/** @brief Сохраняет принятые startup-настройки после записи атрибута SDK.
 * @param ep_id Endpoint; cluster_id кластер; attr_rec принятая запись SDK.
 * @return Результат защитной проверки; post-результат SDK не использует в ответе.
 * @note TAL вызывает после memcpy атрибута. Изменение сохраняется отдельным KV;
 * при ошибке Flash запоминается запрос повтора (не чаще 5 с), журналирует ошибку.
 */
TAL_WRITE_RET_E tal_zg_post_write_attribute_callback(UINT8_T ep_id, UINT16_T cluster_id, TAL_ATTR_REC_T *attr_rec)
{
    return lamp_startup_written(ep_id, cluster_id, attr_rec);
}
/** @brief Передаёт сетевое событие SDK машине лампы.
 * @param status: новое событие TAL.
 * @return Нет.
 * @note Меняет только состояние приложения/индикацию через lamp_network_status; SDK вызывает после обновления своего статуса.
 */
VOID_T tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_STATUS_E status)
{
    lamp_network_status(status);
}
/** @brief Сохраняет пользовательский свет при штатной очистке сетевых ресурсов SDK.
 * @param type: factory only либо factory and leave.
 * @return Нет.
 * @note Вызывает SDK при очистке; инвалидирует RAM-кэш атрибутов. KV пользователя и Zigbee NVRAM напрямую не стирает.
 */
VOID_T tal_zg_reset_factory_default_callback(TAL_RESET_TYPE_T type)
{
    /* Reset the Zigbee network, retaining the separate user light settings. */
    (void)type;
    LAMP_LOG("NETWORK factory_reset type=%u; user light KV retained", type);
    lamp_attributes_invalidate();
}

#ifdef MCU_CORE_8258
/** @brief Настраивает программный TX Telink на PC4 только для Debug.
 * @param print_type/disable_irq/gpio: ненулевые выходные указатели SDK.
 * @return TRUE включает вывод в Debug; FALSE отключает в Release.
 * @note Пишет конфигурацию SDK; вызывается подсистемой Telink printf. IRQ-маска нужна точности UART, поэтому сообщения ограничены по частоте.
 */
BOOL_T app_print_get_cfg(UINT8_T *print_type, UINT8_T *disable_irq, GPIO_PORT_PIN_T *gpio)
{
    gpio->port = PORT_C;
    gpio->pin = PIN_4;
    *print_type = 0;
    *disable_irq = 0;
#if defined(LAMP_DEBUG) && LAMP_DEBUG
    *disable_irq = 1;
    return TRUE; /* Программный UART: IRQ закрываются для точности отдельного байта. */
#else
    return FALSE;
#endif
}
#endif
