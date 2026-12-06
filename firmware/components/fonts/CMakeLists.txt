set(srcs
    "lowres.c"
    "lowres_11.c"
    "lowres_14.c"
    "lowres_16.c"
    "lowres_18.c"
    "lowres_22.c"
)

if(CONFIG_KB_LAYOUT_ENABLE_UA)
    list(APPEND srcs
        "lowres_cyrillic_11.c"
        "lowres_cyrillic_14.c"
        "lowres_cyrillic_16.c"
        "lowres_cyrillic_18.c"
        "lowres_cyrillic_22.c"
    )
endif()

if(CONFIG_KB_LAYOUT_ENABLE_HE)
    list(APPEND srcs
        "lowres_hebrew_11.c"
        "lowres_hebrew_14.c"
        "lowres_hebrew_16.c"
        "lowres_hebrew_18.c"
        "lowres_hebrew_22.c"
    )
endif()

# Latin-extension subset (Vietnamese letters, curly quotes, dashes) for
# the Vietnamese, Korean, Japanese and Chinese language packs and the
# BEPO layout's dead hook / horn / dot below.
set(latinx_enabled FALSE)
if(CONFIG_DRAFTLING_HAS_LATIN_EXT_X)
    set(latinx_enabled TRUE)
endif()
set(font_slots_gb 11 14 16 18 22)
set(font_slots_hack 9 11 14 16 18 22 26 30 34 38)
# The low-res set has no Greybeard source above 22 px: its slots
# 26 / 30 / 34 / 41 are the Hack fonts hires_14 / 16 / 18 / 22, with
# their subsets and their Tamil / Indic blobs (see lowres.c).
set(font_slots_gb_hack 14 16 18 22)

if(latinx_enabled)
    foreach(n ${font_slots_gb})
        list(APPEND srcs "lowres_latinx_${n}.c")
    endforeach()
endif()

# Latin Extended-A subset (Polish, Czech, Turkish, ... letters) for the
# Central / Eastern European and Turkish layouts of the default pack.
if(CONFIG_DRAFTLING_HAS_LATIN_EXT_A)
    foreach(n ${font_slots_gb})
        list(APPEND srcs "lowres_latina_${n}.c")
    endforeach()
endif()

# CJK pixel fonts: the runtime driver plus one font set (see
# cjk/LICENSE.txt): the glyphs of the language pack's language, in its
# regional style, at the three native sizes. "jako" (the jkv pack) is
# the ja and ko sets merged here, at configure time, into the build
# directory (tools/merge_cjk_fonts.py; the file names, and so the
# embedded symbols, stay the same).
set(embed_files)
if(CONFIG_DRAFTLING_HAS_CJK)
    list(APPEND srcs "cjk_font.c")
    set(cjk_set "${CONFIG_DRAFTLING_CJK_FONT_SET}")
    if(cjk_set STREQUAL "jako")
        set(cjk_dir "${CMAKE_CURRENT_BINARY_DIR}/cjk-jako")
        set(cjk_merge "${CMAKE_CURRENT_SOURCE_DIR}/tools/merge_cjk_fonts.py")
        execute_process(
            COMMAND ${PYTHON} "${cjk_merge}" "${CMAKE_CURRENT_SOURCE_DIR}/cjk"
                    "${cjk_dir}" ja ko
            RESULT_VARIABLE cjk_merge_rc)
        if(NOT cjk_merge_rc EQUAL 0)
            message(FATAL_ERROR "merge_cjk_fonts.py failed (${cjk_merge_rc})")
        endif()
        # Merge again when the script or a source set changes.
        foreach(l ja ko)
            foreach(n 10 12 16)
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                             "${CMAKE_CURRENT_SOURCE_DIR}/cjk/${l}/cjk${n}.bin")
            endforeach()
        endforeach()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${cjk_merge}")
    else()
        set(cjk_dir "cjk/${cjk_set}")
    endif()
    list(APPEND embed_files "${cjk_dir}/cjk10.bin" "${cjk_dir}/cjk12.bin"
                            "${cjk_dir}/cjk16.bin")
endif()

# Tamil cluster glyphs (see tamil/LICENSE.txt): the runtime driver plus
# the blobs of the font family the board renders with.
if(CONFIG_DRAFTLING_HAS_TAMIL)
    list(APPEND srcs "tamil_font.c")
    if(CONFIG_DRAFTLING_DISPLAY_HIDPI)
        foreach(n ${font_slots_hack})
            list(APPEND embed_files "tamil/tamil_hires_${n}.bin")
        endforeach()
    else()
        foreach(n ${font_slots_gb})
            list(APPEND embed_files "tamil/tamil_lowres_${n}.bin")
        endforeach()
        foreach(n ${font_slots_gb_hack})
            list(APPEND embed_files "tamil/tamil_hires_${n}.bin")
        endforeach()
    endif()
endif()

