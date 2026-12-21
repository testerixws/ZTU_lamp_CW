#include "button.h"

#include "app_config.h"
#include "tkl_gpio.h"

static UINT32_T edge_ms;
static UINT32_T pressed_ms;
static BOOL_T sampled;
static BOOL_T candidate_pressed;
static BOOL_T stable_pressed;
static BOOL_T ready;
static BOOL_T held;

OPERATE_RET button_init(VOID_T)
{
    const TUYA_GPIO_BASE_CFG_T input = {
        .mode = TUYA_GPIO_FLOATING,
        .direct = TUYA_GPIO_INPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };
    return tkl_gpio_init(SWITCH_BUTTON_PIN, &input);
}

BUTTON_EVENT_E button_poll(UINT32_T now_ms)
{
    TUYA_GPIO_LEVEL_E level;
    BOOL_T pressed;

    if (tkl_gpio_read(SWITCH_BUTTON_PIN, &level) != OPRT_OK) {
        sampled = FALSE;
        ready = FALSE;
        return BUTTON_NONE;
    }
    pressed = (level == TUYA_GPIO_LEVEL_LOW);
    if (!sampled || pressed != candidate_pressed) {
        sampled = TRUE;
        candidate_pressed = pressed;
        edge_ms = now_ms;
    }
    if (now_ms - edge_ms < SWITCH_BUTTON_DEBOUNCE_MS) return BUTTON_NONE;

    /* A key already held at boot or during a read fault must first be released. */
    if (!ready) {
        if (!pressed) {
            ready = TRUE;
            stable_pressed = FALSE;
        }
        return BUTTON_NONE;
    }
    if (stable_pressed != pressed) {
        stable_pressed = pressed;
        if (!pressed) {
            UINT32_T duration_ms = edge_ms - pressed_ms;
            if (held) return BUTTON_NONE;
            if (duration_ms >= SWITCH_BUTTON_HOLD_MS) return BUTTON_HOLD;
            return duration_ms < SWITCH_BUTTON_SHORT_MAX_MS ? BUTTON_SHORT : BUTTON_NONE;
        }
        pressed_ms = edge_ms;
        held = FALSE;
    }
    if (pressed && !held && now_ms - pressed_ms >= SWITCH_BUTTON_HOLD_MS) {
        held = TRUE;
        return BUTTON_HOLD;
    }
    return BUTTON_NONE;
}
