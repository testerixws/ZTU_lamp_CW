#include "button.h"

#include "app_config.h"
#include "led.h"
#include "tkl_gpio.h"

static UINT32_T edge_ms;
static UINT32_T pressed_ms;
static BOOL_T sampled;
static BOOL_T candidate_pressed;
static BOOL_T stable_pressed;
static BOOL_T ready;
static UINT8_T stage;
static BOOL_T expired;

UINT32_T button_signal_start(VOID_T)
{
    return pressed_ms + (stage == 10 ? SWITCH_BUTTON_HOLD_MS : SWITCH_MODE_HOLD_MS);
}

UINT8_T button_hold_stage(VOID_T)
{
    return stage;
}
static BOOL_T detached;
static UINT8_T clicks;
static UINT32_T released_ms;

VOID_T button_set_detached(BOOL_T enabled)
{
    if (enabled == detached) return;
    detached = enabled;
    stage = 0;
    clicks = 0;
    ready = FALSE; /* Ignore a key held across a mode change. */
}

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
    UINT32_T gap;

    if (tkl_gpio_read(SWITCH_BUTTON_PIN, &level) != OPRT_OK) {
        clicks = 0;
        stage = 0;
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
    /* A press which began within the gap keeps the sequence alive during debounce. */
    gap = !detached && clicks == 1 ? SWITCH_NORMAL_GAP_MS : SWITCH_CLICK_GAP_MS;
    if (clicks && !stable_pressed &&
        (pressed ? edge_ms : now_ms) - released_ms >= gap) {
        BUTTON_EVENT_E event = BUTTON_NONE;
        if (clicks == 1) event = BUTTON_SHORT;
        if (detached && clicks == 2) event = BUTTON_DOUBLE;
        if (detached && clicks == 3) event = BUTTON_TRIPLE;
        clicks = 0;
        return event;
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
    if (stable_pressed && !expired) {
        UINT32_T duration = (pressed ? now_ms : edge_ms) - pressed_ms;
        if (duration >= SWITCH_BUTTON_HOLD_MS) {
            BOOL_T ignored;
            stage = 10;
            expired = !led_mode_pattern(duration - SWITCH_BUTTON_HOLD_MS, TRUE, &ignored);
        }
        else if (stage == 0 && duration >= SWITCH_MODE_HOLD_MS) stage = 5;
    }
    if (stable_pressed == pressed) return BUTTON_NONE;
    stable_pressed = pressed;
    if (pressed) {
        pressed_ms = edge_ms;
        expired = FALSE;
        stage = 0;
        return BUTTON_NONE;
    }

    /* A threshold only arms the command. Commit it once on release. */
    if (stage) {
        BOOL_T ignored;
        clicks = 0;
        /* Use the release edge, not the end of the debounce interval. */
        if (expired || !led_mode_pattern(edge_ms - button_signal_start(), stage == 10, &ignored))
            return BUTTON_NONE;
        return stage == 10 ? BUTTON_HOLD : BUTTON_MODE;
    }
    UINT32_T duration = edge_ms - pressed_ms;
    if (duration < (detached ? SWITCH_LONG_MIN_MS : SWITCH_BUTTON_SHORT_MAX_MS)) {
        released_ms = edge_ms;
        /* Wait for silence even after the third click. Saturate on overflow. */
        if (clicks < 4) ++clicks;
        return BUTTON_NONE;
    }
    clicks = 0;
    return detached && duration <= SWITCH_LONG_MAX_MS ? BUTTON_LONG : BUTTON_NONE;
}
