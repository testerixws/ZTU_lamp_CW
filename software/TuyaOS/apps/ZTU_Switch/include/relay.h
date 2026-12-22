#ifndef ZTU_SWITCH_RELAY_H
#define ZTU_SWITCH_RELAY_H

#include "tuya_cloud_types.h"

/* Call init early, then start and service from the cooperative SDK context. */
OPERATE_RET relay_init(VOID_T);
OPERATE_RET relay_start(VOID_T);
OPERATE_RET relay_service(VOID_T);
BOOL_T relay_set_detached(BOOL_T enabled, BOOL_T state);
BOOL_T relay_transition_pending(VOID_T);
BOOL_T relay_request(BOOL_T on);
BOOL_T relay_toggle(VOID_T);
BOOL_T relay_get_state(BOOL_T *on);
BOOL_T relay_is_on(VOID_T);
BOOL_T relay_is_pulsing(VOID_T);

#endif
