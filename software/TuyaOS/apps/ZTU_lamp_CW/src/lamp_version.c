/** @file lamp_version.c
 * Адаптер 8-битных метаданных Tuya к штатному 32-битному OTA API Telink.
 * SDK не изменяется: --wrap перенаправляет его внешнюю ссылку при линковке.
 */
#include "app_config.h"
#include "tkl_zcl_ota.h"
#include "lamp_debug.h"

/** @brief Исходная функция SDK, разрешаемая GNU ld через --wrap.
 * @param app_ver Полная 32-битная версия; manuf_id/image_type — OTA identity.
 * @return Нет. @note Реализована в неизменённом Router TKL-архиве.
 */
extern VOID_T __real_tkl_ota_init(UINT_T app_ver, UINT16_T manuf_id, UINT16_T image_type);

/** @brief Передаёт версию сборки при единственной штатной инициализации OTA.
 * @param app_ver 8-битное значение, расширенное SDK; manuf_id/image_type — identity.
 * @return Нет. @note Не повторяет OTA init, не меняет callback, NV, слоты и протокол.
 * Basic/ApplicationVersion остаётся Tuya byte; OTA preamble и currentFileVersion
 * получают одно полное число через исходный API. Вызывается самим SDK.
 */
VOID_T __wrap_tkl_ota_init(UINT_T app_ver, UINT16_T manuf_id, UINT16_T image_type)
{
    if (manuf_id == APP_MANUFACTURE_ID && image_type == APP_IMAGE_TYPE) {
        app_ver = LAMP_OTA_FILE_VERSION;
    }
    LAMP_LOG("BOOT ota_file_version=%08x zigbee_sdk=%s", app_ver, LAMP_ZIGBEE_SDK_VERSION);
    __real_tkl_ota_init(app_ver, manuf_id, image_type);
}
