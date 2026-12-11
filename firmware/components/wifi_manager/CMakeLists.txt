idf_component_register(
    SRCS "wifi_manager.cpp" "wifi_cfg.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_wifi esp_netif nvs_flash esp_event sd_card
)
