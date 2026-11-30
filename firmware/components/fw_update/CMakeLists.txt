# Firmware update from a file on the SD card or from the web flasher
# over the network (see fw_update.h).
#
# Every device image carries a Draftling app description next to
# ESP-IDF's (draftling_custom_desc, section .rodata_custom_desc): the
# board preset and the language pack, which the updater reads from an
# image file before installing it. The board id is the name of the
# build directory: build/<board> or build/<pack>/<board>, which is the
# preset name for every preset in CMakePresets.json.
# The requirements must not depend on Kconfig (CONFIG_* is empty during
# the early pass that builds the requirements graph): only the source
# is left out without CONFIG_DRAFTLING_HAS_FW_UPDATE.
set(srcs)
if(CONFIG_DRAFTLING_HAS_FW_UPDATE)
    set(srcs "fw_update.c")
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES app_update esp_app_format esp_partition nvs_flash bootloader_support
                  esp_http_client mbedtls
)

if(CONFIG_DRAFTLING_HAS_FW_UPDATE)
    get_filename_component(draftling_board_id "${CMAKE_BINARY_DIR}" NAME)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        DRAFTLING_BOARD_ID="${draftling_board_id}")
    # Nothing references the description: keep it from being garbage
    # collected, as esp_app_format does with esp_app_desc.
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-u draftling_custom_desc")
endif()
