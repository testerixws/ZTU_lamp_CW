#include "lamp.h"
#include "tal_attribute_rw.h"
#include "tal_nv_flash.h"
#include "tal_sw_timer.h"
#include "tal_system.h"
#include "tal_log.h"
#include "tal_network_recovery.h"
#include "tal_binding_table.h"
#include "tal_zcl_group.h"
#include "tal_reporting.h"
#include "tkl_zcl_scene.h"
#include "tkl_gpio.h"
#include "tkl_pwm.h"
#include "lamp_debug.h"
#include <string.h>

#define KV_POWER_COUNT 0
#define KV_LIGHT_STATE 2
#define STATE_FORMAT 1
#define KV_STARTUP_CONFIG 3
#define STARTUP_FORMAT 1

/** Отдельный KV=3, формат 1, ровно 4 байта: версия, enum8 StartUpOnOff,
 * uint16 CCT в mired либо FFFF. KV=2 и его 6 байт не изменяются.
 * CRC/целостность физической записи обеспечивает TAL KV; поля проверяем сами. */
typedef struct {
    UINT8_T format;
    UINT8_T onoff;
    UINT16_T cct;
} STARTUP_CONFIG_T;
STATIC STARTUP_CONFIG_T startup = {STARTUP_FORMAT, LAMP_STARTUP_PREVIOUS_ONOFF, LAMP_STARTUP_PREVIOUS_CCT};
STATIC BOOL_T startup_dirty; /* RAM до reset: Flash не приняла последнее изменение конфигурации. */
STATIC UINT32_T startup_retry_at; /* Мс последней неудачной записи, modulo 2^32. */
STATIC BOOL_T factory_commissioning; /* Recovery запрещён на время намеренного factory Join. */

/** Логические поля KV=2, формат 1: 6 полезных байт, CCT в mired.
 * ABI TC32 округляет sizeof этой структуры до 8 (в 1.0.1 записывался padding).
 * Поэтому сохранять через sizeof нельзя: wire-формат сериализуется явно ниже.
 * Для OTA с 1.0.1 читаются обе длины и сохраняется исходная длина/хвост записи. */
typedef struct {
    UINT8_T format;
    UINT8_T on;
    UINT8_T last_level;
    UINT8_T reserved;
    UINT16_T cct;
} LIGHT_STATE_T;
/* Защита бинарной совместимости от случайного изменения выравнивания/полей. */
typedef char startup_config_size_must_be_4[(sizeof(STARTUP_CONFIG_T) == 4) ? 1 : -1];
STATIC UINT8_T state_kv_length = 6; /* Длина записи key=2: 6 либо унаследованные 8 байт. */
STATIC UINT8_T state_kv_padding[2]; /* Исходный хвост TC32 1.0.1, сохраняется побайтно. */
/** Линейный переход: from/target в Level либо mired; started/duration в мс.
 * Обслуживается только кооперативным таймером SDK; ISR структуру не меняет. */
typedef struct {
    BOOL_T active;
    UINT16_T from, target;
    UINT32_T started, duration;
    BOOL_T with_onoff;
} TRANSITION_T;

/* Все STATIC ниже принадлежат приложению, живут до reset и меняются в цикле SDK. */
STATIC LIGHT_STATE_T state = {STATE_FORMAT, 1, LAMP_LEVEL_DEFAULT, 0, LAMP_CCT_DEFAULT};
/* Текущий Level 0..254; last_level в state хранит ненулевой уровень для включения. */
STATIC UINT8_T level = LAMP_LEVEL_DEFAULT;
/* Независимые плавные переходы яркости и температуры. */
STATIC TRANSITION_T level_transition, cct_transition;
/* Дескриптор единственного циклического таймера 50 мс, выдаваемый TAL. */
STATIC TIMER_ID tick_timer;
/* started: успешный старт таймера; pwm_ready: оба канала готовы;
 * dirty: отложить KV; pairing: индикация по JOIN_START; reset_pending: пятый POWERON. */
STATIC BOOL_T started, pwm_ready, dirty, pairing, reset_pending;
/* Окно последовательности питания и запрос обнуления KV по его завершении. */
STATIC BOOL_T count_window, clear_count_pending;
/* Метки времени SDK в мс modulo 2^32; сравниваются только unsigned-разностью. */
STATIC UINT32_T count_started, changed_at;
/* 0 означает GPIO low, ненулевое значение — последний успешный duty. */
STATIC UINT16_T last_cold, last_warm;
/* Однократное решение по начальному событию SDK. Не является копией NVRAM. */
STATIC BOOL_T boot_network_seen, initial_join_pending;
STATIC TAL_ZG_NWK_STATUS_E network_status = TAL_ZG_NWK_IDLE;
/* Кэш успешно записанных атрибутов, RAM до reset; 0xFFFF = ещё не опубликован. */
STATIC UINT16_T published[7] = {0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF,0xFFFF};
STATIC UINT32_T count_retry_at; /* Мс последней попытки очистки счётчика KV. */
STATIC BOOL_T republish_pending; /* Переиздать ZCL после factory callback SDK. */

#if defined(LAMP_DEBUG) && LAMP_DEBUG
/** @brief Снимок состояния для старта/команды/конца перехода, без записи Flash.
 * Параметров и результата нет; вызывается приложением из цикла SDK.
 */
VOID_T lamp_debug_state(VOID_T)
{
    LAMP_LOG("LAMP on=%u level=%u last=%u cct=%u level_fade=%u cct_fade=%u",
             state.on, level, state.last_level, state.cct, level_transition.active, cct_transition.active);
}
/** @brief Heartbeat из tuya_main_loop, один раз в 60 с, без отдельного таймера.
 * Параметров/результата нет. Изменяет только RAM-счётчики диагностики.
 * Uptime в секундах аккумулируется через разность часов: wrap 32-bit мс безопасен.
 */
VOID_T lamp_debug_heartbeat(VOID_T)
{
    static UINT32_T last, uptime_s, remainder;
    UINT32_T now = tal_system_get_millisecond();
    UINT32_T elapsed = now - last;
    if (elapsed < 60000UL) return;
    last = now;
    uptime_s += elapsed / 1000;
    remainder += elapsed % 1000;
    uptime_s += remainder / 1000;
    remainder %= 1000;
    LAMP_LOG("HEARTBEAT uptime_s=%u nwk=%u(%s) search=%u on=%u level=%u cct=%u",
             uptime_s, network_status, lamp_network_name(network_status), pairing, state.on, level, state.cct);
}
#endif

