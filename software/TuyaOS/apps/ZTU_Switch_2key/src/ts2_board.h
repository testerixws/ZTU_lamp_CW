#pragma once
/* Tentative only. Neither pin configuration nor relay drive is implemented. */
#define TS2_KEY1 GPIO_PB1
#define TS2_KEY2 GPIO_PD2
#define TS2_LED1 GPIO_PB4
#define TS2_LED2 GPIO_PB5
#define TS2_RELAY1 GPIO_PC2
#define TS2_RELAY2 GPIO_PC3
#if defined(TS2_ENABLE_OUTPUTS) && TS2_ENABLE_OUTPUTS
#error Confirm relay topology and polarity before implementing hardware drivers
#endif
