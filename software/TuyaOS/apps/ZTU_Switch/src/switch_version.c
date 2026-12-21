#include "tkl_zcl_ota.h"
#include "version_generated.h"

extern VOID_T __real_tkl_ota_init(UINT_T app_ver, UINT16_T manufacturer, UINT16_T image_type);

VOID_T __wrap_tkl_ota_init(UINT_T app_ver, UINT16_T manufacturer, UINT16_T image_type)
{
    if (manufacturer == SWITCH_OTA_MANUFACTURER && image_type == SWITCH_OTA_IMAGE_TYPE) {
        app_ver = SWITCH_OTA_FILE_VERSION;
    }
    __real_tkl_ota_init(app_ver, manufacturer, image_type);
}
