#include "relay.h"

#include "app_config.h"
#include "tal_sw_timer.h"
#include "tkl_gpio.h"

static TIMER_ID pulse_timer;
static BOOL_T initialized;
static BOOL_T started;
static BOOL_T pulsing;
static BOOL_T pulse_target;
static BOOL_T requested_on;
static BOOL_T inhibited;
static BOOL_T set_once;
static BOOL_T position_known;
static BOOL_T position_on;
static OPERATE_RET fault;

static OPERATE_RET all_off(VOID_T)
{
    OPERATE_RET set = tkl_gpio_write(SWITCH_RELAY_SET_PIN, TUYA_GPIO_LEVEL_LOW);
    OPERATE_RET reset = tkl_gpio_write(SWITCH_RELAY_RESET_PIN, TUYA_GPIO_LEVEL_LOW);
    return set != OPRT_OK ? set : reset;
}

static VOID_T finish_pulse(TIMER_ID timer, VOID_T *arg)
{
    OPERATE_RET ret;
    (void)timer;
    (void)arg;

    ret = all_off();
    if (ret != OPRT_OK) fault = ret;
    if (pulsing && fault == OPRT_OK) {
        position_on = pulse_target;
        position_known = TRUE;
    }
    pulsing = FALSE;
}

OPERATE_RET relay_init(VOID_T)
{
    const TUYA_GPIO_BASE_CFG_T off = {
        .mode = TUYA_GPIO_PUSH_PULL,
        .direct = TUYA_GPIO_OUTPUT,
        .level = TUYA_GPIO_LEVEL_LOW,
    };
    OPERATE_RET set = tkl_gpio_init(SWITCH_RELAY_SET_PIN, &off);
    OPERATE_RET reset = tkl_gpio_init(SWITCH_RELAY_RESET_PIN, &off);
    OPERATE_RET low = all_off();

    fault = set != OPRT_OK ? set : reset;
    if (fault == OPRT_OK) fault = low;
    initialized = (fault == OPRT_OK);
    return fault;
}

OPERATE_RET relay_start(VOID_T)
{
    if (!initialized) return OPRT_COM_ERROR;
    if (started) return OPRT_OK;
    fault = tal_sw_timer_create(finish_pulse, NULL, &pulse_timer);
    started = (fault == OPRT_OK);
    return fault;
}

OPERATE_RET relay_service(VOID_T)
{
    if (fault != OPRT_OK) {
        all_off();
        return fault;
    }
    if (!started || pulsing || (!set_once &&
        (inhibited || (position_known && position_on == requested_on)))) {
        return OPRT_OK;
    }

    /* A failed LOW write inhibits both channels. Arm shutoff before driving HIGH. */
    fault = all_off();
    if (fault == OPRT_OK) {
        fault = tal_sw_timer_start(pulse_timer, SWITCH_RELAY_PULSE_MS, TAL_TIMER_ONCE);
    }
    if (fault != OPRT_OK) return fault;

    pulse_target = set_once || requested_on;
    set_once = FALSE;
    pulsing = TRUE;
    fault = tkl_gpio_write(pulse_target ? SWITCH_RELAY_SET_PIN : SWITCH_RELAY_RESET_PIN,
                           TUYA_GPIO_LEVEL_HIGH);
    if (fault != OPRT_OK) all_off();
    return fault;
}

BOOL_T relay_set_detached(BOOL_T enabled, BOOL_T state)
{
    if (!started || fault != OPRT_OK) return FALSE;
    if (enabled == inhibited) return TRUE;
    inhibited = enabled;
    requested_on = !enabled && state;
    /* On entry or boot, establish power once. Reuse an active SET,
     * wait for an active RESET, and cancel a queued SET on exit. */
    set_once = enabled && !(pulsing && pulse_target);
    return TRUE;
}

BOOL_T relay_transition_pending(VOID_T)
{
    return set_once || pulsing || (!inhibited && started && (!position_known || position_on != requested_on));
}

BOOL_T relay_request(BOOL_T on)
{
    if (inhibited || !started || fault != OPRT_OK) return FALSE;
    requested_on = on;
    return TRUE;
}

BOOL_T relay_toggle(VOID_T)
{
    return relay_request(!requested_on);
}

BOOL_T relay_get_state(BOOL_T *on)
{
    if (!position_known || fault != OPRT_OK) return FALSE;
    *on = position_on;
    return TRUE;
}

BOOL_T relay_is_on(VOID_T)
{
    return position_known && position_on && fault == OPRT_OK;
}

BOOL_T relay_is_pulsing(VOID_T)
{
    return pulsing;
}