extern OPERATE_RET tkl_pwm_mapping_to_gpio(UINT32_T ch_id, UINT32_T gpio_id);
extern OPERATE_RET tkl_pwm_idle_level_set(UINT32_T ch_id, UINT8_T idle_level);

/** @brief Читает невыравненное поле ZCL little endian без приведения указателя.
 * @param p: два проверенных байта payload.
 * @return 16-битное число.
 * @note Без побочных эффектов; парсеры Level/CCT после проверки длины.
 */
STATIC UINT16_T read_le16(CONST UINT8_T *p)
{
    return (UINT16_T)p[0] | ((UINT16_T)p[1] << 8);
}
/** @brief Читает прежние поля key=2 без зависимости от ABI процессора.
 * @param saved Приёмник логического состояния; заполняется только при успехе.
 * @return Статус TAL KV; при LEN_ERR шестибайтового чтения пробует старые 8 байт.
 * @note Вызывает lamp_start. Меняет RAM-длину/хвост для дальнейших записей,
 * Flash не пишет. Порядок полей и версия 1 не меняются, padding не трактуется.
 */
STATIC TAL_KV_STATUS_T light_state_load(LIGHT_STATE_T *saved)
{
    UINT8_T bytes[8] = {0};
    TAL_KV_STATUS_T ret = tal_kv_flash_read(KV_LIGHT_STATE, 6, bytes);
    state_kv_length = 6;
    state_kv_padding[0] = state_kv_padding[1] = 0;
    if (ret == TAL_KV_LEN_ERR) {
        ret = tal_kv_flash_read(KV_LIGHT_STATE, 8, bytes);
        if (ret == TAL_KV_SUCC) {
            state_kv_length = 8;
            state_kv_padding[0] = bytes[6]; state_kv_padding[1] = bytes[7];
        }
    }
    if (ret == TAL_KV_SUCC) {
        saved->format = bytes[0]; saved->on = bytes[1];
        saved->last_level = bytes[2]; saved->reserved = bytes[3];
        saved->cct = read_le16(bytes + 4);
    }
    LAMP_LOG("FLASH light_state storage_bytes=%u", state_kv_length);
    return ret;
}
/** @brief Сохраняет key=2 с прежними полями и прежней длиной унаследованной записи.
 * Параметров нет. @return Статус KV. Вызывается только отложенным сохранением
 * света; явный little endian исключает изменение формата при смене ABI.
 */
STATIC TAL_KV_STATUS_T light_state_save(VOID_T)
{
    UINT8_T bytes[8];
    bytes[0] = state.format; bytes[1] = state.on; bytes[2] = state.last_level;
    bytes[3] = state.reserved; bytes[4] = (UINT8_T)state.cct; bytes[5] = (UINT8_T)(state.cct >> 8);
    bytes[6] = state_kv_padding[0]; bytes[7] = state_kv_padding[1];
    return tal_kv_flash_write(KV_LIGHT_STATE, state_kv_length, bytes);
}
/** @brief Проверяет поддерживаемый режим StartUpOnOff.
 * @param value enum8: off=0, on=1, toggle=2, previous=FF.
 * @return TRUE для четырёх стандартных значений; без побочных эффектов.
 * @note Вызывается при чтении KV и до удалённой записи ZCL.
 */
STATIC BOOL_T startup_onoff_valid(UINT8_T value)
{
    return value <= 2 || value == LAMP_STARTUP_PREVIOUS_ONOFF;
}
/** @brief Проверяет CCT startup с учётом физических границ лампы.
 * @param value mired 200..400 либо FFFF (previous).
 * @return TRUE для допустимого значения. Не меняет RAM/Flash.
 * @note 0000 не является previous; прочие значения вне диапазона отклоняются.
 */
STATIC BOOL_T startup_cct_valid(UINT16_T value)
{
    return (value >= LAMP_CCT_MIN && value <= LAMP_CCT_MAX) || value == LAMP_STARTUP_PREVIOUS_CCT;
}
/** @brief Сохраняет только новую конфигурацию KV=3 при её изменении.
 * Параметров/результата нет. Вызывается post-write либо ограниченным повтором
 * из lamp_tick; при успехе снимает dirty, при ошибке ставит метку retry.
 * Пользовательское состояние KV=2, PWM и Zigbee NVRAM не меняет.
 */
STATIC VOID_T startup_save(VOID_T)
{
    TAL_KV_STATUS_T ret = tal_kv_flash_write(KV_STARTUP_CONFIG, sizeof(startup), (UINT8_T *)&startup);
    startup_dirty = ret != TAL_KV_SUCC;
    startup_retry_at = tal_system_get_millisecond();
    LAMP_LOG("FLASH startup_config save ret=%d onoff=%02x cct=%04x", ret, startup.onoff, startup.cct);
    if (startup_dirty) LAMP_ERROR("tal_kv_flash_write(startup_config)", ret);
}
/** @brief Загружает версионированный KV=3, применяет безопасные defaults previous.
 * Параметров/результата нет. Вызывается lamp_start один раз после чтения KV=2.
 * Не пишет Flash при первом запуске/обновлении 1.0.1; повреждённые поля/версия
 * не интерпретируются как новые настройки. Перезаписывает только RAM startup.
 */
STATIC VOID_T startup_load(VOID_T)
{
    STARTUP_CONFIG_T saved;
    TAL_KV_STATUS_T ret = tal_kv_flash_read(KV_STARTUP_CONFIG, sizeof(saved), (UINT8_T *)&saved);
    startup.format = STARTUP_FORMAT;
    startup.onoff = LAMP_STARTUP_PREVIOUS_ONOFF;
    startup.cct = LAMP_STARTUP_PREVIOUS_CCT;
    startup_dirty = FALSE;
    if (ret == TAL_KV_SUCC && saved.format == STARTUP_FORMAT &&
        startup_onoff_valid(saved.onoff) && startup_cct_valid(saved.cct)) startup = saved;
    LAMP_LOG("FLASH startup_config read ret=%d onoff=%02x cct=%04x", ret, startup.onoff, startup.cct);
    if (ret != TAL_KV_SUCC && ret != TAL_KV_KEY_NO_FOUND) LAMP_ERROR("tal_kv_flash_read(startup_config)", ret);
}
/** @brief Публикует сохранённые startup-значения в таблице атрибутов SDK.
 * Параметров/результата нет; вызывается стартом и после factory callback.
 * tal_zg_write_attribute — локальная запись БЕЗ callback (проверено в SDK),
 * поэтому публикация не вызывает рекурсивного KV save и не меняет режим света.
 */
