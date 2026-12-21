#ifndef ZTU_SWITCH_BUTTON_H
#define ZTU_SWITCH_BUTTON_H

#include "tuya_cloud_types.h"

typedef enum {
    BUTTON_NONE,
    BUTTON_SHORT,
    BUTTON_HOLD,
} BUTTON_EVENT_E;

OPERATE_RET button_init(VOID_T);
BUTTON_EVENT_E button_poll(UINT32_T now_ms);

#endif
