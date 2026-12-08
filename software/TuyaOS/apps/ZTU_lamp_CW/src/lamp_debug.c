/** @file lamp_debug.c Текстовые имена и снимок сети; целиком исключён из Release. */
#include "lamp.h"
#include "lamp_debug.h"
#if defined(LAMP_DEBUG) && LAMP_DEBUG
/** @brief Имя события SDK для UART.
 * @param status Значение из реального tal_network_mgr.h.
 * @return Статическая строка; неизвестное значение безопасно отображается UNKNOWN.
 * @note Вызывается сетевым callback и heartbeat; состояния не меняет.
 */
CONST CHAR_T *lamp_network_name(TAL_ZG_NWK_STATUS_E status)
{
    switch (status) {
#define STATUS(name) case TAL_ZG_NWK_##name: return #name
    STATUS(IDLE); STATUS(POWER_ON_LEAVE); STATUS(POWER_ON_ONLINE);
    STATUS(JOIN_START); STATUS(JOIN_TIMEOUT); STATUS(JOIN_OK);
    STATUS(LOST); STATUS(REJOIN_OK); STATUS(REMOTE_LEAVE); STATUS(LOCAL_LEAVE);
    STATUS(MF_TEST_LEAVE); STATUS(ZLL_JOINED); STATUS(ZLL_LEAVE);
    STATUS(OUT_OF_BAND_JOIN_FAIL);
#undef STATUS
    default: return "UNKNOWN";
    }
}
/** @brief Печатает адреса после JOIN_OK/REJOIN_OK/POWER_ON_ONLINE.
 * @return Нет. Параметров нет; читает SDK, сеть и Flash не меняет.
 * @note IEEE/ExtPAN отображаются старшим байтом вперёд (массив SDK little endian).
 * Ключи сети и индивидуальные секреты не выводятся.
 */
VOID_T lamp_debug_network_info(VOID_T)
{
    UINT8_T ieee[8], pan[8];
    tkl_zg_mac_address_get(ieee);
    tkl_zg_nwk_extend_panid_get(pan);
    LAMP_LOG("NETWORK connected pan=%04x short=%04x channel=%u",
             tkl_zg_nwk_panid_get(), tkl_zg_nwk_address_get(), tkl_zg_radio_channel_get());
    LAMP_LOG("NETWORK extpan=%02x%02x%02x%02x%02x%02x%02x%02x",
             pan[7],pan[6],pan[5],pan[4],pan[3],pan[2],pan[1],pan[0]);
    LAMP_LOG("NETWORK ieee=%02x%02x%02x%02x%02x%02x%02x%02x",
             ieee[7],ieee[6],ieee[5],ieee[4],ieee[3],ieee[2],ieee[1],ieee[0]);
}
#endif
