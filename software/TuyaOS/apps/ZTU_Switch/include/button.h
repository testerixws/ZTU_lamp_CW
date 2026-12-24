#ifndef ZTU_SWITCH_BUTTON_H
#define ZTU_SWITCH_BUTTON_H

#include "tuya_cloud_types.h"

typedef enum {
    BUTTON_NONE,
    BUTTON_SHORT,
    BUTTON_HOLD,
    BUTTON_DOUBLE,
    BUTTON_TRIPLE,
    BUTTON_LONG,
    BUTTON_MODE,
} BUTTON_EVENT_E;

VOID_T button_set_detached(BOOL_T enabled);
OPERATE_RET button_init(VOID_T);
UINT32_T button_signal_start(VOID_T);
UINT8_T button_hold_stage(VOID_T);
BUTTON_EVENT_E button_poll(UINT32_T now_ms);

#endif