STATIC VOID_T startup_publish(VOID_T)
{
    OPERATE_RET ret = tal_zg_write_attribute(LAMP_ENDPOINT, CLUSTER_ON_OFF_CLUSTER_ID,
                         LAMP_ATTR_STARTUP_ONOFF, &startup.onoff, ATTR_ENUM8_ATTRIBUTE_TYPE);
    if (ret != OPRT_OK) LAMP_ERROR("tal_zg_write_attribute(StartUpOnOff)", ret);
    ret = tal_zg_write_attribute(LAMP_ENDPOINT, CLUSTER_COLOR_CONTROL_CLUSTER_ID,
                         LAMP_ATTR_STARTUP_CCT, &startup.cct, ATTR_INT16U_ATTRIBUTE_TYPE);
    if (ret != OPRT_OK) LAMP_ERROR("tal_zg_write_attribute(StartUpCCT)", ret);
}
/** @brief Валидирует две startup-записи до изменения атрибута SDK.
 * @param ep Endpoint, cluster ID кластера, rec запись с типом/длиной/payload.
 * @return INVALID_VALUE для неверной startup-записи, SUCCESS для допустимой
 * либо чужой записи. Для NULL возвращает INVALID_VALUE. Побочных эффектов нет.
 * @note Pre-write hook вызывается до memcpy; Flash в нём не пишется, что важно
 * для проверочного прохода Write Attributes Undivided.
 */
TAL_WRITE_RET_E lamp_startup_validate(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec)
{
    if (!rec) return WRITE_RET_INVALID_VALUE;
    if (ep != LAMP_ENDPOINT) return WRITE_RET_SUCCESS;
    if (cluster == CLUSTER_ON_OFF_CLUSTER_ID && rec->attr_id == LAMP_ATTR_STARTUP_ONOFF) {
        if (rec->data_type != ATTR_ENUM8_ATTRIBUTE_TYPE || rec->data_len != 1 || !rec->attr_data ||
            !startup_onoff_valid(rec->attr_data[0])) return WRITE_RET_INVALID_VALUE;
    }
    if (cluster == CLUSTER_COLOR_CONTROL_CLUSTER_ID && rec->attr_id == LAMP_ATTR_STARTUP_CCT) {
        if (rec->data_type != ATTR_INT16U_ATTRIBUTE_TYPE || rec->data_len != 2 || !rec->attr_data ||
            !startup_cct_valid(read_le16(rec->attr_data))) return WRITE_RET_INVALID_VALUE;
    }
    return WRITE_RET_SUCCESS;
}
/** @brief Фиксирует принятую SDK startup-запись независимо от фактического света.
 * @param ep Endpoint, cluster ID, rec принятая запись; защитно проверяются снова.
 * @return SUCCESS/INVALID_VALUE. TAL post-статус стек не использует для ответа.
 * @note После изменения сохраняет KV=3 один раз. При Flash-ошибке значение
 * остаётся в RAM/ZCL, повтор через 5 с; журнал явно показывает отсутствие commit.
 * Одинаковое значение не вызывает новой записи и не трогает KV=2.
 */
TAL_WRITE_RET_E lamp_startup_written(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec)
{
    TAL_WRITE_RET_E ret = lamp_startup_validate(ep, cluster, rec);
    BOOL_T modified = FALSE;
    if (ret != WRITE_RET_SUCCESS || ep != LAMP_ENDPOINT) return ret;
    if (cluster == CLUSTER_ON_OFF_CLUSTER_ID && rec->attr_id == LAMP_ATTR_STARTUP_ONOFF) {
        modified = startup.onoff != rec->attr_data[0];
        startup.onoff = rec->attr_data[0];
    }
    if (cluster == CLUSTER_COLOR_CONTROL_CLUSTER_ID && rec->attr_id == LAMP_ATTR_STARTUP_CCT) {
        UINT16_T value = read_le16(rec->attr_data);
        modified = startup.cct != value;
        startup.cct = value;
    }
    if (modified) startup_save();
    return WRITE_RET_SUCCESS;
}
/** @brief Применяет startup только при появлении питания (POWERON/BROWNOUT).
 * Параметров/результата нет; вызывается lamp_start перед PWM/публикацией ZCL.
 * Основа previous — фактический сохранённый свет KV=2, а не enum startup.
 * При изменении света помечает его для штатной записи через 5 с; это позволяет
 * toggle менять полярность при последующих нормальных включениях.
 * Software/watchdog reset восстанавливает KV=2 без повторного toggle.
 */
STATIC VOID_T startup_apply(VOID_T)
{
    TUYA_RESET_REASON_E reason = tal_system_get_reset_reason(NULL);
    UINT8_T previous_on = state.on;
    UINT16_T previous_cct = state.cct;
    if (reason != TUYA_RESET_REASON_POWERON && reason != TUYA_RESET_REASON_BROWNOUT) return;
    if (startup.onoff <= 1) state.on = startup.onoff;
    else if (startup.onoff == 2) state.on = !previous_on;
    if (startup.cct != LAMP_STARTUP_PREVIOUS_CCT) state.cct = startup.cct;
    if (state.on != previous_on || state.cct != previous_cct) {
        dirty = TRUE;
        changed_at = tal_system_get_millisecond();
    }
    LAMP_LOG("LAMP startup mode=%02x cct_config=%04x previous_on=%u result_on=%u cct=%u",
             startup.onoff, startup.cct, previous_on, state.on, state.cct);
}
/** @brief Намеренно забывает старую сеть и запускает новый commissioning.
 * Параметров нет. @return TRUE, если очистка recovery успешна и Join принят.
 * @note Только пятое включение, из кооперативного тика. Сначала запрещается
 * recovery: TKL save проверяет этот флаг и не создаст backup заново в Join.
 * Очистка выполняется публичным TAL API, не стиранием секторов. До Join флаг
 * временно снимается для проверки отсутствия recovery, затем снова включается.
 * При ошибке очистки/занятости Join цикл повторов не создаётся; состояние
 * ошибки видно в Debug. Успешный JOIN_OK разрешит recovery уже новой сети.
 */
