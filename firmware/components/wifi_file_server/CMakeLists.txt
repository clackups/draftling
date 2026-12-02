idf_component_register(
    SRCS "wifi_file_server.cpp"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "www/index.html"
    PRIV_REQUIRES esp_http_server esp_netif esp_event esp_hw_support esp_timer lwip
        mdns nvs_flash sd_card wifi_manager
)
