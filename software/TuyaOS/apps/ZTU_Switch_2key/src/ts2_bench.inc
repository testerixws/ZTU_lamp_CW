/* Isolated control board only. No Zigbee, NV, OTA migration or relay drive. */
#define TS2_MS CLOCK_16M_SYS_TIMER_CLK_1MS
#include "ts2_keys.h"
#include "ts2_io.h"
static ts2_key_t bench_keys[2];

int main(void) {
    cpu_wakeup_init();
    clock_init(SYS_CLK_48M_Crystal);
    gpio_init(TRUE);
    ts2_io_init();
    ts2_log("BENCH PB1->PD7 PB5->PA0\r\n");
    ts2_log("RED PD7 LOW\r\n");
    u32 start=clock_time();
    u8 phase=0, previous=0;
    for (;;) {
        u32 now=clock_time();
        if (phase<3 && now-start>=500u*TS2_MS) {
            start=now;
            ++phase;
            if (phase==1) ts2_log("RED PA0 LOW\r\n");
            if (phase==2) ts2_log("BLUE PB6 HIGH\r\n");
            if (phase==3) ts2_log("KEY TEST\r\n");
        }
        u8 mask=ts2_read_keys();
        for (u8 i=0;i<2;++i) {
            /* Capture all gestures without performing network or mode changes. */
            u8 event=ts2_key_poll(&bench_keys[i],now,(mask>>i)&1,1);
            if (event) ts2_trace(i,event);
        }
        u8 stable=bench_keys[0].stable | (bench_keys[1].stable<<1);
        if ((stable^previous)&1) ts2_log(stable&1 ? "PB1 DOWN\r\n":"PB1 UP\r\n");
        if ((stable^previous)&2) ts2_log(stable&2 ? "PB5 DOWN\r\n":"PB5 UP\r\n");
        previous=stable;
        if (phase<3) ts2_lights(phase==0,phase==1,phase==2);
        else ts2_lights(stable&1,stable>>1,stable==3);
        ts2_flush();
    }
}
