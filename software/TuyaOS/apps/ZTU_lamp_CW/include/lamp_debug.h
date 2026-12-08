/** @file lamp_debug.h
 * Диагностика приложения. В Release строки, часы и счётчики журнала исключаются.
 * Сообщения выдаются из кооперативного цикла SDK, никогда из ISR.
 */
#ifndef LAMP_DEBUG_H
#define LAMP_DEBUG_H
#include "lamp.h"
#if defined(LAMP_DEBUG) && LAMP_DEBUG
#include "tal_log.h"
#include "tal_system.h"
CONST CHAR_T *lamp_network_name(TAL_ZG_NWK_STATUS_E status);
VOID_T lamp_debug_network_info(VOID_T);
VOID_T lamp_debug_state(VOID_T);
VOID_T lamp_debug_heartbeat(VOID_T);
/* Raw исключает длинное имя исходника из ограниченного буфера журнала. */
#define LAMP_LOG(fmt, ...) tal_log_print_raw(fmt "\r\n", ##__VA_ARGS__)
/* Повтор одной ошибки в одном месте: максимум раз в 10 с. Код API не теряется. */
#define LAMP_ERROR(api, code) do { \
    static BOOL_T seen; static UINT32_T last; \
    UINT32_T error_now = tal_system_get_millisecond(); \
    if (!seen || error_now - last >= 10000UL) { \
        LAMP_LOG("ERROR %s ret=%d", api, (int)(code)); \
        seen = TRUE; last = error_now; \
    } \
} while (0)
#define LAMP_RESULT(api, code) LAMP_LOG("SDK %s ret=%d", api, (int)(code))
#else
#define LAMP_LOG(...) ((void)0)
#define LAMP_ERROR(api, code) ((void)0)
#define LAMP_RESULT(api, code) ((void)0)
#define lamp_debug_network_info() ((void)0)
#define lamp_debug_state() ((void)0)
#define lamp_debug_heartbeat() ((void)0)
#endif
#endif
