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

# Boards with one Draftling slot (CONFIG_DRAFTLING_FW_UPDATE_STAGED):
# build the SD card updater (misc/sd_updater) for this board, as
# ESP-IDF builds the bootloader, and embed it; fw_update.c writes it
# into its slot (CONFIG_DRAFTLING_FW_UPDATE_UPDATER_LABEL) when that
# slot does not hold this copy.
if(CONFIG_DRAFTLING_FW_UPDATE_STAGED)
    include(ExternalProject)
    idf_build_get_property(idf_path IDF_PATH)
    idf_build_get_property(idf_target IDF_TARGET)
    idf_build_get_property(python PYTHON)
    get_filename_component(sdup_src "${CMAKE_CURRENT_LIST_DIR}/../../../misc/sd_updater" ABSOLUTE)
    set(sdup_dir "${CMAKE_BINARY_DIR}/sd_updater")
    set(sdup_bin "${sdup_dir}/sd_updater.bin")
    externalproject_add(sd_updater
        SOURCE_DIR "${sdup_src}"
        BINARY_DIR "${sdup_dir}"
        CMAKE_ARGS -DSDKCONFIG=${sdup_dir}/sdkconfig -DIDF_PATH=${idf_path}
                   -DIDF_TARGET=${idf_target} -DPYTHON_DEPS_CHECKED=1 -DPYTHON=${python}
                   -DSDUP_BOARD=${draftling_board_id}
        INSTALL_COMMAND ""
        BUILD_ALWAYS 1
        BUILD_BYPRODUCTS "${sdup_bin}")
    target_add_binary_data(${COMPONENT_LIB} "${sdup_bin}" BINARY)
    add_dependencies(${COMPONENT_LIB} sd_updater)
endif()
