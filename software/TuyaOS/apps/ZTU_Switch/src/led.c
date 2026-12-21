#include "led.h"

#include "app_config.h"
#include "tkl_gpio.h"

static BOOL_T current;
static BOOL_T known;

OPERATE_RET led_init(VOID_T)
{
    const TUYA_GPIO_BASE_CFG_T source_off = {
        .mode = TUYA_GPIO_PUSH_PULL,
        .direct = TUYA_GPIO_OUTPUT,
        .level = TUYA_GPIO_LEVEL_HIGH,
    };
    TUYA_GPIO_BASE_CFG_T sink_off = source_off;
    OPERATE_RET source, sink;

    sink_off.level = TUYA_GPIO_LEVEL_LOW;
    source = tkl_gpio_init(SWITCH_LED_SOURCE_PIN, &source_off);
    sink = tkl_gpio_init(SWITCH_LED_SINK_PIN, &sink_off);
    current = FALSE;
    known = (source == OPRT_OK && sink == OPRT_OK);
    return source != OPRT_OK ? source : sink;
}

OPERATE_RET led_set(BOOL_T on)
{
    OPERATE_RET source, sink;
    if (known && current == on) return OPRT_OK;
    known = FALSE;
    if (on) {
        sink = tkl_gpio_write(SWITCH_LED_SINK_PIN, TUYA_GPIO_LEVEL_HIGH);
        if (sink != OPRT_OK) return sink;
        source = tkl_gpio_write(SWITCH_LED_SOURCE_PIN, TUYA_GPIO_LEVEL_LOW);
    } else {
        source = tkl_gpio_write(SWITCH_LED_SOURCE_PIN, TUYA_GPIO_LEVEL_HIGH);
        sink = tkl_gpio_write(SWITCH_LED_SINK_PIN, TUYA_GPIO_LEVEL_LOW);
    }
    if (source != OPRT_OK) return source;
    if (sink != OPRT_OK) return sink;
    current = on;
    known = TRUE;
    return OPRT_OK;
}
