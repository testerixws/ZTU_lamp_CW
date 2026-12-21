#include "app_config.h"
#include "button.h"
#include "commissioning.h"
#include "led.h"
#include "relay.h"
#include "switch_control.h"
#include "tal_system.h"
#include "tkl_platform_types.h"
#include "tlPrintf.h"
#include "version_generated.h"

#ifdef SWITCH_DEBUG
#define SWITCH_LOG(...) Tl_printf(__VA_ARGS__)
#else
#define SWITCH_LOG(...) ((void)0)
#endif

static BOOL_T running;
static BOOL_T local_io_ready;
static BOOL_T was_joining;
static UINT32_T blink_started_ms;

OPERATE_RET tuya_init_first(VOID_T)
{
    OPERATE_RET ret = relay_init();
    if (ret != OPRT_OK) return ret;
    ret = led_init();
    if (ret != OPRT_OK) return ret;
    ret = button_init();
    local_io_ready = (ret == OPRT_OK);
    return ret;
}

OPERATE_RET tuya_init_third(VOID_T)
{
    return OPRT_OK;
}

OPERATE_RET tuya_init_last(VOID_T)
{
    OPERATE_RET ret;
    if (!local_io_ready) return OPRT_COM_ERROR;
    ret = relay_start();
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

    if (running) {
        BUTTON_EVENT_E event = button_poll(now_ms);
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
        if (!relay_is_pulsing()) commissioning_service();
        joining = commissioning_is_joining();
        if (joining && !was_joining) blink_started_ms = now_ms;
        was_joining = joining;
        if (joining) {
            return led_set(((now_ms - blink_started_ms) / SWITCH_JOIN_LED_STEP_MS) % 2 == 0);
        }
        return led_set(relay_is_on());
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
    return TRUE;
#else
    return FALSE;
#endif
}
