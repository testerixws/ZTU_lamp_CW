#include "tkl_zcl_ota.h"
#include "tal_zcl_ota.h"
#include "version_generated.h"
#include "switch_debug.h"

extern VOID_T __real_tkl_ota_init(UINT_T app_ver, UINT16_T manufacturer, UINT16_T image_type);

VOID_T __wrap_tkl_ota_init(UINT_T app_ver, UINT16_T manufacturer, UINT16_T image_type)
{
    if (manufacturer == SWITCH_OTA_MANUFACTURER && image_type == SWITCH_OTA_IMAGE_TYPE) {
        app_ver = SWITCH_OTA_FILE_VERSION;
    }
    SWITCH_LOG("BOOT OTA manufacturer=0x%x type=0x%x version=0x%x\r\n",
               (unsigned)manufacturer, (unsigned)image_type, (unsigned)app_ver);
    __real_tkl_ota_init(app_ver, manufacturer, image_type);
    SWITCH_LOG("BOOT OTA initialized\r\n");
}

#ifdef SWITCH_DEBUG
/* These events describe the next download initiated on this running build.
 * Defer software UART output to the main loop, outside any relay pulse. */
VOID_T tal_zg_ota_start_callback(UINT_T image_size, VOID_T *argv)
{
    (void)argv;
    SWITCH_TRACE("OTA start bytes=%d\r\n", image_size, 0);
}

VOID_T tal_zg_ota_end_callback(UINT8_T result)
{
    SWITCH_TRACE("OTA end result=%d\r\n", result, 0);
}
#endif
