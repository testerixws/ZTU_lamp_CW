#include <assert.h>
#include <string.h>

#include "app_config.h"
#include "button.h"
#include "led.h"
#include "relay.h"
#include "tal_sw_timer.h"
#include "tkl_gpio.h"

static TUYA_GPIO_LEVEL_E pins[32];
static TUYA_GPIO_LEVEL_E button_level;
static TAL_TIMER_CB expiry;
static int timer_token;
static BOOL_T armed;
static BOOL_T timer_error;
static BOOL_T read_error;
static BOOL_T write_error;
static unsigned high_writes;

OPERATE_RET tkl_gpio_init(TUYA_GPIO_NUM_E pin, CONST TUYA_GPIO_BASE_CFG_T *config)
{
    pins[pin] = config->level;
    return OPRT_OK;
}

OPERATE_RET tkl_gpio_write(TUYA_GPIO_NUM_E pin, TUYA_GPIO_LEVEL_E level)
{
    if (pin == SWITCH_RELAY_SET_PIN && level == TUYA_GPIO_LEVEL_LOW && write_error) {
        return OPRT_COM_ERROR;
    }
    if ((pin == SWITCH_RELAY_SET_PIN || pin == SWITCH_RELAY_RESET_PIN)
        && level == TUYA_GPIO_LEVEL_HIGH) {
        assert(armed);
        ++high_writes;
    }
    pins[pin] = level;
    assert(!(pins[SWITCH_RELAY_SET_PIN] && pins[SWITCH_RELAY_RESET_PIN]));
    return OPRT_OK;
}

OPERATE_RET tkl_gpio_read(TUYA_GPIO_NUM_E pin, TUYA_GPIO_LEVEL_E *level)
{
    assert(pin == SWITCH_BUTTON_PIN);
    if (read_error) return OPRT_COM_ERROR;
    *level = button_level;
    return OPRT_OK;
}

OPERATE_RET tal_sw_timer_create(TAL_TIMER_CB cb, VOID_T *arg, TIMER_ID *id)
{
    assert(arg == NULL);
    expiry = cb;
    *id = &timer_token;
    return OPRT_OK;
}

OPERATE_RET tal_sw_timer_start(TIMER_ID id, TIME_MS delay, TIMER_TYPE type)
{
    assert(id == &timer_token && delay == 50 && type == TAL_TIMER_ONCE && !armed);
    if (timer_error) return OPRT_COM_ERROR;
    armed = TRUE;
    return OPRT_OK;
}

static void fire_timer(void)
{
    assert(armed);
    armed = FALSE;
    expiry(&timer_token, NULL);
}

static void check_relay(const char *scenario)
{
    assert(relay_init() == OPRT_OK);
    assert(high_writes == 0);
    assert(relay_start() == OPRT_OK);
    timer_error = strcmp(scenario, "timer-fault") == 0;
    if (timer_error) {
        assert(relay_service() != OPRT_OK);
        relay_toggle();
        assert(relay_service() != OPRT_OK && high_writes == 0 && !armed);
        return;
    }

    assert(relay_service() == OPRT_OK);
    assert(pins[SWITCH_RELAY_RESET_PIN] == TUYA_GPIO_LEVEL_HIGH && high_writes == 1);
    relay_toggle();
    assert(relay_service() == OPRT_OK && high_writes == 1);
    fire_timer();
    assert(!relay_is_on() && !pins[SWITCH_RELAY_RESET_PIN]);
    assert(relay_service() == OPRT_OK);
    assert(pins[SWITCH_RELAY_SET_PIN] == TUYA_GPIO_LEVEL_HIGH && high_writes == 2);
    assert(!relay_is_on());
    relay_toggle();
    relay_toggle();
    relay_toggle();
    assert(relay_service() == OPRT_OK && high_writes == 2);
    write_error = strcmp(scenario, "gpio-fault") == 0;
    fire_timer();
    if (write_error) {
        assert(relay_service() != OPRT_OK && high_writes == 2);
        assert(!pins[SWITCH_RELAY_RESET_PIN]);
        write_error = FALSE;
        assert(relay_service() != OPRT_OK && high_writes == 2);
        assert(!pins[SWITCH_RELAY_SET_PIN]);
        return;
    }
    assert(relay_is_on() && !pins[SWITCH_RELAY_SET_PIN]);
    assert(relay_service() == OPRT_OK);
    assert(pins[SWITCH_RELAY_RESET_PIN] == TUYA_GPIO_LEVEL_HIGH && high_writes == 3);
    fire_timer();
    assert(!relay_is_on() && !pins[SWITCH_RELAY_RESET_PIN]);
    assert(relay_service() == OPRT_OK && high_writes == 3);
}

static BUTTON_EVENT_E sample(UINT32_T time, TUYA_GPIO_LEVEL_E level)
{
    button_level = level;
    return button_poll(time);
}

static void check_button(void)
{
    assert(button_init() == OPRT_OK);
    assert(sample(0, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2000, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2010, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2035, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2040, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2045, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2050, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2075, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2100, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2124, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2125, TUYA_GPIO_LEVEL_HIGH) == BUTTON_SHORT);
    assert(sample(2130, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(2200, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(2225, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(12199, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(12200, TUYA_GPIO_LEVEL_LOW) == BUTTON_HOLD);
    assert(sample(12210, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(12220, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(12245, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(12300, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(12325, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(14300, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(14325, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);

    assert(sample(0xFFFFFFF0u, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(9, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(20, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(45, TUYA_GPIO_LEVEL_HIGH) == BUTTON_SHORT);

    assert(sample(50, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    assert(sample(75, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    read_error = TRUE;
    assert(sample(80, TUYA_GPIO_LEVEL_LOW) == BUTTON_NONE);
    read_error = FALSE;
    assert(sample(90, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
    assert(sample(115, TUYA_GPIO_LEVEL_HIGH) == BUTTON_NONE);
}

static void check_led(void)
{
    assert(led_init() == OPRT_OK);
    assert(pins[SWITCH_LED_SOURCE_PIN] && !pins[SWITCH_LED_SINK_PIN]);
    assert(led_set(TRUE) == OPRT_OK);
    assert(!pins[SWITCH_LED_SOURCE_PIN] && pins[SWITCH_LED_SINK_PIN]);
    assert(led_set(FALSE) == OPRT_OK);
    assert(pins[SWITCH_LED_SOURCE_PIN] && !pins[SWITCH_LED_SINK_PIN]);
}

int main(int argc, char **argv)
{
    check_relay(argc > 1 ? argv[1] : "");
    check_button();
    check_led();
    return 0;
}
