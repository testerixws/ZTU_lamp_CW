#pragma once
#include "ts2_board.h"
#include "uart.h"

/* Hardware TX on PC2. Bound work per poll even when the UART stalls. */
static u8 tx_buf[256], tx_read, tx_write, tx_index;
static void ts2_log(const char *s) {
    while (*s && (u8)(tx_write + 1) != tx_read) tx_buf[tx_write++] = *s++;
}
static void ts2_flush(void) {
    for (unsigned n=0; n<4 && tx_read!=tx_write; ++n) {
        if ((reg_uart_buf_cnt & FLD_UART_TX_BUF_CNT) >= 0x40) break;
        reg_uart_data_buf(tx_index) = tx_buf[tx_read++];
        tx_index = (tx_index+1)&3;
    }
}
static void ts2_io_init(void) {
    gpio_input_init(TS2_RELAY_Q2, PM_PIN_PULLDOWN_100K);
    gpio_input_init(TS2_RELAY_Q6, PM_PIN_PULLDOWN_100K);
#ifdef TS2_DRIVE_PC4_PC0
    /* Both pins are inputs with pulldowns. Preload LOW before output enable. */
    gpio_output_init(TS2_RELAY_Q2, 0);
    gpio_output_init(TS2_RELAY_Q6, 0);
#endif
    gpio_input_init(TS2_KEY_SW2, PM_PIN_PULLUP_10K);
    gpio_input_init(TS2_KEY_SW3, PM_PIN_PULLUP_10K);
    gpio_output_init(TS2_LED_D7, 1);
    gpio_output_init(TS2_LED_A0, 1);
    gpio_output_init(TS2_LIGHT_Q1, 0);
    uart_gpio_set(UART_TX_PC2, UART_RX_PC3);
    uart_reset();
    uart_init_baudrate(115200, CLOCK_SYS_CLOCK_HZ, PARITY_NONE, STOP_BIT_ONE);
    uart_dma_enable(0,0);
    uart_irq_enable(0,0);
    tx_index=tx_read=tx_write=0;
#ifdef TS2_GPIO_PROBE
    ts2_log("TS2 0.2.0 GPIO PROBE PC4 PC0 NO POWER BOARD\r\n");
#elif defined(TS2_BENCH)
    ts2_log("TS2 0.2.0 RELAYS DISABLED\r\n");
#else
    ts2_log("TS2 0.2.0 ZIGBEE PC4 PC0 LOW\r\n");
#endif
}
static u8 ts2_read_keys(void) {
    return (!gpio_read(TS2_KEY_SW2)) | ((!gpio_read(TS2_KEY_SW3))<<1);
}
static void ts2_lights(u8 a,u8 b,u8 q1) {
    gpio_write(TS2_LED_D7,!a);
    gpio_write(TS2_LED_A0,!b);
    gpio_write(TS2_LIGHT_Q1,q1);
}
static void ts2_trace(u8 channel,u8 event) {
    static const char *const labels[]={"","double","triple","long","single","mode",
#ifdef TS2_BENCH
        "reset simulated"
#else
        "network reset"
#endif
    };
    ts2_log(channel ? "SW3 PB5 " : "SW2 PB1 ");
    ts2_log(labels[event]);
    ts2_log("\r\n");
}
