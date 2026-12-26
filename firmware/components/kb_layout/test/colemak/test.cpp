/* Host test of the Colemak layout, see run.sh. */
#include "kb_layout.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static void check(uint8_t key, uint8_t mods, char expected)
{
    const char *s = kb_layout_translate(key, mods);
    assert(s && s[0] == expected && !s[1]);
}

int main()
{
    static_assert(KB_LAYOUT_US == 0 && KB_LAYOUT_DVORAK == 1 && KB_LAYOUT_COLEMAK == 2);
    assert(kb_layout_get() == KB_LAYOUT_US && kb_layout_get_active_mask() == 1);
    assert(!kb_layout_select(KB_LAYOUT_COLEMAK));
    uint8_t position[256] = {};
    for (uint8_t key = 0x04; key <= 0x38; ++key) {
        const char *s = kb_layout_translate(key, 0);
        if (s) position[static_cast<unsigned char>(*s)] = key;
    }
    kb_layout_set_active_mask(1ull | (1ull << KB_LAYOUT_COLEMAK));
    assert(kb_layout_next() == KB_LAYOUT_COLEMAK);
    assert(!strcmp(kb_layout_name(KB_LAYOUT_COLEMAK), "CLM"));
    assert(!strcmp(kb_layout_long_name(KB_LAYOUT_COLEMAK), "English (Colemak)"));
    assert(kb_layout_ime() == KB_IME_NONE && !kb_layout_has_altgr());
    assert(kb_layout_translate(KB_KEYCODE_CAPS_LOCK, 0) == nullptr);
    assert(kb_layout_caps_is_backspace());

    const char us[]     = "`1234567890-=" "qwertyuiop[]\\" "asdfghjkl;'" "zxcvbnm,./ ";
    const char normal[] = "`1234567890-=" "qwfpgjluy;[]\\" "arstdhneio'" "zxcvbkm,./ ";
    const char shift[]  = "~!@#$%^&*()_+" "QWFPGJLUY:{}|"  "ARSTDHNEIO\"" "ZXCVBKM<>? ";
    static_assert(sizeof(us) == sizeof(normal) && sizeof(us) == sizeof(shift));
    for (size_t i = 0; us[i]; ++i) {
        uint8_t key = position[static_cast<unsigned char>(us[i])];
        bool letter = normal[i] >= 'a' && normal[i] <= 'z';
        check(key, 0, normal[i]);
        check(key, 0x02, shift[i]);
        assert(kb_layout_shortcut_char(key) == (letter ? normal[i] : 0));
        /* The editor's "Capitalize scene headings" sets it for a key. */
        kb_layout_set_caps_lock(true);
        check(key, 0, letter ? shift[i] : normal[i]);
        check(key, 0x20, letter ? normal[i] : shift[i]);
        kb_layout_set_caps_lock(false);
    }

    assert(kb_layout_next() == KB_LAYOUT_US);
    assert(!kb_layout_caps_is_backspace());
    check(0x33, 0, ';');
    assert(kb_layout_set_active(KB_LAYOUT_DVORAK, true));
    assert(kb_layout_next() == KB_LAYOUT_DVORAK);
    check(0x33, 0, 's');
    assert(kb_layout_next() == KB_LAYOUT_COLEMAK);
    check(0x33, 0, 'o');
    assert(kb_layout_set_active(KB_LAYOUT_COLEMAK, false));
    assert(kb_layout_get() == KB_LAYOUT_US);
    puts("Colemak translation, shortcuts, Caps Lock and layout switching OK");
}
