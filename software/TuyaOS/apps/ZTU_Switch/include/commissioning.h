#ifndef ZTU_SWITCH_COMMISSIONING_H
#define ZTU_SWITCH_COMMISSIONING_H

#include "tuya_cloud_types.h"

VOID_T commissioning_request_reset(VOID_T);
VOID_T commissioning_service(VOID_T);
BOOL_T commissioning_is_joining(VOID_T);

#endif
