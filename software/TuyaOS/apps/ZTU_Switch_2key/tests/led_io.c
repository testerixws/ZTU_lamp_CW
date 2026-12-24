/* Exercise the real GPIO adapter with a fake board. */
enum {GPIO_PD7, GPIO_PA0, GPIO_PB6, GPIO_PC4, GPIO_PC0, GPIO_PB1, GPIO_PB5};
static u8 levels[7], output_mask;
static void gpio_write(unsigned pin, unsigned value) { levels[pin] = value; }
static void gpio_output_init(unsigned pin, unsigned value) {
    output_mask |= 1u << pin;
    gpio_write(pin,value);
}
#define gpio_input_init(pin,pull) ((void)0)
#define gpio_read(pin) levels[pin]
#define uart_gpio_set(...) ((void)0)
#define uart_reset() ((void)0)
#define uart_init_baudrate(...) ((void)0)
#define uart_dma_enable(...) ((void)0)
#define uart_irq_enable(...) ((void)0)
#define reg_uart_buf_cnt 0
#define FLD_UART_TX_BUF_CNT 0xf0
static u8 tx[4];
#define reg_uart_data_buf(i) tx[i]
#include "ts2_io.h"
#include "ts2_bench_channels.h"
static void sample_keys(u32 ms,u8 mask) {
    levels[GPIO_PB1]=!(mask&1);
    levels[GPIO_PB5]=!(mask&2);
    bench_step(ms*TS2_MS);
    bench_step((ms+25)*TS2_MS);
}
__declspec(dllexport) int io_test(void) {
    ts2_io_init();
    CHECK(output_mask==7 && levels[GPIO_PD7] && levels[GPIO_PA0] && !levels[GPIO_PB6]);
    for(unsigned mask=0;mask<8;mask++) {
        levels[GPIO_PB1]=!(mask&1);
        levels[GPIO_PB5]=!(mask&2);
        CHECK(ts2_read_keys()==(mask&3));
        ts2_lights(mask&1,(mask>>1)&1,mask>>2);
        CHECK(levels[GPIO_PD7]==!(mask&1) && levels[GPIO_PA0]==!(mask&2));
        CHECK(levels[GPIO_PB6]==(mask>>2) && !levels[GPIO_PC4] && !levels[GPIO_PC0]);
    }
    ts2_trace(0,TS2_MODE);
    ts2_flush();
    sample_keys(0,0);
    CHECK(levels[GPIO_PB6] && levels[GPIO_PD7] && levels[GPIO_PA0]);
    sample_keys(100,3);
    sample_keys(200,0);
    CHECK(levels[GPIO_PB6] && levels[GPIO_PD7] && levels[GPIO_PA0]);
    bench_step(379u*TS2_MS);
    CHECK(levels[GPIO_PB6] && levels[GPIO_PD7] && levels[GPIO_PA0]);
    bench_step(380u*TS2_MS);
    CHECK(!levels[GPIO_PB6] && !levels[GPIO_PD7] && !levels[GPIO_PA0]);
    sample_keys(600,1);
    sample_keys(700,0);
    sample_keys(1050,0);
    CHECK(levels[GPIO_PD7] && !levels[GPIO_PA0] && !levels[GPIO_PB6]);
    /* A normal burst never changes either LED, even between clicks. */
    for (unsigned ms=1100;ms<1900;ms+=200) {
        sample_keys(ms,3);
        sample_keys(ms+100,0);
        CHECK(levels[GPIO_PD7] && !levels[GPIO_PA0] && !levels[GPIO_PB6]);
    }
    sample_keys(2200,0);
    CHECK(!bench_ch[0].on && bench_ch[1].on);
    sample_keys(2500,1);
    sample_keys(6500,0);
    CHECK(bench_ch[0].detached && bench_ch[0].relay && !bench_ch[0].on);
    CHECK(!bench_ch[1].detached && bench_ch[1].on);
    sample_keys(6700,2);
    CHECK(!levels[GPIO_PD7]);
    sample_keys(6800,0);
    sample_keys(7150,0);
    CHECK(levels[GPIO_PA0] && levels[GPIO_PB6] && confirming[0]);
    unsigned pulses=0, lit=0, count=0;
    for (unsigned ms=0;ms<=2530;ms++) {
        unsigned red=bench_red(0,started[0]+ms*TS2_MS);
        pulses+=red && !lit;
        count+=red;
        lit=red;
    }
    CHECK(pulses==6 && count==1480 && !confirming[0]);
    sample_keys(9100,1);
    sample_keys(9200,0);
    sample_keys(9300,1);
    sample_keys(9400,0);
    sample_keys(9800,0);
    CHECK(!bench_ch[0].on && bench_ch[0].relay);
    sample_keys(9900,1);
    sample_keys(10000,0);
    CHECK(!bench_ch[0].on);
    sample_keys(10400,0);
    CHECK(bench_ch[0].on && !bench_ch[1].on);
    sample_keys(10500,3);
    sample_keys(16500,0);
    CHECK(!bench_ch[0].detached && bench_ch[1].detached);
    CHECK(bench_ch[0].on && !bench_ch[1].on && confirming[0] && confirming[1]);
    CHECK(output_mask==7 && !levels[GPIO_PC4] && !levels[GPIO_PC0]);
    return 0;
}
