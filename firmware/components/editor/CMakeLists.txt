# NEO projects: only with the NEO feature pack (idf.py --feature-pack neo,
# CONFIG_DRAFTLING_FEATURE_NEO). CONFIG_* is empty in the early
# requirements pass, which needs no sources.
set(neo_srcs)
if(CONFIG_DRAFTLING_FEATURE_NEO)
    set(neo_srcs "neo_json.cpp" "neo_html.cpp" "neo_editor.cpp" "neo_lib.cpp" "neo_typing.cpp")
endif()

idf_component_register(
    SRCS "editor.cpp" "epub.cpp" "book_image.cpp" "book_jpeg.c" "projects.cpp" "doc_names.cpp" "md_parser.cpp" "fountain_parser.cpp" "md_editor.cpp" "fountain_editor.cpp" "text_editor.cpp" ${neo_srcs} "editor_ui.cpp" "wifi_icon.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private_include"
    PRIV_REQUIRES display sd_card ble_keyboard kb_layout wifi_manager git_sync standby battery lvgl__lvgl fonts nvs_flash esp_app_format spi_flash esp_psram
)

# Kconfig-conditional REQUIRES must use idf_component_optional_requires()
# after register: CONFIG_* is empty during the early-expansion pass that
# builds the requires graph.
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

if(CONFIG_KB_LAYOUT_ENABLE_VI OR CONFIG_KB_LAYOUT_ENABLE_KO OR
   CONFIG_KB_LAYOUT_ENABLE_JA OR CONFIG_KB_LAYOUT_ENABLE_ZH OR
   CONFIG_KB_LAYOUT_ENABLE_TA99 OR CONFIG_KB_LAYOUT_ENABLE_TA_TW OR
   CONFIG_KB_LAYOUT_ENABLE_TA_TV OR CONFIG_KB_LAYOUT_ENABLE_BN_NJ OR
   CONFIG_KB_LAYOUT_ENABLE_TE_RTS OR CONFIG_KB_LAYOUT_ENABLE_TE_PO OR
   CONFIG_KB_LAYOUT_ENABLE_TE_AP)
    idf_component_optional_requires(PRIVATE ime)
endif()

if(CONFIG_DRAFTLING_HAS_KERMIT)
    idf_component_optional_requires(PRIVATE kermit)
endif()

if(CONFIG_DRAFTLING_HAS_FW_UPDATE)
    idf_component_optional_requires(PRIVATE fw_update)
endif()

if(CONFIG_DRAFTLING_HAS_WIFI_FILE_SERVER)
    idf_component_optional_requires(PRIVATE wifi_file_server)
endif()
