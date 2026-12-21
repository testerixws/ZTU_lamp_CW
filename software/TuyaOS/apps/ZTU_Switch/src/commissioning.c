#include "app_config.h"
#include "switch_debug.h"
#include "commissioning.h"
#include "tal_network_mgr.h"
#include "tal_network_recovery.h"

static BOOL_T boot_seen;
static BOOL_T initial_join_pending;
static BOOL_T reset_pending;
static BOOL_T joining;
static BOOL_T recovery_disabled;
static BOOL_T restore_recovery_pending;

VOID_T tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_STATUS_E status)
{
    SWITCH_TRACE(NULL, status, 0);
    switch (status) {
    case TAL_ZG_NWK_POWER_ON_LEAVE:
        if (!boot_seen) {
            boot_seen = TRUE;
            initial_join_pending = TRUE;
        }
        break;
    case TAL_ZG_NWK_JOIN_START:
        joining = TRUE;
        initial_join_pending = FALSE;
        boot_seen = TRUE;
        break;
    case TAL_ZG_NWK_POWER_ON_ONLINE:
    case TAL_ZG_NWK_JOIN_OK:
    case TAL_ZG_NWK_JOIN_TIMEOUT:
    case TAL_ZG_NWK_LOST:
    case TAL_ZG_NWK_REJOIN_OK:
    case TAL_ZG_NWK_REMOTE_LEAVE:
    case TAL_ZG_NWK_MF_TEST_LEAVE:
    case TAL_ZG_NWK_ZLL_JOINED:
    case TAL_ZG_NWK_ZLL_LEAVE:
    case TAL_ZG_NWK_OUT_OF_BAND_JOIN_FAIL:
        joining = FALSE;
        initial_join_pending = FALSE;
        boot_seen = TRUE;
        restore_recovery_pending = recovery_disabled;
        break;
    default:
        /* join_start emits LOCAL_LEAVE before JOIN_START. */
        break;
    }
}

VOID_T commissioning_request_reset(VOID_T)
{
    if (!joining) reset_pending = TRUE;
}

static BOOL_T clear_previous_recovery(VOID_T)
{
    BOOL_T cleared;
    tal_zg_nwk_recovery_disable(TRUE);
    cleared = tal_zg_nwk_recovery_info_clear();
    tal_zg_nwk_recovery_disable(FALSE);
    if (!cleared || tal_zg_nwk_recovery_is_available()) return FALSE;
    /* Local leave must not save a new recovery record for the old network. */
    tal_zg_nwk_recovery_disable(TRUE);
    recovery_disabled = TRUE;
    return TRUE;
}

VOID_T commissioning_service(VOID_T)
{
    BOOL_T reset;
    if (restore_recovery_pending) {
        restore_recovery_pending = FALSE;
        recovery_disabled = FALSE;
        tal_zg_nwk_recovery_disable(FALSE);
    }
    if (!boot_seen) {
        tal_zg_nwk_status_changed_callback(tal_zg_nwk_status_get());
    }
    if (joining || (!reset_pending && !initial_join_pending)) return;

    reset = reset_pending;
    reset_pending = FALSE;
    initial_join_pending = FALSE;
    if (reset ? !clear_previous_recovery() : tal_zg_nwk_recovery_is_available()) {
        SWITCH_LOG("NET join skipped recovery reset=%d\r\n", (int)reset);
        return;
    }
    SWITCH_LOG("NET request reset=%d timeout_ms=%d\r\n", (int)reset, SWITCH_JOIN_TIMEOUT_MS);

    /* Callbacks can arrive synchronously from the SDK. */
    joining = TRUE;
    if (!tal_zg_join_start(SWITCH_JOIN_TIMEOUT_MS)) {
        SWITCH_LOG("NET request refused\r\n");
        joining = FALSE;
        if (recovery_disabled) {
            recovery_disabled = FALSE;
            restore_recovery_pending = FALSE;
            tal_zg_nwk_recovery_disable(FALSE);
        }
    }
}

BOOL_T commissioning_is_joining(VOID_T)
{
    return joining;
}
