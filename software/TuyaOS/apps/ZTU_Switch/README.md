# ZTU_Switch

Одноклавишный Zigbee-выключатель для Tuya ZTU (Telink TLSR8258) с бистабильным реле. В обычном режиме кнопка и Zigbee On/Off управляют реле. В Detached / Smart Bulb Mode реле постоянно подаёт питание на лампы `ZTU_lamp_CW`, а кнопка посылает Zigbee Toggle непосредственно привязанному устройству или группе.

Фактический каталог проекта находится под `D:/Develop/Tuya/Projects/Lamp_CW_ZTU/software/TuyaOS/apps/`. Среда разработки — VS Code и Tuya Wind IDE.

## v0.1.0

При инициализации драйвер переводит PC3 и PD7 в LOW. Первый импульс устанавливает состояние, выбранное настройкой восстановления питания. Драйвер запускает одноразовый таймер на 50 мс перед включением канала. Следующий импульс возможен после снятия обоих выходов. При ошибке GPIO или таймера драйвер блокирует новые импульсы и повторяет попытку снять оба выхода. Реальную длительность импульса и поведение GPIO при сбросе предстоит измерить на плате.

Короткое нажатие переключает реле после отпускания. Антидребезг составляет 25 мс. Удержание 10 секунд запускает смену сети один раз за нажатие. Отпускание после удержания от 1,5 до 10 секунд оставляет реле в прежнем состоянии. Кнопка, зажатая при включении питания, начинает обрабатываться после устойчивого отпускания.

### Присоединение к Zigbee

- При первом старте без сети и без записи восстановления приложение один раз открывает поиск сети на 180 секунд. LED мигает с интервалами 250 мс включён и 250 мс выключен.
- На устройстве из другой сети удерживайте кнопку 10 секунд при открытом присоединении на целевом координаторе. Приложение очищает запись восстановления старой сети, затем запускает штатный TAL Join, который выполняет Local Leave и начинает новый поиск. Чтобы выключатель выбрал целевую сеть, закройте присоединение на старом координаторе.
- При штатном старте с сохранённой сетью и при временной потере связи сеть остаётся сохранённой. После успешного Join или таймаута LED снова показывает состояние реле. Повторный ручной поиск запускается новым удержанием.

### Удалённое управление и восстановление питания

Zigbee Router публикует endpoint 1 с Basic, Identify и сервером On/Off. Стандартные команды Off, On и Toggle используют тот же драйвер, что и кнопка. Атрибут `onOff` обновляется и передаётся механизму отчётности SDK после завершения импульса. LED показывает это же состояние, при поиске сети мигание имеет приоритет. Для свечения драйвер устанавливает PC2=HIGH и PD4=LOW.

Атрибут `startUpOnOff` кластера `genOnOff` задаёт состояние после включения питания. Доступны Off (по умолчанию), On, Toggle и Previous. После программного сброса восстанавливается последнее сохранённое состояние. Настройка и завершённое состояние реле записываются вместе в TAL KV после 1 секунды без изменений. При ошибке записи выполняется повтор через 5 секунд. Если питание пропало до записи, применяется предыдущая сохранённая запись.

Для Zigbee2MQTT предусмотрен [внешний конвертер](external_converters/ZTU_Switch.mjs) с обычным выключателем, настройкой восстановления питания и OTA.

### Сборка ZTU Debug и Release

```powershell
.\build.ps1 -Module ZTU -Debug
.\build.ps1 -Module ZTU
```

Текущая версия задана в `include/app_config.h`. Параметр `-Version 0.1.0` переопределяет номер для одного запуска, как у лампы. Версия 0.1.0 кодируется в Basic ApplicationVersion как `0x10`. Сборка берёт TC32, заголовки, исходники и Router-библиотеки из штатного `TLSR8258_TuyaOS-3.12.0`. Карты линковки сохраняются в `_build/0.1.0/ZTU/debug/` и `_build/0.1.0/ZTU/release/`. Готовые ELF, QIO и UG находятся в `output/<version>/`.