STATIC BOOL_T factory_join_start(VOID_T)
{
    BOOL_T cleared, available, accepted;
    tal_zg_nwk_recovery_disable(TRUE);
    cleared = tal_zg_nwk_recovery_info_clear();
    tal_zg_nwk_recovery_disable(FALSE);
    available = tal_zg_nwk_recovery_is_available();
    LAMP_LOG("FACTORY recovery_clear=%u available_after_clear=%u", cleared, available);
    if (!cleared || available) {
        LAMP_ERROR("tal_zg_nwk_recovery_info_clear", cleared);
        return FALSE;
    }
    tal_zg_nwk_recovery_disable(TRUE);
    factory_commissioning = TRUE;
    accepted = tal_zg_join_start(LAMP_JOIN_TIMEOUT_MS);
    LAMP_LOG("FACTORY tal_zg_join_start accepted=%u recovery_disabled=1", accepted);
    if (!accepted) {
        factory_commissioning = FALSE;
        tal_zg_nwk_recovery_disable(FALSE);
        return FALSE;
    }
    /* Остаточные группы/привязки не должны пережить reset даже при совпадении
     * PAN старой/новой сети. Это адресные SDK API, пользовательский KV не удаляют. */
    tal_zg_clear_all_group();
    tkl_zg_clear_all_scene();
    tal_zg_load_default_reporting_table();
    cleared = tal_zg_clear_all_binding();
    LAMP_LOG("FACTORY groups/scenes/reporting reset (void), binding_result=%u", cleared);
    return TRUE;
}
/** @brief Ограничивает целевое значение физическим диапазоном лампы.
 * @param value: знаковая цель; low/high: включительные границы.
 * @return Значение в диапазоне low..high.
 * @note Без побочных эффектов; обработчики ZCL.
 */
STATIC UINT16_T clamp(INT32_T value, UINT16_T low, UINT16_T high)
{
    if (value < low) return low;
    if (value > high) return high;
    return (UINT16_T)value;
}
/** @brief Обновляет атрибут RAM SDK только при изменении значения.
 * @param slot: индекс кэша 0..6; cluster/attr: ID ZCL; value: значение; type: тип SDK.
 * @return Нет; ошибка остаётся некэшированной для следующего обращения.
 * @note Меняет атрибут и кэш только при успехе; Flash-флаги не установлены. Вызывается публикацией/тиком.
 */
STATIC VOID_T write_attr(UINT8_T slot, UINT16_T cluster, UINT16_T attr,
                         UINT16_T value, ZG_ATTR_TYPE_E type)
{
    UINT8_T byte = (UINT8_T)value;
    VOID_T *data = type == ATTR_INT16U_ATTRIBUTE_TYPE ? (VOID_T *)&value : (VOID_T *)&byte;
    OPERATE_RET ret;
    if (published[slot] == value) return;
    ret = tal_zg_write_attribute(LAMP_ENDPOINT, cluster, attr, data, type);
    if (ret == OPRT_OK) published[slot] = value;
    else LAMP_ERROR("tal_zg_write_attribute", ret);
}
/** @brief Синхронизирует On/Off, Level, CCT и фиксированные режимы Color с ZCL.
 * @param Нет.
 * @return Нет.
 * @note Пишет только изменённые атрибуты RAM, включая механизмы reporting SDK; вызывается стартом и changed.
 */
STATIC VOID_T publish_state(VOID_T)
{
    write_attr(0, CLUSTER_ON_OFF_CLUSTER_ID, 0x0000, state.on, ATTR_BOOLEAN_ATTRIBUTE_TYPE);
    write_attr(1, CLUSTER_LEVEL_CONTROL_CLUSTER_ID, 0x0000, level, ATTR_INT8U_ATTRIBUTE_TYPE);
    write_attr(2, CLUSTER_COLOR_CONTROL_CLUSTER_ID, 0x0007, state.cct, ATTR_INT16U_ATTRIBUTE_TYPE);
    write_attr(3, CLUSTER_COLOR_CONTROL_CLUSTER_ID, 0x0008, 2, ATTR_ENUM8_ATTRIBUTE_TYPE);
    write_attr(4, CLUSTER_COLOR_CONTROL_CLUSTER_ID, 0x4001, 2, ATTR_ENUM8_ATTRIBUTE_TYPE);
}
/** @brief Инвалидирует RAM-кэш после factory callback SDK.
 * Параметров/результата нет. Запрашивает публикацию света на следующем тике;
 * внутри callback не пишет атрибуты/Flash и не меняет пользовательское состояние.
 */
VOID_T lamp_attributes_invalidate(VOID_T)
{
    memset(published, 0xFF, sizeof(published));
    republish_pending = TRUE;
}
/** @brief Помечает пользовательское состояние для отложенного сохранения.
 * @param Нет.
 * @return Нет.
 * @note Обновляет последнюю ненулевую яркость и время изменения, публикует ZCL. Команды и активные переходы.
 */
STATIC VOID_T changed(VOID_T)
{
    if (level) state.last_level = level;
    changed_at = tal_system_get_millisecond();
    dirty = TRUE;
    publish_state();
}

/** @brief Преобразует долю тока канала в duty BP5778EJ.
 * @param brightness: Level 0..254; share: доля канала в диапазоне CCT.
 * @return Duty в тысячных долях периода; 0 означает выключенный канал.
 */
STATIC UINT16_T duty(UINT8_T brightness, UINT16_T share)
{
    /* BP5778EJ filters PWM before dimming. Estimate the 0.7–2.3 V
     * dimming range at 3.3 V high as 213–697 per mille. */
    const UINT32_T full = 254UL * (LAMP_CCT_MAX - LAMP_CCT_MIN);
    UINT32_T current = (UINT32_T)brightness * share;
    return current ? (UINT16_T)(213 + (484UL * current + full - 1) / full) : 0;
}

STATIC OPERATE_RET lamp_gpio_low(TUYA_GPIO_NUM_E pin)
{
    const TUYA_GPIO_BASE_CFG_T cfg = {
        .mode = TUYA_GPIO_PUSH_PULL, .direct = TUYA_GPIO_OUTPUT, .level = TUYA_GPIO_LEVEL_LOW,
    };
    return tkl_gpio_init(pin, &cfg);
}

STATIC VOID_T pwm_channel_apply(TUYA_PWM_NUM_E channel, TUYA_GPIO_NUM_E pin,
                                UINT16_T next, UINT16_T *last)
{
    OPERATE_RET ret;
    if (next == *last) return;

    if (!next) {
        ret = lamp_gpio_low(pin);
    } else if (!*last) {
        /* tkl_pwm_duty_set alone cannot switch the pin back from GPIO. */
        const TUYA_PWM_BASE_CFG_T cfg = {
            .duty = next, .frequency = LAMP_PWM_FREQUENCY_HZ, .polarity = TUYA_PWM_POSITIVE,
        };
        ret = tkl_pwm_init(channel, &cfg);
        if (ret == OPRT_OK) ret = tkl_pwm_start(channel);
        if (ret != OPRT_OK) lamp_gpio_low(pin);
    } else {
        ret = tkl_pwm_duty_set(channel, next);
    }

    if (ret == OPRT_OK) *last = next;
    else LAMP_ERROR("pwm_channel_apply", ret);
}
/** @brief Применяет свет или временную индикацию commissioning к двум PWM.
 * @param Нет.
 * @return Нет.
 * @note Пишет только изменившиеся duty, сохраняет последний успешный результат в RAM. Старт/тик/команды/сетевые события.
 */
