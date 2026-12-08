#ifndef ZTU_LAMP_H
#define ZTU_LAMP_H

#include "lamp_config.h"
#include "tal_data_receive.h"
#include "tal_network_mgr.h"

/** @file lamp.h
 * Контракт приложения: init_first -> early_init, init_second -> register,
 * init_last -> start; далее tick по таймеру и сетевые/ZCL callback SDK.
 * Все функции вызываются из кооперативного контекста, не из ISR.
 * Подробные параметры, коды результата и побочные эффекты описаны в .c.
 */
OPERATE_RET lamp_early_init(VOID_T);
OPERATE_RET lamp_register(VOID_T);
OPERATE_RET lamp_start(VOID_T);
VOID_T lamp_tick(VOID_T);
VOID_T lamp_network_status(TAL_ZG_NWK_STATUS_E status);
VOID_T lamp_attributes_invalidate(VOID_T);
TAL_MSG_RET_E lamp_command(TAL_ZCL_MSG_T *msg);
TAL_WRITE_RET_E lamp_startup_validate(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec);
TAL_WRITE_RET_E lamp_startup_written(UINT8_T ep, UINT16_T cluster, TAL_ATTR_REC_T *rec);

#endif
