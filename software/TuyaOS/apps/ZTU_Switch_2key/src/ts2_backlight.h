#pragma once
enum { TS2_LED_OFF, TS2_LED_NORMAL, TS2_LED_INVERTED };
typedef struct { unsigned char red[2], blue; } ts2_led_config_t;
#define TS2_LED_DEFAULT {{TS2_LED_NORMAL,TS2_LED_NORMAL},1}

static inline unsigned char ts2_indicator(unsigned char mode,unsigned char on) {
    return mode==TS2_LED_NORMAL ? !!on : mode==TS2_LED_INVERTED && !on;
}
static inline unsigned char ts2_blue(unsigned char enabled,unsigned char a,unsigned char b) {
    return enabled && !a && !b;
}