STATIC VOID_T pwm_apply(VOID_T)
{
    UINT16_T cold = 0, warm = 0;
    if (!pwm_ready) return;
    if (pairing) {
        /* Pairing indication does not change or persist the user state. */
        if ((tal_system_get_millisecond() / 500) & 1)
            warm = duty(25, LAMP_CCT_MAX - LAMP_CCT_MIN);
    } else if (state.on) {
        warm = duty(level, state.cct - LAMP_CCT_MIN);
        cold = duty(level, LAMP_CCT_MAX - state.cct);
    }
    pwm_channel_apply(TUYA_PWM_NUM_0, LAMP_PWM_COLD_PIN, cold, &last_cold);
    pwm_channel_apply(TUYA_PWM_NUM_1, LAMP_PWM_WARM_PIN, warm, &last_warm);
}

/** @brief Устанавливает PC2/PC3 в безопасный низкий уровень до старта PWM.
 * @param Нет.
 * @return OPRT_OK либо первый код ошибки GPIO.
 * @note Меняет GPIO; вызывается tuya_init_first до регистрации Zigbee.
 */
OPERATE_RET lamp_early_init(VOID_T)
{
    OPERATE_RET ret = lamp_gpio_low(LAMP_PWM_COLD_PIN);
    if (ret != OPRT_OK) return ret;
    return lamp_gpio_low(LAMP_PWM_WARM_PIN);
}
/** @brief Привязывает каналы 0/1 к PC2/PC3. PWM включается при ненулевом duty.
 * @param Нет.
 * @return OPRT_OK либо первый код ошибки TKL; при ошибке pwm_ready остаётся FALSE.
 * @note Настраивает периферию; вызывается один раз lamp_start после производственного теста SDK.
 */
STATIC OPERATE_RET pwm_init(VOID_T)
{
    OPERATE_RET ret;
    UINT8_T ch;
    LAMP_LOG("LAMP PWM CW=PC2 WW=PC3 frequency=%uHz duty=0..1000", LAMP_PWM_FREQUENCY_HZ);

    ret = tkl_pwm_mapping_to_gpio(0, LAMP_PWM_COLD_PIN);

    LAMP_RESULT("tkl_pwm_mapping_to_gpio(CW)", ret);    
    if (ret != OPRT_OK) 
        return ret;

    ret = tkl_pwm_mapping_to_gpio(1, LAMP_PWM_WARM_PIN);

    LAMP_RESULT("tkl_pwm_mapping_to_gpio(WW)", ret);
    if (ret != OPRT_OK) return ret;
    for (ch = 0; ch < 2; ch++) {
        ret = tkl_pwm_idle_level_set(ch, 0);
        LAMP_LOG("SDK tkl_pwm_idle_level_set ch=%u ret=%d", ch, (int)ret);
        if (ret != OPRT_OK) return ret;
    }
    pwm_ready = TRUE;
    return OPRT_OK;
}

/** @brief Учитывает включение питания в пятишаговой последовательности сброса.
 * @param Нет.
 * @return Нет; при ошибке KV сброс не разрешается.
 * @note Читает/пишет KV=0 (1 байт), при пятом включении ставит reset_pending. Вызывается lamp_start.
 */
STATIC VOID_T power_cycle_register(VOID_T)
{
    UINT8_T count = 0;
    TUYA_RESET_REASON_E reason = tal_system_get_reset_reason(NULL);
    TAL_KV_STATUS_T ret = tal_kv_flash_read(KV_POWER_COUNT, 1, &count);
    LAMP_LOG("FLASH power_count read ret=%d count=%u", (int)ret, count);

    if (ret != TAL_KV_SUCC && ret != TAL_KV_KEY_NO_FOUND) {
        LAMP_ERROR("tal_kv_flash_read(power_count)", ret); return;
    }
    /* Software, watchdog and fault restarts must not simulate wall-switch cycles. */
    if (reason != TUYA_RESET_REASON_POWERON && reason != TUYA_RESET_REASON_BROWNOUT) {
        count = 0;
    } else {
        count = count < LAMP_POWER_CYCLE_COUNT ? count + 1 : 1;
    }
    reset_pending = count >= LAMP_POWER_CYCLE_COUNT;
    LAMP_LOG("LAMP power_cycle count=%u threshold=%u reason=%u window_ms=%u",
             count, LAMP_POWER_CYCLE_COUNT, (unsigned)reason, LAMP_POWER_CYCLE_WINDOW_MS);

    if (reset_pending) count = 0;

    ret = tal_kv_flash_write(KV_POWER_COUNT, 1, &count);

    LAMP_LOG("FLASH power_count write ret=%d count=%u reset_pending=%u", (int)ret, count, reset_pending);

    if (ret != TAL_KV_SUCC) {
        LAMP_ERROR("tal_kv_flash_write(power_count)", ret);
        reset_pending = FALSE;
        return;
    }
    count_started = tal_system_get_millisecond();
    count_window = count != 0;
}
/** @brief Адаптирует таймер SDK к кооперативной машине лампы.
 * @param id/arg: служебные аргументы SDK, не используются.
 * @return Нет.
 * @note Вызывает lamp_tick из tal_sw_timer_loop_handler каждые 50 мс; это не ISR.
 */
STATIC VOID_T timer_callback(TIMER_ID id, VOID_T *arg)
{
    (void)id;
    (void)arg;
    lamp_tick();
}

/** @brief Восстанавливает проверенную запись света и запускает обслуживание лампы.
 * @param Нет.
 * @return OPRT_OK либо код ошибки PWM/создания/старта таймера.
 * @note Читает KV=2, настраивает PWM/ZCL, учитывает питание. tuya_init_last вызывает единожды; до успеха таймера started=FALSE.
 */
