#include <assert.h>
#include <string.h>

#include "commissioning.h"
#include "tal_network_mgr.h"
#include "tal_network_recovery.h"

static TAL_ZG_NWK_STATUS_E status = TAL_ZG_NWK_IDLE;
static BOOL_T recoverable;
static BOOL_T recovery_disabled;
static BOOL_T clear_fails;
static BOOL_T join_refused;
static BOOL_T old_network;
static unsigned joins;
static unsigned clears;

TAL_ZG_NWK_STATUS_E tal_zg_nwk_status_get(VOID_T)
{
    return status;
}

VOID_T tal_zg_nwk_recovery_disable(BOOL_T disable)
{
    recovery_disabled = disable;
}

BOOL_T tal_zg_nwk_recovery_is_available(VOID_T)
{
    return recoverable && !recovery_disabled;
}

BOOL_T tal_zg_nwk_recovery_info_clear(VOID_T)
{
    assert(recovery_disabled);
    clears++;
    if (clear_fails) return FALSE;
    recoverable = FALSE;
    return TRUE;
}

BOOL_T tal_zg_join_start(UINT_T timeout_ms)
{
    assert(timeout_ms == 180000);
    assert(commissioning_is_joining());
    if (old_network) assert(recovery_disabled && !recoverable && clears == 1);
    joins++;
    if (join_refused) return FALSE;
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_LOCAL_LEAVE);
    assert(commissioning_is_joining());
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_JOIN_START);
    return TRUE;
}

static void check_first_boot(void)
{
    commissioning_service();
    assert(!joins && !commissioning_is_joining());
    status = TAL_ZG_NWK_POWER_ON_LEAVE;
    commissioning_service();
    assert(joins == 1 && commissioning_is_joining() && !clears);
    commissioning_request_reset();
    commissioning_service();
    assert(joins == 1 && !clears);
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_JOIN_TIMEOUT);
    commissioning_service();
    assert(joins == 1 && !commissioning_is_joining());
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_POWER_ON_LEAVE);
    commissioning_service();
    assert(joins == 1);
}

static void check_existing_network(void)
{
    old_network = TRUE;
    recoverable = TRUE;
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_POWER_ON_ONLINE);
    commissioning_service();
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_LOST);
    commissioning_service();
    assert(!joins && !clears && !commissioning_is_joining());
    tal_zg_nwk_status_changed_callback(TAL_ZG_NWK_REJOIN_OK);
    commissioning_request_reset();
    commissioning_service();
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (strcmp(argv[1], "first") == 0) {
        check_first_boot();
    } else if (strcmp(argv[1], "recovery") == 0) {
        status = TAL_ZG_NWK_POWER_ON_LEAVE;
        recoverable = TRUE;
        commissioning_service();
        assert(!joins && !clears && !commissioning_is_joining());
    } else {
        clear_fails = strcmp(argv[1], "clear-fails") == 0;
        join_refused = strcmp(argv[1], "join-refused") == 0;
        check_existing_network();
        if (clear_fails) {
            assert(!joins && clears == 1 && recoverable);
        } else {
            assert(joins == 1 && clears == 1 && !recoverable);
            assert(commissioning_is_joining() == !join_refused);
            if (!join_refused) {
                assert(recovery_disabled);
                tal_zg_nwk_status_changed_callback(strcmp(argv[1], "reset-timeout") == 0 ?
                                                   TAL_ZG_NWK_JOIN_TIMEOUT : TAL_ZG_NWK_JOIN_OK);
                commissioning_service();
            }
        }
        assert(!commissioning_is_joining() && !recovery_disabled);
    }
    return 0;
}
