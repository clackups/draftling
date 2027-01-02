idf_component_register(
    SRCS "display_rlcd.cpp" "display_epdiy.cpp" "display_h752.cpp" "epd_board_papers3.c" "display_axs15231b.cpp" "display_mipi_dsi.cpp" "display_rgb.cpp" "display_ili9341.cpp" "display_st77922.cpp" "display_nv3041a.cpp" "display_st7586.cpp" "display_spi2hdmi.cpp" "display_xteink_epd.cpp" "display_ssd1683.cpp" "display_ws_epd397.cpp" "display_seeed_e1001.cpp" "display_reterminal_sticky.cpp" "display_m5_papermono.cpp" "display_ssd1677_spi.cpp" "display_margins.cpp" "display_orientation.cpp" "display_flip.cpp" "display_scale.cpp" "display_refresh_mode.cpp" "epd_ssd1677_quick.cpp"
        "display_ssd2683.cpp" "display_ssd2677.cpp" "epd_uc8179_quick.cpp" "epd_pulse.cpp" "epd_ssd1677_pulse.cpp" "display_type.cpp" "display_panel.cpp" "lvgl_port.cpp"
    INCLUDE_DIRS "include"
    ## ESP-IDF 6.0 removed the legacy `driver` component's public
    ## dependencies on the split `esp_driver_*` components (see the
    ## 6.0 peripherals migration guide). The display backends
    ## directly include `driver/gpio.h`, `driver/spi_master.h`,
    ## `driver/i2c_master.h`, and `driver/ledc.h`, so the matching
    ## `esp_driver_*` components must be listed explicitly. They
    ## also exist on IDF 5.3+, so the same list works on older IDFs.
    ## `battery` is required by display_ws_epd397.cpp, which calls
    ## battery_axp2101_enable_display_rail() to power the e-paper
    ## panel's rail before touching it over SPI (see that file's
    ## header comment), and by display_m5_papermono.cpp, which sets the
    ## front-light through battery_m5pm1_set_frontlight().
    PRIV_REQUIRES driver esp_driver_gpio esp_driver_spi esp_driver_i2c esp_driver_ledc esp_lcd esp_timer lvgl__lvgl fastepd io_expander nvs_flash battery
)

# Inject the LVGL custom-allocator hooks (lv_mem_init / lv_malloc_core /
# lv_free_core / lv_realloc_core / ...) directly into the lvgl__lvgl
# component library, so they end up in the SAME static archive that
# defines lv_mem.c.obj. With CONFIG_LV_USE_CUSTOM_MALLOC=y, lvgl's
# lv_mem.c references these symbols; if they live in a different
# archive (e.g. libdisplay.a) the cross-archive lookup is fragile and
# can fail with "undefined reference to lv_mem_init / lv_malloc_core /
# ..." even with --start-group, because the display archive may be
# processed before lvgl__lvgl is scanned for unresolved symbols.
# Putting the file inside the lvgl__lvgl library makes the link order
# question moot.
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_sources(${lvgl_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lv_mem_psram.c")
target_link_libraries(${lvgl_lib} PRIVATE idf::esp_hw_support)

# Right-aligned right-to-left rows ending in a space were placed one
# space too far right (Hebrew lines while typing, wrapped Hebrew rows);
# see lv_rtl_line_width.c. The wrapper lives in the lvgl__lvgl library
# for the same reason as lv_mem_psram.c and for its private headers.
target_sources(${lvgl_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lv_rtl_line_width.c")
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=lv_text_get_line_width" APPEND)
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=lv_bidi_detect_base_dir" APPEND)

# Spaces typed at a word-wrap point hung past the right edge and the
# next row dropped them (Space seemed dead at the end of a full row);
# see lv_wrap_spaces.c.
target_sources(${lvgl_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lv_wrap_spaces.c")
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=lv_text_get_next_line" APPEND)
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=lv_text_get_size_attributes" APPEND)

# Anti-aliased text on color screens: 1-bpp glyphs are smoothed into
# grey levels as LVGL fetches them (editor setting, color builds only);
# see lv_glyph_aa.c.
target_sources(${lvgl_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lv_glyph_aa.c")
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=lv_font_get_glyph_bitmap_internal" APPEND)

# epdiy 2.1.3 calls two LCD_CAM LL functions whose first parameter
# became a group id in ESP-IDF v6.1.1; see epdiy_idf_compat.h. epdiy is
# only pulled in on the ESP32-S3 (idf_component.yml).
idf_build_get_property(build_components BUILD_COMPONENTS)
if("vroland__epdiy" IN_LIST build_components)
    idf_component_get_property(epdiy_lib vroland__epdiy COMPONENT_LIB)
    target_compile_options(${epdiy_lib} PRIVATE
        "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/epdiy_idf_compat.h>")
endif()