OPERATE_RET lamp_start(VOID_T)
{
    LIGHT_STATE_T saved;
    OPERATE_RET ret;
    TAL_KV_STATUS_T kv_ret = light_state_load(&saved);
    BOOL_T restored = FALSE;
    if (kv_ret == TAL_KV_SUCC &&
        saved.format == STATE_FORMAT && saved.on <= 1 && saved.last_level >= 1 &&
        saved.last_level <= 254 && saved.cct >= LAMP_CCT_MIN && saved.cct <= LAMP_CCT_MAX) {
        state = saved;
        level = saved.last_level;
        restored = TRUE;
    }
    LAMP_LOG("FLASH light_state read ret=%d valid=%u (0=defaults)", (int)kv_ret, restored);

    (void)restored;

    if (kv_ret != TAL_KV_SUCC && kv_ret != TAL_KV_KEY_NO_FOUND)
        LAMP_ERROR("tal_kv_flash_read(light_state)", kv_ret);

    startup_load();
    startup_apply();
    lamp_debug_state();
    ret = pwm_init();

    if (ret != OPRT_OK) 
        return ret;

    publish_state();
    startup_publish();
    power_cycle_register();
    ret = tal_sw_timer_create(timer_callback, NULL, &tick_timer);

    LAMP_RESULT("tal_sw_timer_create(lamp)", ret);

    if (ret != OPRT_OK) 
        return ret;

    ret = tal_sw_timer_start(tick_timer, LAMP_TICK_MS, TAL_TIMER_CYCLE);
    LAMP_RESULT("tal_sw_timer_start(lamp)", ret);

    if (ret != OPRT_OK) 
        return ret;

    started = TRUE;
    pwm_apply();
    return OPRT_OK;
}

/** @brief Интерполирует линейный переход по прошедшему времени.
 * @param t: переход Level/mired; now: монотонные мс SDK modulo 2^32.
 * @return Текущее целочисленное значение; при завершении target.
 * @note Снимает active при достижении duration. Вызывается тиком; разность unsigned безопасна при wrap часов.
 */
STATIC UINT16_T transition_value(TRANSITION_T *t, UINT32_T now)
{
    UINT32_T elapsed = now - t->started;
    if (elapsed >= t->duration) {
        t->active = FALSE;
        return t->target;
    }
    return t->from + ((INT32_T)t->target - t->from) * (INT32_T)elapsed / (INT32_T)t->duration;
}
/** @brief Задаёт переход и его временную базу, исключая деление на ноль.
 * @param t: изменяемый переход; from/target: Level/mired; duration: мс; with_onoff: менять питание при завершении Level=0.
 * @return Нет.
 * @note Меняет только RAM; парсеры ZCL. При нулевом времени/равных значениях active=FALSE, цель применяет вызывающий код.
 */
STATIC VOID_T transition_start(TRANSITION_T *t, UINT16_T from, UINT16_T target,
                             UINT32_T duration, BOOL_T with_onoff)
{
    t->from = from;
    t->target = target;
    t->started = tal_system_get_millisecond();
    t->duration = duration;
    t->with_onoff = with_onoff;
    t->active = duration != 0 && from != target;
}
/** @brief Обслуживает отложенный Join, счётчик питания, переходы, PWM и Flash.
 * @param Нет.
 * @return Нет; до started ничего не выполняет.
 * @note Таймер SDK раз в 50 мс. Join однократен; KV света после 5 с покоя, повтор ошибки KV не чаще 5 с. Атрибуты только при изменении.
 */
VOID_T lamp_tick(VOID_T)
{
    UINT32_T now = tal_system_get_millisecond();
    BOOL_T update = FALSE;
    UINT16_T remaining;
    if (!started) return;
    if (reset_pending || (initial_join_pending && network_status == TAL_ZG_NWK_POWER_ON_LEAVE)) {
        BOOL_T explicit_reset = reset_pending;
        BOOL_T accepted;
        reset_pending = FALSE;
        initial_join_pending = FALSE;
        LAMP_LOG("NETWORK join reason=%s timeout_ms=%u", explicit_reset ? "five_power_cycles" : "boot_without_network", LAMP_JOIN_TIMEOUT_MS);
        /* join_start сначала выполняет local leave. Никогда не вызывать его
         * для обычного восстановления сохранённой сети или после каждого timeout.
         * Флаги сняты ДО вызова: SDK синхронно вызывает сетевые callback. */
        if (explicit_reset) {
            accepted = factory_join_start();
            LAMP_LOG("FACTORY commissioning accepted=%u", accepted);
        } else {
            accepted = tal_zg_join_start(LAMP_JOIN_TIMEOUT_MS);
            LAMP_LOG("SDK tal_zg_join_start accepted=%u", accepted);
            if (!accepted) LAMP_ERROR("tal_zg_join_start (busy or manufacturing test)", accepted);
        }
    }
    if (count_window && now - count_started >= LAMP_POWER_CYCLE_WINDOW_MS) {
        count_window = FALSE;
        clear_count_pending = TRUE;
        count_retry_at = now - LAMP_SAVE_DELAY_MS;
    }
    if (clear_count_pending && now - count_retry_at >= LAMP_SAVE_DELAY_MS) {
        UINT8_T zero = 0;
        TAL_KV_STATUS_T ret = tal_kv_flash_write(KV_POWER_COUNT, 1, &zero);
        count_retry_at = now;
        if (ret == TAL_KV_SUCC) {
            clear_count_pending = FALSE;
            LAMP_LOG("FLASH power_count cleared");
        } else LAMP_ERROR("tal_kv_flash_write(clear_count)", ret);
    }

    if (level_transition.active) {
        UINT8_T next = (UINT8_T)transition_value(&level_transition, now);
        if (next != level) { level = next; update = TRUE; }
        if (level_transition.with_onoff && !level_transition.active && level == 0) {
            state.on = 0;
            update = TRUE;
        }
    }
    if (cct_transition.active) {
        UINT16_T next = transition_value(&cct_transition, now);
        if (next != state.cct) { state.cct = next; update = TRUE; }
    }
    if (update) changed();

    if (republish_pending) { 
        republish_pending = FALSE; 
        publish_state(); 
        startup_publish(); 
    }
    remaining = level_transition.active ? (level_transition.duration - (now - level_transition.started) + 99) / 100 : 0;
    write_attr(5, CLUSTER_LEVEL_CONTROL_CLUSTER_ID, 0x0001, remaining, ATTR_INT16U_ATTRIBUTE_TYPE);

    remaining = cct_transition.active ? (cct_transition.duration - (now - cct_transition.started) + 99) / 100 : 0;
    write_attr(6, CLUSTER_COLOR_CONTROL_CLUSTER_ID, 0x0002, remaining, ATTR_INT16U_ATTRIBUTE_TYPE);
    
    if (update && !level_transition.active && !cct_transition.active) 
        lamp_debug_state();
    
    pwm_apply();
    
    if (startup_dirty && now - startup_retry_at >= LAMP_SAVE_DELAY_MS) 
        startup_save();

    if (dirty && !level_transition.active && !cct_transition.active && now - changed_at >= LAMP_SAVE_DELAY_MS) {
        TAL_KV_STATUS_T ret = light_state_save();
        if (ret == TAL_KV_SUCC) { dirty = FALSE; LAMP_LOG("FLASH light_state saved"); }
        else { changed_at = now; LAMP_ERROR("tal_kv_flash_write(light_state)", ret); }
    }
}

