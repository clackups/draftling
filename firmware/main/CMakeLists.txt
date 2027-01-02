## On ESP32-P4 builds we add `espressif/esp_hosted` (declared in
## main/idf_component.yml under `target == esp32p4`) so
## boards/m5stack_tab5.cpp can bring up the SDIO link to the on-board
## C6 before BLE / Wi-Fi init. We list it as a private requirement
## under a CONFIG guard so ESP32-S3 builds (which do not pull
## esp_hosted in at all) keep the same dependency set as before.
##
## ESP-IDF 6.0 removed the legacy `driver` component's public
## dependencies on the split `esp_driver_*` components (see the 6.0
## peripherals migration guide). main.cpp and boards/*.cpp include
## `driver/spi_common.h`, `driver/spi_master.h`, `driver/gpio.h`,
## `driver/i2c_master.h`, and `driver/uart.h` (now in esp_driver_spi /
## esp_driver_gpio / esp_driver_i2c / esp_driver_uart) and
## `driver/rtc_io.h` (still in the legacy `driver` component).
set(MAIN_PRIV_REQS display sd_card ble_keyboard editor wifi_manager git_sync standby battery touchscreen power io_expander nvs_flash bt esp_hid esp_wifi driver esp_driver_gpio esp_driver_spi esp_driver_i2c esp_driver_uart esp_driver_rmt esp_event esp_pm)
if(CONFIG_ESP_HOSTED_HOST)
    list(APPEND MAIN_PRIV_REQS espressif__esp_hosted)
endif()

## Board-specific code: one source file per board that needs any, with
## the hooks of board.h (families share a second file). The other boards
## take boards/default.cpp. CONFIG_* is empty in ESP-IDF's early
## requirements pass, which does not look at the sources.
if(CONFIG_DRAFTLING_MODEL_WAVESHARE_RLCD42)
    set(BOARD_SRCS "boards/waveshare_rlcd42.cpp")
elseif(CONFIG_DRAFTLING_MODEL_LILYGO_T5_EPD_S3_PRO)
    set(BOARD_SRCS "boards/lilygo_t5_epd_s3_pro.cpp" "boards/lilygo_t5_radios.cpp")
elseif(CONFIG_DRAFTLING_MODEL_LILYGO_T5_EPD_S3_PRO_H752)
    set(BOARD_SRCS "boards/lilygo_t5_epd_s3_pro_h752.cpp" "boards/lilygo_t5_radios.cpp")
elseif(CONFIG_DRAFTLING_MODEL_LILYGO_T5_47_S3)
    set(BOARD_SRCS "boards/lilygo_t5_47_s3.cpp")
elseif(CONFIG_DRAFTLING_MODEL_M5STACK_TAB5)
    set(BOARD_SRCS "boards/m5stack_tab5.cpp")
elseif(CONFIG_DRAFTLING_MODEL_ELECROW_CROWPANEL_50)
    set(BOARD_SRCS "boards/elecrow_crowpanel_50.cpp")
elseif(CONFIG_DRAFTLING_MODEL_VIEWE_UEDX80480043)
    set(BOARD_SRCS "boards/viewe_uedx80480043.cpp")
elseif(CONFIG_DRAFTLING_MODEL_GUITION_JC4827W543C)
    set(BOARD_SRCS "boards/guition_jc4827w543c.cpp")
elseif(CONFIG_DRAFTLING_MODEL_WAVESHARE_TOUCH_LCD_7)
    set(BOARD_SRCS "boards/waveshare_touch_lcd_7.cpp")
elseif(CONFIG_DRAFTLING_MODEL_WAVESHARE_TOUCH_LCD_7B)
    set(BOARD_SRCS "boards/waveshare_touch_lcd_7b.cpp")
elseif(CONFIG_DRAFTLING_MODEL_WAVESHARE_LCD_316)
    set(BOARD_SRCS "boards/waveshare_lcd_316.cpp")