| Артефакт в `output/0.1.0/` | Размер, байт | SHA-256 |
| --- | ---: | --- |
| `ZTU_Switch_debug_0.1.0.elf` | 698 450 | `6b46920bbe79d4fa869c77d8a47d5b44aa3b28b65d352ce585064d5db4831183` |
| `ZTU_Switch_debug_QIO_0.1.0.bin` | 308 740 | `1c92d02b08c6940d083285468353bc1b1cbc8ad5851106a0e99ab0a4ab003533` |
| `ZTU_Switch_debug_UG_0.1.0.bin` | 276 034 | `9717900651a4da8ba7e5df6993df685a7452531d652abdf6ceee16793adeac39` |
| `ZTU_Switch_0.1.0.elf` | 499 150 | `de97601cbc5f141445f3605f927d1614bedf0f273270f55ece7a5561fb4f7ea6` |
| `ZTU_Switch_QIO_0.1.0.bin` | 308 052 | `362b1c446351e33ec3c709e2eb64c287f1fdebc48d1b9e8f4f8886e1a87f9595` |
| `ZTU_Switch_UG_0.1.0.bin` | 275 346 | `8c330e5dd725930b5bf79e69acb4062cefbeb8621fcc8dc2b5e82cddf1c253c3` |

Проверены исполняемые ELF TC32 с точкой входа `0x00000000`, прикладные точки входа TuyaOS и состав библиотек по картам линковки. QIO содержат штатный загрузчик, заполнение `0xFF` и приложение по смещению `0x8000`. После обработки штатным Telink checker загружаемые секции сверены с ELF за пределами служебного заголовка Telink. На модуле эти образы ещё не запускались.

## SDK и сборка

| Компонент | Результат обследования |
| --- | --- |
| Штатная установка SDK | `D:/Develop/Tuya/Projects/TLSR8258_TuyaOS-3.12.0/software/TuyaOS`. Метаданные установки указывают TuyaOS 3.12.0 и пакет `tuyaos-subdev-zg_3.0.18_telink_zigbee_zigbee-com_0.0.13`. В дереве лампы Telink Zigbee SDK обозначен как v3.6.8.5 в `vendor/telink_zigbee/sdk/zigbee/common/includes/zb_version.h`. |
| Соседнее дерево SDK лампы | Архивы TAL для Router и Sleep Device отличаются от штатной установки. Оба архива штатной установки побайтно совпали с архивами из локального пакета Tuya. Сборку выключателя планируем явно направить на штатную установку. |
| Точка входа SDK | `build_app.py` использует `tools/templates`, выбирает Router или Sleep End Device, запускает Pre_build, Post_build и OTA_build. В дереве лампы `build_app.bat` ссылается на отсутствующий `tools/scripts/app_prepare.py`. |
| Рабочий образец лампы | `../ZTU_lamp_CW/build.ps1` вызывает `build.py`. Тот напрямую запускает TC32, передаёт Router-макросы из `tools/templates/macro_config.json`, собирает стартовые файлы SDK и связывает `boot.link`, `zb_router`, `drivers_8258`, `soft-fp`, Router TKL и TAL. Выходы включают ELF, LST, map, QIO и UG. |
| Инструменты | В SDK лежит `tools/tc32/tc32_win.tar.gz`. В распакованном каталоге `../ZTU_lamp_CW/_build/toolchain/tc32/bin` найдены GCC, as, ld, ar, nm, size, objcopy, objdump и readelf. TC32 GCC вне песочницы выдал `4.5.1-tc32-1.3`. В песочнице запуск вернул WinError 623. Python `D:/Develop/Tuya/tools/python312/python.exe` выдал 3.12.14. |

Для выключателя используются точки входа TuyaOS и Router-макросы из локального SDK. Вариант Debug добавляет отладочные символы и диагностику через PC4.