# Devanagari, Bengali and Telugu (see deva/LICENSE.txt,
# beng/LICENSE.txt, telu/LICENSE.txt):
# shaped by HarfBuzz with the layout tables in <script>_layout.ttf,
# drawn by indic_font.c from the glyph bitmaps of the font set the
# board renders with.
set(indic_scripts)
if(CONFIG_DRAFTLING_HAS_DEVANAGARI)
    list(APPEND indic_scripts deva)
endif()
if(CONFIG_DRAFTLING_HAS_BENGALI)
    list(APPEND indic_scripts beng)
endif()
if(CONFIG_DRAFTLING_HAS_TELUGU)
    list(APPEND indic_scripts telu)
endif()
if(CONFIG_DRAFTLING_HAS_INDIC_SHAPING)
    list(APPEND srcs "indic_font.c")
    foreach(sc ${indic_scripts})
        list(APPEND embed_files "${sc}/${sc}_layout.ttf")
        if(CONFIG_DRAFTLING_DISPLAY_HIDPI)
            foreach(n ${font_slots_hack})
                list(APPEND embed_files "${sc}/${sc}_hires_${n}.bin")
            endforeach()
        else()
            foreach(n ${font_slots_gb})
                list(APPEND embed_files "${sc}/${sc}_lowres_${n}.bin")
            endforeach()
            foreach(n ${font_slots_gb_hack})
                list(APPEND embed_files "${sc}/${sc}_hires_${n}.bin")
            endforeach()
        endif()
    endforeach()
endif()

if(CONFIG_DRAFTLING_DISPLAY_HIDPI)
    # High-density boards render 1:1 with the larger Hack font family
    # instead of upscaling Greybeard. The base Hack fonts cover Latin;
    # Cyrillic and Hebrew subsets are gated on the same layout options
    # as the Greybeard subsets. The Hebrew subset is rendered from the
    # Greybeard TTFs because Hack has no Hebrew coverage.
    list(APPEND srcs
        "hires.c"
        "hires_9.c"
        "hires_11.c"
        "hires_14.c"
        "hires_16.c"
        "hires_18.c"
        "hires_22.c"
        "hires_26.c"
        "hires_30.c"
        "hires_34.c"
        "hires_38.c"
    )
    if(CONFIG_KB_LAYOUT_ENABLE_UA)
        list(APPEND srcs
            "hires_cyrillic_9.c"
            "hires_cyrillic_11.c"
            "hires_cyrillic_14.c"
            "hires_cyrillic_16.c"
            "hires_cyrillic_18.c"
            "hires_cyrillic_22.c"
            "hires_cyrillic_26.c"
            "hires_cyrillic_30.c"
            "hires_cyrillic_34.c"
            "hires_cyrillic_38.c"
        )
    endif()
    if(CONFIG_KB_LAYOUT_ENABLE_HE)
        list(APPEND srcs
            "hires_hebrew_9.c"
            "hires_hebrew_11.c"
            "hires_hebrew_14.c"
            "hires_hebrew_16.c"
            "hires_hebrew_18.c"
            "hires_hebrew_22.c"
            "hires_hebrew_26.c"
            "hires_hebrew_30.c"
            "hires_hebrew_34.c"
            "hires_hebrew_38.c"
        )
    endif()
    if(latinx_enabled)
        foreach(n ${font_slots_hack})
            list(APPEND srcs "hires_latinx_${n}.c")
        endforeach()
    endif()
    if(CONFIG_DRAFTLING_HAS_LATIN_EXT_A)
        foreach(n ${font_slots_hack})
            list(APPEND srcs "hires_latina_${n}.c")
        endforeach()
    endif()
endif()

if(NOT CONFIG_DRAFTLING_DISPLAY_HIDPI)
    # The low-res set's heading slots (see font_slots_gb_hack above).
    foreach(n ${font_slots_gb_hack})
        list(APPEND srcs "hires_${n}.c")
        if(CONFIG_KB_LAYOUT_ENABLE_UA)
            list(APPEND srcs "hires_cyrillic_${n}.c")
        endif()
        if(CONFIG_KB_LAYOUT_ENABLE_HE)
            list(APPEND srcs "hires_hebrew_${n}.c")
        endif()
        if(latinx_enabled)
            list(APPEND srcs "hires_latinx_${n}.c")
        endif()
        if(CONFIG_DRAFTLING_HAS_LATIN_EXT_A)
            list(APPEND srcs "hires_latina_${n}.c")
        endif()
    endforeach()
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    EMBED_FILES ${embed_files}
    PRIV_REQUIRES lvgl__lvgl kb_layout
)

# Kconfig-conditional requirement: HarfBuzz is an empty component
# unless Devanagari, Bengali or Telugu is enabled.
if(CONFIG_DRAFTLING_HAS_INDIC_SHAPING)
    idf_component_optional_requires(PRIVATE harfbuzz)
endif()
