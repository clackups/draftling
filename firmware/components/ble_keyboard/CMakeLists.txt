## ble_keyboard
##
## On targets without a usable Bluedroid host (e.g. an ESP-IDF port
## that compiles `bt` only as controller stubs, or an sdkconfig with
## Bluedroid turned off) the host-side headers (`esp_bt_main.h`,
## `esp_gap_ble_api.h`, `esp_gattc_api.h`, ...) are not installed by
## the `bt` component and the `esp_hid` component is not built. The
## source file already compiles to no-op stubs in that case (see
## ble_keyboard.cpp `#if !defined(CONFIG_BT_BLUEDROID_ENABLED)`), but
## the CMake-level requires must also be conditional on the same
## symbol or the project fails to configure.
##
## When CONFIG_BT_BLUEDROID_ENABLED is set but CONFIG_BT_CONTROLLER_DISABLED
## is also set (the Tab5 / ESP32-P4 build), we additionally need
## the `espressif/esp_hosted` component, whose Bluetooth adapter
## (esp_hosted_bt_host_stack_setup()) binds Bluedroid to the C6's
## controller in ble_keyboard_init().
##
## On ESP32-P4 specifically we MUST have the Bluedroid host enabled
## (controller comes from the on-board C6 via ESP-Hosted VHCI). If
## sdkconfig has CONFIG_BT_BLUEDROID_ENABLED=n on this target, the
## BLE keyboard silently collapses to a no-op stub and the user
## loses keyboard input. Fail the build early with an actionable
## message instead -- the most common cause is a stale sdkconfig
## that did not pick up sdkconfig.defaults.esp32p4 (defaults are
## only applied to a freshly-created sdkconfig).
if(CONFIG_IDF_TARGET_ESP32P4 AND NOT CONFIG_BT_BLUEDROID_ENABLED)
    message(FATAL_ERROR
        "Tab5 (ESP32-P4) requires CONFIG_BT_BLUEDROID_ENABLED=y for the "
        "BLE keyboard over ESP-Hosted HCI, but sdkconfig has it unset. "
        "Your sdkconfig is likely stale: delete sdkconfig + sdkconfig.old "
        "and rerun `idf.py set-target esp32p4` so sdkconfig.defaults.esp32p4 "
        "is reapplied. See the Bluetooth block in sdkconfig.defaults.esp32p4 "
        "for details.")
endif()

## NOTE on Kconfig-conditional REQUIRES:
##
## ESP-IDF processes each component's CMakeLists.txt in two passes:
##   1. Early expansion -- extracts REQUIRES/PRIV_REQUIRES to build
##      the inter-component dependency graph.
##   2. Full build configuration.
## During the early-expansion pass, sdkconfig has NOT been parsed
## yet, so every CONFIG_* symbol is empty/undefined. That means a
## naive `if(CONFIG_BT_BLUEDROID_ENABLED) list(APPEND ... bt esp_hid)`
## block placed before idf_component_register() always evaluates
## to false and silently drops those requirements -- you then get
## `fatal error: esp_bt_main.h: No such file or directory` even
## though sdkconfig clearly has CONFIG_BT_BLUEDROID_ENABLED=y.
##
## The supported workaround is idf_component_optional_requires(),
## which is evaluated in the second pass after Kconfig values are
## known. See the "Optional Project Requirements" section in
## ESP-IDF's Build System guide.
idf_component_register(
    SRCS "ble_keyboard.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES nvs_flash
)

if(CONFIG_BT_BLUEDROID_ENABLED AND NOT CONFIG_DRAFTLING_NO_BLUETOOTH)
    idf_component_optional_requires(PRIVATE bt esp_hid)
    # Only redirect the HID host's fixed-size discovery queries and its
    # descriptor writes. Leave the GATT API and all other clients unchanged.
    idf_component_get_property(hid_lib esp_hid COMPONENT_LIB)
    target_sources(${hid_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/hid_discovery.c")
    target_compile_definitions(${hid_lib} PRIVATE
        esp_ble_gattc_get_service=draftling_hid_get_service
        esp_ble_gattc_get_all_char=draftling_hid_get_all_char
        esp_ble_gattc_get_all_descr=draftling_hid_get_all_descr
        esp_ble_gattc_write_char_descr=draftling_hid_write_char_descr)
    if(CONFIG_DRAFTLING_LIGHT_SLEEP)
        # Raise the connection intervals Bluedroid sets, see conn_interval.c.
        idf_component_get_property(bt_lib bt COMPONENT_LIB)
        target_sources(${bt_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/conn_interval.c")
        target_link_options(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=btsnd_hcic_ble_upd_ll_conn_params"
            "-Wl,--wrap=btsnd_hcic_ble_rc_param_req_reply")
    endif()
    if(CONFIG_BT_CONTROLLER_DISABLED)
        idf_component_optional_requires(PRIVATE espressif__esp_hosted)
    endif()
endif()

## ESP-IDF's esp32c5 esp_bt.h (6.0 and still 6.1) leaves the cca_drop_mode /
## cca_low_tx_pwr members out of BT_CONTROLLER_INIT_CONFIG_DEFAULT(),
## which trips -Wmissing-field-initializers (an error with -Werror)
## where ble_keyboard.cpp expands the macro. The ESP32-C61 uses the
## esp32c6 header, which has the same gap (plus scan_allow_adi_filter);
## the ESP32-S31's esp_bt.h leaves out those two and the whole BR/EDR
## controller block.
## The gap is in the IDF header, so silence that warning for this
## component on those targets only.
if(CONFIG_IDF_TARGET_ESP32C5 OR CONFIG_IDF_TARGET_ESP32C61 OR CONFIG_IDF_TARGET_ESP32S31)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
endif()