elseif(CONFIG_DRAFTLING_MODEL_MICROJOURNAL_REV6)
    set(BOARD_SRCS "boards/microjournal_rev6.cpp")
elseif(CONFIG_DRAFTLING_MODEL_MICROJOURNAL_REV8)
    set(BOARD_SRCS "boards/microjournal_rev8.cpp")
elseif(CONFIG_DRAFTLING_MODEL_XTEINK_X4_PRO)
    set(BOARD_SRCS "boards/xteink_x4_pro.cpp" "boards/xteink_x4_common.cpp")
elseif(CONFIG_DRAFTLING_MODEL_XTEINK_X4_CLASSIC)
    set(BOARD_SRCS "boards/xteink_x4_classic.cpp" "boards/xteink_x4_common.cpp")
elseif(CONFIG_DRAFTLING_MODEL_ELECROW_CROWPANEL_579)
    set(BOARD_SRCS "boards/elecrow_crowpanel_579.cpp")
elseif(CONFIG_DRAFTLING_MODEL_WAVESHARE_EPAPER_397)
    set(BOARD_SRCS "boards/waveshare_epaper_397.cpp")
elseif(CONFIG_DRAFTLING_MODEL_SEEED_RETERMINAL_E1001)
    set(BOARD_SRCS "boards/seeed_reterminal_e1001.cpp")
elseif(CONFIG_DRAFTLING_MODEL_SEEED_TRMNL_75_OG_DIY)
    set(BOARD_SRCS "boards/seeed_trmnl_75_og_diy.cpp")
elseif(CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP001 OR CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP002 OR
       CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP003 OR CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP004 OR
       CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP005 OR CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP006)
    set(BOARD_SRCS "boards/draftek_exp.cpp")
elseif(CONFIG_DRAFTLING_MODEL_ZECTRIX_NOTE4)
    set(BOARD_SRCS "boards/zectrix_note4.cpp")
elseif(CONFIG_DRAFTLING_MODEL_SEEED_RETERMINAL_STICKY)
    set(BOARD_SRCS "boards/seeed_reterminal_sticky.cpp")
elseif(CONFIG_DRAFTLING_MODEL_M5STACK_PAPERMONO)
    set(BOARD_SRCS "boards/m5stack_papermono.cpp")
elseif(CONFIG_DRAFTLING_MODEL_ONEPAGE_C61)
    set(BOARD_SRCS "boards/onepage_c61.cpp")
elseif(CONFIG_DRAFTLING_MODEL_WKS_S31_CB)
    set(BOARD_SRCS "boards/wks_s31_cb.cpp")
elseif(CONFIG_DRAFTLING_MODEL_FREENOVE_FNK0104A OR CONFIG_DRAFTLING_MODEL_FREENOVE_FNK0104B OR
       CONFIG_DRAFTLING_MODEL_FREENOVE_FNK0104S OR CONFIG_DRAFTLING_MODEL_FREENOVE_FNK0104N)
    set(BOARD_SRCS "boards/freenove_fnk0104.cpp")
else()
    set(BOARD_SRCS "boards/default.cpp")
endif()

idf_component_register(
    SRCS "main.cpp" "board_common.cpp" ${BOARD_SRCS}
    INCLUDE_DIRS "."
    PRIV_REQUIRES ${MAIN_PRIV_REQS}
)

if(CONFIG_DRAFTLING_HAS_USB_HOST)
    idf_component_optional_requires(PRIVATE usb_kbd)
endif()

if(CONFIG_DRAFTLING_HAS_TAB5_KBD)
    idf_component_optional_requires(PRIVATE tab5_kbd)
endif()
if(CONFIG_DRAFTLING_HAS_MATRIX_KBD)
    idf_component_optional_requires(PRIVATE matrix_kbd)
endif()

if(CONFIG_DRAFTLING_HAS_USB_MSC)
    idf_component_optional_requires(PRIVATE usb_msc)
endif()

if(CONFIG_DRAFTLING_HAS_FW_UPDATE)
    idf_component_optional_requires(PRIVATE fw_update)
endif()
