#ifdef SWITCH_DEBUG
#include "app_config.h"
#include "tal_network_mgr.h"
#include "tkl_network_manager.h"
#include "switch_debug.h"

/* Cooperative SDK callbacks only. Drain one item per idle pass, never
 * extend a relay pulse with synchronous software UART output. */
typedef struct { const char *format; int a, b; } TRACE_T;
static TRACE_T queue[16];
static unsigned head, count, lost;
static CONST CHAR_T *network_name(TAL_ZG_NWK_STATUS_E status)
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

void switch_trace(const char *format, int a, int b)
{
    /* The boot fallback may poll IDLE once per loop. */
    static int last_status = -1;
    if (!format && last_status == a) return;
    if (!format) last_status = a;
    if (count == 16) { ++lost; return; }
    queue[(head + count) % 16] = (TRACE_T){format, a, b};
    ++count;
}

static void address_info(void)
{
    static const char digits[] = "0123456789abcdef";
    UINT8_T mac[8] = {0};
    char ieee[17] = {0};
    int i;
    tkl_zg_mac_address_get(mac);
    for (i = 0; i < 8; ++i) {
        ieee[2*i] = digits[mac[7-i] >> 4];
        ieee[2*i+1] = digits[mac[7-i] & 15];
    }
    SWITCH_LOG("NET ieee=0x%s model=ZTU_Switch\r\n", ieee);
}

void switch_trace_service(void)
{
    static BOOL_T started;
    TRACE_T entry;
    if (!started) {
        started = TRUE;
        address_info();
        SWITCH_LOG("NET current=%s\r\n", network_name(tal_zg_nwk_status_get()));
    }
    if (lost) { SWITCH_LOG("TRACE dropped=%d\r\n", (int)lost); lost = 0; }
    if (!count) return;
    entry = queue[head];
    head = (head + 1) % 16;
    --count;
    if (entry.format) {
        SWITCH_LOG(entry.format, entry.a, entry.b);
    } else {
        SWITCH_LOG("NET event=%s\r\n", network_name(entry.a));
        if (entry.a == TAL_ZG_NWK_JOIN_OK || entry.a == TAL_ZG_NWK_REJOIN_OK ||
            entry.a == TAL_ZG_NWK_POWER_ON_ONLINE) {
            SWITCH_LOG("NET channel=%d pan=0x%x short=0x%x\r\n",
                       (int)tkl_zg_radio_channel_get(), (unsigned)tkl_zg_nwk_panid_get(),
                       (unsigned)tkl_zg_nwk_address_get());
        }
    }
}
#endif
