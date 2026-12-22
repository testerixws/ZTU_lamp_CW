#ifndef SWITCH_DETACHED_H
#define SWITCH_DETACHED_H
#include "button.h"
VOID_T report_mode(BOOL_T detached);
VOID_T binding_send(UINT8_T command);
VOID_T button_send_event(BUTTON_EVENT_E event, BOOL_T detached);
BOOL_T detached_error(UINT32_T now);
#endif
