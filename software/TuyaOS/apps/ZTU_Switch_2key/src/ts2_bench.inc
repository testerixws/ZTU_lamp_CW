/* Isolated control board only. No Zigbee, NV, OTA migration or relay drive. */
#define TS2_MS CLOCK_16M_SYS_TIMER_CLK_1MS
#include "ts2_keys.h"
#include "ts2_io.h"
#include "ts2_bench_channels.h"
#include "ts2_bench_diag.h"

int main(void) {
    cpu_wakeup_init();
    clock_init(SYS_CLK_48M_Crystal);
    gpio_init(TRUE);
    ts2_io_init();
    bench_watch(clock_time(),1);
    bench_flash_probe();
    ts2_log("BENCH PB1->PD7 PB5->PA0\r\n");
    ts2_log("RED PD7 LOW\r\n");
    u32 start=clock_time();
    u8 phase=0;
    for (;;) {
        u32 now=clock_time();
        bench_watch(now,0);
        if (phase<3 && now-start>=500u*TS2_MS) {
            start=now;
            ++phase;
            if (phase==1) ts2_log("RED PA0 LOW\r\n");
            if (phase==2) ts2_log("BLUE PB6 HIGH\r\n");
            if (phase==3) {
                ts2_log("CHANNEL TEST\r\n");
                bench_report(0);
                bench_report(1);
                bench_watch(now,1);
            }
        }
        if (phase<3) ts2_lights(phase==0,phase==1,phase==2);
        else bench_step(now);
        ts2_flush();
    }
}
