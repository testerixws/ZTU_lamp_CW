#include "tal_firmware_cfg.h"
#include "tuya_iot_config.h"
#include "version_generated.h"
#include "switch_debug.h"

OPERATE_RET tuya_app_firmware_config(VOID_T)
{
    TAL_FW_INIT_T config = {
        .name = "ZTU_Switch",
        .model_id = "ZTU_Switch",
        .manu_name = "DIY",
        .capacity = "_TZ3000_",
        .product_id = "local_sw",
        .product_type = "TS0001",
        .fw_version = SWITCH_BASIC_VERSION,
        .manu_id = SWITCH_OTA_MANUFACTURER,
        .image_type = SWITCH_OTA_IMAGE_TYPE,
    };
    OPERATE_RET ret = tal_firmware_info_init(&config);
    SWITCH_LOG("BOOT tal_firmware_info_init=%d\r\n", (int)ret);
    return ret;
}

OPERATE_RET tuya_sdk_information_config(VOID_T)
{
    OPERATE_RET ret = tal_tuyaos_info_init(IOT_SDK_VER, "0.0.0", KERNEL_VERSION);
    SWITCH_LOG("BOOT tal_tuyaos_info_init=%d\r\n", (int)ret);
    return ret;
}