## Zigbee API

| Задача | Локальный референс |
| --- | --- |
| Жизненный цикл | `src/tuya_sdk_callback.c` в обоих примерах реализует `tuya_init_first/second/third/last` и `tuya_main_loop`. `src/app_config.c` передаёт метаданные устройству. |
| Регистрация и сеть | `tal_zg_endpoint_register`, `tal_zg_node_config`, `tal_zg_join_config`, `tal_zg_identify_init`, `tal_zg_join_start`, `tal_zg_nwk_status_changed_callback`, `tal_zg_reset_factory_default_callback`. Примеры находятся в `src/app_dev_register.c` и `src/tuya_sdk_callback.c`. |
| Состояние реле | On/Off server `0x0006` с атрибутом `onOff` `0x0000`. Брать за основу `../tuyaos_demo_zg_switch/src/app_onoff_cluster.c`, `tal_zg_read_attribute`, `tal_zg_write_attribute` и `tal_zg_reporting_init`. |
| Binding и группы | `tal_data_send.h` объявляет `tal_zg_send_data` и режимы `SEND_MODE_BINDING` и `SEND_MODE_GROUP`. Для On/Off client команда Toggle `0x02` направляется server лампы. `tal_binding_table.h` и `tal_find_bind.h` содержат API таблицы и Finding & Binding. Демо показывает построение пакета с `SEND_MODE_DEV`. Binding и Group для нового приложения требуют стендовой проверки. |
| Приёмник | У лампы endpoint 1 в профиле ZHA с On/Off server и Groups server `0x0004`. Проверить unicast на этот endpoint и multicast после добавления ламп в группу. |
| GPIO, время, настройки | `tkl_gpio_init/read/write`, `tal_sw_timer_create/start/stop` в демо-выключателе и `tal_kv_flash_read/write` в лампе. Проверить, подходит ли точность таймера для импульса реле под нагрузкой стека. |

## OTA

Штатный `tl_ota_tool_1.0.exe` упаковывает приложение из QIO в Zigbee OTA UG. Версия 0.1.0 использует Manufacturer Code `0x1141`, Image Type `0xD3A5` и File Version `0x01003685`. Путь инициализации через `switch_version.c` передаёт ту же File Version штатному `tkl_ota_init`. У ZTU и ZT3L лампы Image Type `0xD3A3` и `0xD3A4`.

В `output/firmware/` лежат UG и отдельные JSON-индексы Debug и Release. Ссылки `firmware/<имя UG>` разрешаются относительно `output/`, как у лампы. Выбирайте индекс нужного варианта. У Debug и Release одной версии совпадает File Version.

В обоих пакетах проверены заголовки, SHA-512 по индексам и побайтное совпадение payload с приложением в QIO. Для проверки обновления по воздуху после установки QIO 0.1.0 потребуется UG с более высокой File Version, например отдельная сборка с `-Version 0.1.1`. Радиопередача, запуск после OTA и сохранение настроек проверяются на модуле.

## Структура приложения

```text
ZTU_Switch/
├── build.ps1, build.py
├── include/           app_config.h, relay.h, button.h, led.h, switch_control.h
├── src/               tuya_sdk_callback.c, app_config.c, app_dev_register.c
│                      relay.c, button.c, led.c, commissioning.c, switch_control.c, switch_version.c
├── external_converters/
├── tests/
├── _build/, output/   создаются сборкой
└── *.md               документация проекта
```

В v0.1.0 реализован обычный режим Zigbee-выключателя. Detached, Binding и групповой Toggle относятся к v0.2.0.

Локальный `.gitignore` исключает промежуточные файлы и образы сборки. Исходники и документация находятся в рабочей папке.

[Текущий план и критерии проверки](ROADMAP.md) · [Схема и GPIO](HARDWARE.md) · [История версий](CHANGELOG.md)
