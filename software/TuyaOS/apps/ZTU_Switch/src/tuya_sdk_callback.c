#include "app_config.h"
#include "button.h"
#include "commissioning.h"
#include "led.h"
#include "relay.h"
#include "switch_control.h"
#include "tal_system.h"
#include "tkl_platform_types.h"
#include "version_generated.h"
#include "switch_debug.h"

#ifdef SWITCH_DEBUG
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
#endif

static BOOL_T running;
static BOOL_T local_io_ready;
static BOOL_T was_joining;
static UINT32_T blink_started_ms;

OPERATE_RET tuya_init_first(VOID_T)
{
    OPERATE_RET ret = relay_init();
#ifdef SWITCH_DEBUG
    TUYA_RESET_REASON_E reason = tal_system_get_reset_reason(NULL);
    SWITCH_LOG("BOOT %s reset=%d(%s)\r\n", SWITCH_BUILD_VERSION, (int)reason, reset_name(reason));
#endif
    SWITCH_LOG("BOOT relay_init=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = led_init();
    SWITCH_LOG("BOOT led_init=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    ret = button_init();
    SWITCH_LOG("BOOT button_init=%d\r\n", (int)ret);
    local_io_ready = (ret == OPRT_OK);
    return ret;
}

OPERATE_RET tuya_init_third(VOID_T)
{
    SWITCH_LOG("BOOT third\r\n");
    return OPRT_OK;
}

OPERATE_RET tuya_init_last(VOID_T)
{
    OPERATE_RET ret;
    SWITCH_LOG("BOOT last\r\n");
    if (!local_io_ready) return OPRT_COM_ERROR;
    ret = relay_start();
    SWITCH_LOG("BOOT relay_start=%d\r\n", (int)ret);
    if (ret != OPRT_OK) return ret;
    switch_control_start();
    SWITCH_LOG("ZTU_Switch %s: startup configured\r\n", SWITCH_BUILD_VERSION);
    running = TRUE;
    return OPRT_OK;
}

OPERATE_RET tuya_main_loop(VOID_T)
{
    OPERATE_RET ret;
    UINT32_T now_ms = (UINT32_T)tal_system_get_millisecond();
    BOOL_T joining;
#ifdef SWITCH_DEBUG
    static BOOL_T loop_seen;
    if (!loop_seen) {
        loop_seen = TRUE;
        SWITCH_LOG("BOOT loop running=%d\r\n", (int)running);
    }
#endif

    if (running) {
        BUTTON_EVENT_E event = button_poll(now_ms);
        if (event != BUTTON_NONE)
            SWITCH_TRACE("KEY short=%d hold=%d\r\n", event == BUTTON_SHORT, event == BUTTON_HOLD);
        if (event == BUTTON_SHORT) relay_toggle();
        if (event == BUTTON_HOLD) commissioning_request_reset();
        if (!relay_is_pulsing()) switch_control_service(now_ms);
    }

    /* Continue trying to drive the outputs LOW after a latched driver fault. */
    ret = relay_service();
    if (running && ret != OPRT_OK) {
        running = FALSE;
        SWITCH_LOG("Relay fault: %d\r\n", (int)ret);
    }
    if (running) {
        /* Network leave and recovery writes can block until Flash completes. */
        if (!relay_is_pulsing()) {
#ifdef SWITCH_DEBUG
            switch_trace_service();
#endif
            commissioning_service();
        }
        joining = commissioning_is_joining();
        if (joining && !was_joining) blink_started_ms = now_ms;
        was_joining = joining;
        if (joining) {
            return led_set(((now_ms - blink_started_ms) / SWITCH_JOIN_LED_STEP_MS) % 2 == 0);
        }
        return led_set(switch_led_state(relay_is_on()));
    }
    if (ret != OPRT_OK) return led_set(FALSE);
    return OPRT_OK;
}

BOOL_T app_print_get_cfg(UINT8_T *print_type, UINT8_T *disable_irq, GPIO_PORT_PIN_T *gpio)
{
    *print_type = 0;
    *disable_irq = 0;
    gpio->port = PORT_C;
    gpio->pin = PIN_4;
#ifdef SWITCH_DEBUG
    *disable_irq = 1;
    return TRUE;
#else
    return FALSE;
#endif
}
