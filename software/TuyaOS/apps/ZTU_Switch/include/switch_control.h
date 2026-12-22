#ifndef ZTU_SWITCH_CONTROL_H
#define ZTU_SWITCH_CONTROL_H

#include "tuya_cloud_types.h"

BOOL_T switch_identifying(UINT32_T now_ms);
BOOL_T switch_set_mode(BOOL_T enabled);
BOOL_T switch_detached(VOID_T);
BOOL_T switch_state(VOID_T);
VOID_T switch_click(VOID_T);
BOOL_T switch_led_state(BOOL_T on);
VOID_T switch_control_start(VOID_T);
VOID_T switch_control_service(UINT32_T now_ms);

#endif
