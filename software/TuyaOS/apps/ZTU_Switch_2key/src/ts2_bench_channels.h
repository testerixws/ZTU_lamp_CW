#pragma once
#include "ts2_logic.h"
static ts2_key_t bench_keys[2];
static ts2_channel_t bench_ch[2];
static u8 confirming[2], previous;
static u32 started[2];

static void bench_report(u8 i) {
    const ts2_channel_t *c=&bench_ch[i];
    ts2_log(i ? "CH2 " : "CH1 ");
    ts2_log(c->on ? "ON " : "OFF ");
    ts2_log(c->detached ? "DETACHED " : "NORMAL ");
    ts2_log(c->relay ? "sim_relay=1\r\n" : "sim_relay=0\r\n");
}

/* Show the threshold while held. Release does not restart the pattern. */
static u8 bench_red(u8 i,u32 now) {
    if (confirming[i]) {
        u32 elapsed=now-started[i];
        u8 count=confirming[i]==5 ? 5 : 6;
        for (u8 n=0;n<count;++n) {
            if (elapsed<150u*TS2_MS) return 0;
            elapsed-=150u*TS2_MS;
            u32 width=(count==5 && n>=3 ? 500u : 120u)*TS2_MS;
            if (elapsed<width) return 1;
            elapsed-=width;
        }
        if (elapsed<150u*TS2_MS) return 0;
        confirming[i]=0;
    }
    return bench_ch[i].on;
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
            started[i]=now;
            ts2_log(i ? "CH2 " : "CH1 ");
            ts2_log(key->hold==5 ? "HOLD 5s MODE READY\r\n" : "HOLD 10s INDICATION ONLY\r\n");
        }
        if (!event) continue;
        ts2_trace(i,event);
        if (event==TS2_MODE) {
            ts2_mode(c,!c->detached);
        } else if (event==TS2_SINGLE) {
            ts2_command(bench_ch,i+1,2);
            confirming[i]=0;
        } else continue;
        bench_report(i);
    }
    u8 stable=bench_keys[0].stable | (bench_keys[1].stable<<1);
    if ((stable^previous)&1) ts2_log(stable&1 ? "PB1 DOWN\r\n":"PB1 UP\r\n");
    if ((stable^previous)&2) ts2_log(stable&2 ? "PB5 DOWN\r\n":"PB5 UP\r\n");
    previous=stable;
    ts2_lights(bench_red(0,now),bench_red(1,now),!bench_ch[0].on && !bench_ch[1].on);
}
