#ifndef ZTU_LAMP_CONFIG_H
#define ZTU_LAMP_CONFIG_H

#include "tkl_platform_types.h"

/* Текущий выпуск: источник версии для build.py/build.ps1.
 * -NewRelease повышает номер; -Version задаёт его явно.
 * Сборка обновляет строку только после успешной проверки выходных файлов. */
#define LAMP_RELEASE_VERSION "1.0.10"

/* Постоянная ZCL-идентичность и выводы платы; не зависят от Debug. */
#define LAMP_ENDPOINT 1
#if defined(LAMP_TARGET_ZTU) && defined(LAMP_TARGET_ZT3L)
#error "Select only one hardware module"
#endif
#if defined(LAMP_TARGET_ZT3L)
#define LAMP_MODEL "ZT3L_lamp_CW"
#else /* ZTU is the default, also for existing host-test callers. */
#define LAMP_MODEL "ZTU_lamp_CW"
#endif
#define LAMP_MANUFACTURER "DIY"
#define LAMP_PWM_COLD_PIN APP_GPIO_PC2 /* ZTU pin 8 / ZT3L pin 7 -> PWM_2 / DIM2 / CW */
#define LAMP_PWM_WARM_PIN APP_GPIO_PC3 /* ZTU pin 9 / ZT3L pin 6 -> PWM_1 / DIM1 / WW */
/* диагностическая 1.0.9 для ZTU. Частота PWM изменена с 4 кГц на 3,125 кГц при том же расчёте яркости и цветовой температуры */
#define LAMP_PWM_FREQUENCY_HZ 3125
/* Температура в mired = 1000000/K; середина кривой строго 300. */
#define LAMP_CCT_MIN 200
#define LAMP_CCT_MAX 400
#define LAMP_CCT_DEFAULT 300
#define LAMP_LEVEL_DEFAULT 50
/* Стандартные ZCL startup-атрибуты (tuya_zigbee_attribute.h, ZCL §3.8/§5.2).
 * Специальное previous хранится отдельно от фактического OnOff/CCT в KV=2. */
#define LAMP_ATTR_STARTUP_ONOFF 0x4003
#define LAMP_ATTR_STARTUP_CCT 0x4010
#define LAMP_STARTUP_PREVIOUS_ONOFF 0xFF
#define LAMP_STARTUP_PREVIOUS_CCT 0xFFFF
/* Пять POWERON/BROWNOUT подряд. Окно от lamp_start включает время,
 * пока модуль продолжает работать от конденсаторов после отключения сети. */
#define LAMP_POWER_CYCLE_COUNT 5
#define LAMP_POWER_CYCLE_WINDOW_MS 15000
#define LAMP_SAVE_DELAY_MS 5000
/* Только одна commissioning-попытка за запуск без сети; единицы SDK — мс. */
#define LAMP_JOIN_TIMEOUT_MS 180000
#define LAMP_TICK_MS 50

#endif
