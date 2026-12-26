# The maker's partition table (main/boards/<board>_stock.csv), made
# into the binary the original-firmware install writes at 0x8000.
if(CONFIG_SDUP_BOARD_ZEROWRITER_INK)
    set(stock_csv "${CMAKE_CURRENT_LIST_DIR}/boards/zerowriter_ink_stock.csv")
endif()

idf_component_register(
    SRCS "sd_updater.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES app_update esp_partition spi_flash nvs_flash fatfs sdmmc
                  esp_driver_sdspi esp_driver_i2c esp_driver_gpio esp_rom mbedtls
)

if(stock_csv)
    idf_build_get_property(python PYTHON)
    idf_build_get_property(idf_path IDF_PATH)
    set(stock_bin "${CMAKE_CURRENT_BINARY_DIR}/stock_partitions.bin")
    add_custom_command(OUTPUT "${stock_bin}"
        COMMAND ${python} "${idf_path}/components/partition_table/gen_esp32part.py"
                -q --flash-size 4MB "${stock_csv}" "${stock_bin}"
        DEPENDS "${stock_csv}"
        VERBATIM)
    add_custom_target(sdup_stock_partitions DEPENDS "${stock_bin}")
    add_dependencies(${COMPONENT_LIB} sdup_stock_partitions)
    target_add_binary_data(${COMPONENT_LIB} "${stock_bin}" BINARY)
endif()
