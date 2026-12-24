#ifndef ZTU_SWITCH_LED_H
#define ZTU_SWITCH_LED_H

#include "tuya_cloud_types.h"

OPERATE_RET led_init(VOID_T);
OPERATE_RET led_set(BOOL_T on);

BOOL_T led_mode_pattern(UINT32_T elapsed, BOOL_T reset, BOOL_T *on);
#endif
