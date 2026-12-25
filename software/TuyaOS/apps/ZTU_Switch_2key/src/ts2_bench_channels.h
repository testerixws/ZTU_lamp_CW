#pragma once
#include "ts2_logic.h"
#include "ts2_backlight.h"
static ts2_led_config_t bench_led=TS2_LED_DEFAULT;
#ifndef TS2_GPIO_PROBE
/* Bench-only shortcuts in the unused Normal hold range. Never drive outputs. */
static void bench_adjust(u8 i,u32 duration) {
    if (duration>=2000u*TS2_MS && duration<3000u*TS2_MS) {
        u8 mode=bench_led.red[i]==TS2_LED_INVERTED ? TS2_LED_OFF : bench_led.red[i]+1;
        bench_led.red[i]=mode;
        ts2_log(i ? "CH2 RED " : "CH1 RED ");
        ts2_log(mode==TS2_LED_OFF ? "OFF\r\n" : mode==TS2_LED_NORMAL ? "NORMAL\r\n" : "INVERTED\r\n");
    } else if (i==0 && duration>=3500u*TS2_MS && duration<4500u*TS2_MS) {
        bench_led.blue=!bench_led.blue;
        ts2_log(bench_led.blue ? "BLUE ENABLED\r\n" : "BLUE DISABLED\r\n");
    }
}
#endif
static ts2_key_t bench_keys[2];
static ts2_channel_t bench_ch[2];
static u8 confirming[2], previous;
static u32 started[2];

static void bench_report(u8 i) {
    const ts2_channel_t *c=&bench_ch[i];
    ts2_log(i ? "CH2 " : "CH1 ");
    ts2_log(c->on ? "ON " : "OFF ");
    ts2_log(c->detached ? "DETACHED " : "NORMAL ");
#ifdef TS2_GPIO_PROBE
    ts2_log(i ? "PC0=" : "PC4=");
    ts2_log(c->relay ? "1\r\n" : "0\r\n");
#else
    ts2_log(c->relay ? "sim_relay=1\r\n" : "sim_relay=0\r\n");
#endif
}

#include "ts2_feedback.h"
static u8 bench_red(u8 i,u32 now) {
    return ts2_red(&confirming[i],started[i],now,ts2_indicator(bench_led.red[i],bench_ch[i].on));
}

static void bench_step(u32 now) {
    u8 mask=ts2_read_keys();
    for (u8 i=0;i<2;++i) {
        ts2_channel_t *c=&bench_ch[i];
        ts2_key_t *key=&bench_keys[i];
        u8 before=key->hold;
        u8 event=ts2_key_poll(key,now,(mask>>i)&1,c->detached);
        if (key->hold && key->hold!=before) {
            confirming[i]=key->hold;
            started[i]=ts2_signal_start(key->down,key->hold);
            ts2_log(i ? "CH2 " : "CH1 ");
            ts2_log(key->hold==5 ? "HOLD 5s MODE READY\r\n" : "HOLD 10s RESET SIMULATION\r\n");
        }
#ifndef TS2_GPIO_PROBE
        if (!event && !c->detached && !key->blocked && (previous & (1u<<i)) && !key->stable)
            bench_adjust(i,key->edge-key->down);
#endif
        if (!event) continue;
        ts2_trace(i,event);
        if (event==TS2_MODE) {
            ts2_mode(c,!c->detached);
        } else if (event==TS2_SINGLE) {
            ts2_command(bench_ch,i+1,2);
            confirming[i]=0;
        } else continue;
#ifdef TS2_GPIO_PROBE
        /* No startup test pulses. Only accepted single/mode actions reach here. */
        gpio_write(i ? TS2_RELAY_Q6 : TS2_RELAY_Q2,c->relay);
#endif
        bench_report(i);
    }
    u8 stable=bench_keys[0].stable | (bench_keys[1].stable<<1);
    if ((stable^previous)&1) ts2_log(stable&1 ? "PB1 DOWN\r\n":"PB1 UP\r\n");
    if ((stable^previous)&2) ts2_log(stable&2 ? "PB5 DOWN\r\n":"PB5 UP\r\n");
    previous=stable;
    ts2_lights(bench_red(0,now),bench_red(1,now),ts2_blue(bench_led.blue,bench_ch[0].on,bench_ch[1].on));
}
