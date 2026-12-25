#pragma once
/* TS0002 control PCB, provisional net map. No GPIO initialization here.
 * Names follow the schematic, not the physical left/right order.
 * Do not assume that pins on the same row belong to the same channel.
 */
#define TS2_KEY_SW2       GPIO_PB1  /* U1.6, active low */
#define TS2_KEY_SW3       GPIO_PB5  /* U1.15, active low */
#define TS2_LIGHT_Q1      GPIO_PB6  /* U1.16 -> 10k -> Q1 base, blue, active high */
#define TS2_LED_D7        GPIO_PD7  /* U1.2, red, active low */
#define TS2_LED_A0        GPIO_PA0  /* U1.3, red, active low */
#define TS2_RELAY_Q2      GPIO_PC4  /* U1.24 -> Q2 -> H2.1 */
#define TS2_RELAY_Q6      GPIO_PC0  /* U1.20 -> Q6 -> H2.5 */
#define TS2_UART_TX       GPIO_PC2  /* U1.22 */
#define TS2_UART_RX       GPIO_PC3  /* U1.23 */
/* PC1/Q4, PB4 and PA1 are unused options. Reserve PA7 for SWS. */
#if defined(TS2_GPIO_PROBE) && (!defined(TS2_BENCH) || !TS2_BENCH)
#error PC4/PC0 probe requires the isolated bench
#endif
#if defined(TS2_ENABLE_OUTPUTS) && TS2_ENABLE_OUTPUTS
#error Verify power board connections, keys and LED polarity before enabling outputs
#endif