/** @brief Обрабатывает события SDK и принимает однократное решение о первичном Join.
 * @param status: TAL_ZG_NWK_STATUS_E из tal_network_mgr.h.
 * @return Нет.
 * @note Меняет флаги RAM/индикацию; Join откладывает до тика. Вызывает сетевой callback SDK; сохранённую сеть не удаляет.
 */
VOID_T lamp_network_status(TAL_ZG_NWK_STATUS_E status)
{
    LAMP_LOG("NETWORK %u(%s) -> %u(%s)", network_status, lamp_network_name(network_status), status, lamp_network_name(status));
    network_status = status;
    if (status == TAL_ZG_NWK_JOIN_OK && factory_commissioning) {
        factory_commissioning = FALSE;
        tal_zg_nwk_recovery_disable(FALSE);
        LAMP_LOG("FACTORY new network joined; recovery enabled for new network");
    }
    if (!boot_network_seen && (status == TAL_ZG_NWK_POWER_ON_LEAVE || status == TAL_ZG_NWK_POWER_ON_ONLINE)) {
        BOOL_T recovery_available = status == TAL_ZG_NWK_POWER_ON_LEAVE && tal_zg_nwk_recovery_is_available();
        boot_network_seen = TRUE;
        initial_join_pending = status == TAL_ZG_NWK_POWER_ON_LEAVE && !recovery_available;
        LAMP_LOG("NETWORK boot joined=%u recovery_available=%u", status == TAL_ZG_NWK_POWER_ON_ONLINE, recovery_available);
        if (recovery_available) LAMP_LOG("NETWORK saved recovery data; commissioning skipped, SDK owns recovery");
    }
    if (status == TAL_ZG_NWK_JOIN_START) pairing = TRUE;
    if (status == TAL_ZG_NWK_JOIN_OK || status == TAL_ZG_NWK_JOIN_TIMEOUT ||
        status == TAL_ZG_NWK_POWER_ON_ONLINE || status == TAL_ZG_NWK_LOST ||
        status == TAL_ZG_NWK_MF_TEST_LEAVE || status == TAL_ZG_NWK_ZLL_JOINED ||
        status == TAL_ZG_NWK_ZLL_LEAVE || status == TAL_ZG_NWK_OUT_OF_BAND_JOIN_FAIL ||
        status == TAL_ZG_NWK_REJOIN_OK || status == TAL_ZG_NWK_REMOTE_LEAVE ||
        status == TAL_ZG_NWK_LOCAL_LEAVE) pairing = FALSE;
    if (status == TAL_ZG_NWK_JOIN_OK || status == TAL_ZG_NWK_REJOIN_OK ||
        status == TAL_ZG_NWK_POWER_ON_ONLINE || status == TAL_ZG_NWK_ZLL_JOINED) {
        initial_join_pending = FALSE;
        lamp_debug_network_info();
    }
    if (status == TAL_ZG_NWK_LOST) LAMP_LOG("NETWORK lost; recovery delegated to SDK, no destructive join_start");
    if (status == TAL_ZG_NWK_JOIN_TIMEOUT) LAMP_LOG("NETWORK join timeout; no application retry");
    if (started) pwm_apply();
}

/** @brief Проверяет точную длину ZCL и наличие payload до чтения полей.
 * @param msg: ненулевое сообщение; required: базовая длина; options: разрешить пару mask/override.
 * @return TRUE для допустимого буфера, иначе FALSE.
 * @note Без побочных эффектов; парсеры команд.
 */
STATIC BOOL_T payload_length(TAL_ZCL_MSG_T *msg, UINT8_T required, BOOL_T options)
{
    return (msg->length == required || (options && msg->length == required + 2)) &&
           (msg->length == 0 || msg->payload != NULL);
}
/** @brief Проверяет ExecuteIfOff с учётом опциональных OptionsMask/Override.
 * @param msg: сообщение с уже проверенной длиной; required: смещение пары Options.
 * @return TRUE: команду исполнять; FALSE: игнорировать или не удалось прочесть Options.
 * @note Читает атрибут 0x000F соответствующего кластера. Вызывается парсером до изменения состояния.
 */
STATIC BOOL_T execute_when_off(TAL_ZCL_MSG_T *msg, UINT8_T required)
{
    UINT8_T options = 0;
    if (state.on) return TRUE;
    OPERATE_RET ret = tal_zg_read_attribute(LAMP_ENDPOINT, msg->cluster, 0x000F, &options, 1);
    if (ret != OPRT_OK) {
        LAMP_ERROR("tal_zg_read_attribute(Options)", ret);
        return FALSE;
    }
    if (msg->length == required + 2) {
        UINT8_T mask = msg->payload[required], override = msg->payload[required + 1];
        options = (options & ~mask) | (override & mask);
    }
    return (options & 1) != 0;
}
/** @brief Преобразует время перехода ZCL из десятых секунды в мс.
 * @param time_100ms: поле ZCL; 0xFFFF означает используемое здесь немедленное изменение.
 * @return 0 либо time_100ms*100, максимум 6553400 мс.
 * @note Без побочных эффектов; обработчики переходов.
 */
STATIC UINT32_T duration_ms(UINT16_T time_100ms)
{
    return time_100ms == 0xFFFF ? 0 : (UINT32_T)time_100ms * 100;
}
/** @brief Исполняет MoveToLevel, Move, Step, Stop и варианты WithOnOff.
 * @param msg: проверенные endpoint/направление, payload проверяется внутри.
 * @return ZCL SUCCESS, INVALID_VALUE либо UNSUP_COMMAND.
 * @note Меняет Level/OnOff/переход, публикацию и флаг отложенной Flash. Вызывается lamp_command.
 */
