## Keyboard matrix wired to GPIO pins (MicroJournal Rev.6, Rev.8) or a
## keyboard controller on a UART (Zerowriter Ink+), see
## include/matrix_kbd.h, and the user's keymap from keyboard.json
## (include/matrix_kbd_json.h). Built only with CONFIG_DRAFTLING_HAS_MATRIX_KBD;
## an empty component otherwise. main / editor / standby pull it in via
## idf_component_optional_requires() under the same flag, and its own
## dependencies are optional requirements too (CONFIG_ symbols are not
## known yet in ESP-IDF's early requirements pass, see usb_kbd).
##
## The public header includes ble_keyboard.h (kb_event_t).
if(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
    idf_component_register(
        SRCS "matrix_kbd.cpp" "matrix_kbd_json.cpp"
        INCLUDE_DIRS "include"
    )
    idf_component_optional_requires(PUBLIC ble_keyboard)
    idf_component_optional_requires(PRIVATE driver esp_driver_gpio esp_driver_uart esp_hw_support kb_layout)
else()
    idf_component_register()
endif()
