#include "lamp.h"
#include "lamp_debug.h"
#include "app_config.h"
#include "tuya_iot_config.h"
#include "tal_firmware_cfg.h"

/** @brief Передаёт SDK метаданные Basic/OTA без изменения идентификаторов продукта.
 * @param Нет.
 * @return Результат tal_firmware_info_init.
 * @note Инициализирует метаданные SDK; tkl_init_first вызывает после tuya_init_first и перед tuya_init_second.
 */
OPERATE_RET tuya_app_firmware_config(VOID_T)
{
    /* Keep the standard ZCL identity. The SDK requires nonempty metadata even
     * for a local HA application. "localcct" is an unregistered identifier;
     * these fields do not authorize the module or replace its ECC signature. */
    TAL_FW_INIT_T config = {
        .name = LAMP_MODEL,
        .model_id = LAMP_MODEL,
        .manu_name = LAMP_MANUFACTURER,
        .capacity = "_TZ3000_",
        .product_id = "localcct",
        .product_type = "TS0502B",
        .fw_version = FW_VERSION_HEX,
        .manu_id = APP_MANUFACTURE_ID,
        .image_type = APP_IMAGE_TYPE,
    };
    OPERATE_RET ret = tal_firmware_info_init(&config);
    LAMP_LOG("BOOT identity manufacturer=%s model=%s pid=%s", LAMP_MANUFACTURER, LAMP_MODEL, config.product_id);
    LAMP_LOG("BOOT version_hex=%02x ota_manufacturer=%04x image_type=%04x", FW_VERSION_HEX, APP_MANUFACTURE_ID, APP_IMAGE_TYPE);
    LAMP_RESULT("tal_firmware_info_init", ret);
    return ret;
}

/** @brief Регистрирует версии TuyaOS и ядра для диагностики SDK.
 * @param Нет.
 * @return Результат tal_tuyaos_info_init.
 * @note Меняет служебные данные SDK; вызывается tkl_init_first после firmware_config.
 */
OPERATE_RET tuya_sdk_information_config(VOID_T)
{
    OPERATE_RET ret = tal_tuyaos_info_init(IOT_SDK_VER, "0.0.0", KERNEL_VERSION);
    LAMP_LOG("BOOT SDK=%s kernel=%s", IOT_SDK_VER, KERNEL_VERSION);
    LAMP_RESULT("tal_tuyaos_info_init", ret);
    return ret;
}