STATIC TAL_MSG_RET_E level_command(TAL_ZCL_MSG_T *msg)
{
    UINT8_T command = msg->command;
    BOOL_T with_onoff = command >= 4 && command <= 7;
    UINT8_T base = command & 3;
    UINT8_T required = base == 0 ? 3 : (base == 1 ? 2 : (base == 2 ? 4 : 0));
    UINT16_T target = level;
    UINT32_T duration = 0;
    UINT8_T *p = msg->payload;

    if (command > 7) 
        return ZCL_MSG_RET_UNSUP_COMMAND;

    /* Zigbee2MQTT can append OptionsMask and OptionsOverride to WithOnOff too. */
    if (!payload_length(msg, required, TRUE)) return ZCL_MSG_RET_INVALID_VALUE;
    
    if (!with_onoff && !execute_when_off(msg, required)) return ZCL_MSG_RET_SUCCESS;

    if (base == 0) {
        if (p[0] == 255) 
            return ZCL_MSG_RET_INVALID_VALUE;

        target = p[0]; 
        duration = duration_ms(read_le16(p + 1));

        /* Brightness 0 also turns off when sent as plain MoveToLevel. */
        if (!target) 
            with_onoff = TRUE;

    } else if (base == 1) {
        if (p[0] > 1 || p[1] == 0 || p[1] == 255) return ZCL_MSG_RET_INVALID_VALUE;
        target = p[0] == 0 ? 254 : (with_onoff ? 0 : 1);
        duration = (UINT32_T)(target > level ? target - level : level - target) * 1000 / p[1];
    } else if (base == 2) {
        if (p[0] > 1) return ZCL_MSG_RET_INVALID_VALUE;
        target = clamp((INT32_T)level + (p[0] == 0 ? p[1] : -(INT32_T)p[1]), with_onoff ? 0 : 1, 254);
        duration = duration_ms(read_le16(p + 2));
    } else {
        level_transition.active = FALSE;
        return ZCL_MSG_RET_SUCCESS;
    }
    if (with_onoff && target != 0) state.on = 1;

    transition_start(&level_transition, level, target, duration, with_onoff);

    if (!level_transition.active) {
        level = (UINT8_T)target;
        if (with_onoff && target == 0) state.on = 0;    
    }

    changed(); 
    pwm_apply();
    return ZCL_MSG_RET_SUCCESS;
}
/** @brief Исполняет MoveTo/Move/Step ColorTemperature и StopMoveStep.
 * @param msg: команда Color Control; длина/буфер проверяются внутри.
 * @return ZCL SUCCESS, INVALID_VALUE либо UNSUP_COMMAND.
 * @note Меняет CCT/переход и публикацию; физические границы 200..400 mired. Вызывается lamp_command.
 */
STATIC TAL_MSG_RET_E color_command(TAL_ZCL_MSG_T *msg)
{
    UINT8_T *p = msg->payload;
    UINT8_T required;
    UINT16_T target = state.cct;
    UINT32_T duration = 0;
    if (msg->command == 0x47) {
        if (!payload_length(msg, 0, TRUE)) return ZCL_MSG_RET_INVALID_VALUE;
        cct_transition.active = FALSE;
        return ZCL_MSG_RET_SUCCESS;
    }
    if (msg->command == 0x0A) required = 4;
    else if (msg->command == 0x4B) required = 7;
    else if (msg->command == 0x4C) required = 9;
    else return ZCL_MSG_RET_UNSUP_COMMAND;
    if (!payload_length(msg, required, TRUE)) return ZCL_MSG_RET_INVALID_VALUE;
    if (!execute_when_off(msg, required)) return ZCL_MSG_RET_SUCCESS;
    if (msg->command == 0x0A) {
        target = clamp(read_le16(p), LAMP_CCT_MIN, LAMP_CCT_MAX);
        duration = duration_ms(read_le16(p + 2));
    } else {
        UINT16_T min = clamp(read_le16(p + (required == 7 ? 3 : 5)), LAMP_CCT_MIN, LAMP_CCT_MAX);
        UINT16_T max = clamp(read_le16(p + (required == 7 ? 5 : 7)), LAMP_CCT_MIN, LAMP_CCT_MAX);
        if (read_le16(p + (required == 7 ? 5 : 7)) == 0) max = LAMP_CCT_MAX;
        if (min > max) return ZCL_MSG_RET_INVALID_VALUE;
        if (msg->command == 0x4B && p[0] == 0) {
            cct_transition.active = FALSE;
            return ZCL_MSG_RET_SUCCESS;
        }
        if (p[0] != 1 && p[0] != 3) return ZCL_MSG_RET_INVALID_VALUE;
        if (msg->command == 0x4B) {
            UINT16_T rate = read_le16(p + 1);
            if (rate == 0 || rate == 0xFFFF) return ZCL_MSG_RET_INVALID_VALUE;
            target = p[0] == 1 ? max : min;
            duration = (UINT32_T)(target > state.cct ? target - state.cct : state.cct - target) * 1000 / rate;
        } else {
            target = clamp((INT32_T)state.cct + (p[0] == 1 ? read_le16(p + 1) : -(INT32_T)read_le16(p + 1)), min, max);
            duration = duration_ms(read_le16(p + 3));
        }
    }
    transition_start(&cct_transition, state.cct, target, duration, FALSE);
    if (!cct_transition.active) state.cct = target;

    changed(); 
    pwm_apply();

    return ZCL_MSG_RET_SUCCESS;
}
/** @brief Маршрутизирует cluster-specific ZCL в управление лампой.
 * @param msg: сообщение SDK, допускается NULL.
 * @return Код TAL_MSG_RET_E для Default Response SDK.
 * @note Команды света меняют RAM/PWM, Flash откладывается. Вызывается specific callback; Identify/Groups обслуживает SDK.
 */
TAL_MSG_RET_E lamp_command(TAL_ZCL_MSG_T *msg)
{
    if (!started || !msg || msg->dst_ep != LAMP_ENDPOINT || msg->direction != ZG_ZCL_DATA_CLIENT_TO_SERVER)
        return ZCL_MSG_RET_UNSUP_COMMAND;
    if (msg->cluster == CLUSTER_ON_OFF_CLUSTER_ID) {
        if (msg->command > 2) return ZCL_MSG_RET_UNSUP_COMMAND;
        if (!payload_length(msg, 0, FALSE)) return ZCL_MSG_RET_INVALID_VALUE;
        level_transition.active = FALSE;
        state.on = msg->command == 2 ? !state.on : msg->command;
        if (state.on && level == 0) level = state.last_level;

        changed(); 
        pwm_apply();
        return ZCL_MSG_RET_SUCCESS;
    }
    if (msg->cluster == CLUSTER_LEVEL_CONTROL_CLUSTER_ID) return level_command(msg);
    if (msg->cluster == CLUSTER_COLOR_CONTROL_CLUSTER_ID) return color_command(msg);
    /* Identify and Groups are handled by the SDK, not by a proprietary protocol. */
    if (msg->cluster == CLUSTER_IDENTIFY_CLUSTER_ID || msg->cluster == CLUSTER_GROUPS_CLUSTER_ID)
        return ZCL_MSG_RET_SUCCESS;
    return ZCL_MSG_RET_UNSUP_CLUSTER;
}
