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
    return 0;
}
