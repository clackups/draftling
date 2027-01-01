set(srcs "sd_card.cpp")
if(CONFIG_DRAFTLING_SD_READ_AHEAD)
    list(APPEND srcs "sd_read_ahead.cpp")
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    ## ESP-IDF 6.0 removed the legacy `driver` component's public
    ## dependencies on the split `esp_driver_*` components (see the
    ## 6.0 peripherals migration guide). sd_card.cpp includes
    ## `driver/sdmmc_host.h`, `driver/sdspi_host.h`,
    ## `driver/spi_common.h`, `driver/spi_master.h`, and
    ## `driver/gpio.h`, so the matching
    ## `esp_driver_*` components must be listed explicitly. They
    ## also exist on IDF 5.3+, so the same list works on older IDFs.
    ## wear_levelling / esp_partition: the internal-flash document
    ## storage (CONFIG_DRAFTLING_STORAGE_FLASH, sd_card_init_flash()).
    PRIV_REQUIRES fatfs vfs driver esp_driver_sdmmc esp_driver_sdspi esp_driver_spi esp_driver_gpio
                  wear_levelling esp_partition
    ## sdmmc is REQUIRES (public), not PRIV_REQUIRES: include/sd_card.h
    ## declares sd_card_get_handle() returning a `sdmmc_card_t *` and
    ## includes <sdmmc_cmd.h> for that type, so every component that
    ## includes sd_card.h (not just sd_card.cpp itself) needs the
    ## sdmmc component's include path too -- PRIV_REQUIRES would only
    ## grant it to sd_card.cpp's own compilation.
    REQUIRES sdmmc
)
