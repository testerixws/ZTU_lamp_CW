#ifndef ZTU_SWITCH_CONTROL_H
#define ZTU_SWITCH_CONTROL_H

#include "tuya_cloud_types.h"

BOOL_T switch_led_state(BOOL_T on);
VOID_T switch_control_start(VOID_T);
VOID_T switch_control_service(UINT32_T now_ms);

#endif
