## Web file server (F1 -> Connectivity -> Web file server). See
## include/wifi_file_server.h.
##
## Built only with CONFIG_DRAFTLING_HAS_WIFI_FILE_SERVER (not on the
## ESP32-C61, whose internal RAM is too small for it); elsewhere it
## registers as an empty component. CONFIG_* reads empty during ESP-IDF's
## early, Kconfig-blind requirements pass (see
## components/ble_keyboard/CMakeLists.txt), so the requirements are added
## with idf_component_optional_requires() after registration.
if(CONFIG_DRAFTLING_HAS_WIFI_FILE_SERVER)
    idf_component_register(
        SRCS "wifi_file_server.cpp"
        INCLUDE_DIRS "include"
        EMBED_TXTFILES "www/index.html"
    )
    idf_component_optional_requires(PRIVATE esp_http_server esp_netif
                                    esp_event esp_hw_support esp_timer lwip
                                    espressif__mdns nvs_flash sd_card
                                    wifi_manager)
else()
    idf_component_register()
endif()
