#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "sdkconfig.h"

/*
 * Layout enum entries are defined only for layouts enabled in Kconfig.
 * KB_LAYOUT_COUNT always equals the number of enabled layouts.
 */
typedef enum {
#ifdef CONFIG_KB_LAYOUT_ENABLE_US
    KB_LAYOUT_US,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_UA
    KB_LAYOUT_UA,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_DE
    KB_LAYOUT_DE,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_FR
    KB_LAYOUT_FR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_HE
    KB_LAYOUT_HE,
#endif
    /* Added after HE so that the bits of the layouts above keep their
     * positions in the persisted "Active layouts" mask. */
#ifdef CONFIG_KB_LAYOUT_ENABLE_DE_CH
    KB_LAYOUT_DE_CH,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_FR_CH
    KB_LAYOUT_FR_CH,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_IT
    KB_LAYOUT_IT,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_PT
    KB_LAYOUT_PT,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_ES
    KB_LAYOUT_ES,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_GB
    KB_LAYOUT_GB,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_SE_FI
    KB_LAYOUT_SE_FI,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_NO
    KB_LAYOUT_NO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_DK
    KB_LAYOUT_DK,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_PL
    KB_LAYOUT_PL,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_CZ
    KB_LAYOUT_CZ,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_SK
    KB_LAYOUT_SK,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_HU
    KB_LAYOUT_HU,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_RO
    KB_LAYOUT_RO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_HR
    KB_LAYOUT_HR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TR
    KB_LAYOUT_TR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_FR_CA
    KB_LAYOUT_FR_CA,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_CRH
    KB_LAYOUT_CRH,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_CRH_B
    KB_LAYOUT_CRH_B,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_VI
    KB_LAYOUT_VI,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_KO
    KB_LAYOUT_KO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_JA
    KB_LAYOUT_JA,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_ZH
    KB_LAYOUT_ZH,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TA99
    KB_LAYOUT_TA99,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TA_TW
    KB_LAYOUT_TA_TW,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TA_IN
    KB_LAYOUT_TA_IN,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TA_TV
    KB_LAYOUT_TA_TV,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_HI_IN
    KB_LAYOUT_HI_IN,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_MR_IN
    KB_LAYOUT_MR_IN,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_NE_TR
    KB_LAYOUT_NE_TR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_NE_RO
    KB_LAYOUT_NE_RO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_BN_IN
    KB_LAYOUT_BN_IN,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_BN_PR
    KB_LAYOUT_BN_PR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_BN_NJ
    KB_LAYOUT_BN_NJ,
#endif
    /* New layouts go last, so the bits of the layouts above keep their
     * positions in the persisted masks of the "all" and Indic packs. */
#ifdef CONFIG_KB_LAYOUT_ENABLE_BR
    KB_LAYOUT_BR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TE_IN
    KB_LAYOUT_TE_IN,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TE_SA
    KB_LAYOUT_TE_SA,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TE_RTS
    KB_LAYOUT_TE_RTS,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TE_PO
    KB_LAYOUT_TE_PO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_TE_AP
    KB_LAYOUT_TE_AP,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_DVORAK
    KB_LAYOUT_DVORAK,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_BEPO
    KB_LAYOUT_BEPO,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_FR_AFNOR
    KB_LAYOUT_FR_AFNOR,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_FR_LINUX
    KB_LAYOUT_FR_LINUX,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_BE
    KB_LAYOUT_BE,
#endif
#ifdef CONFIG_KB_LAYOUT_ENABLE_COLEMAK
    KB_LAYOUT_COLEMAK,
#endif
    KB_LAYOUT_COUNT,
} kb_layout_id_t;

/* Input method attached to a layout. Layouts with an input method
 * produce keystrokes that the editor hands to the `ime` component,
 * which composes them into the final text (Vietnamese tone marks,
 * Hangul syllables, kana / kanji, hanzi, Tamil syllables, Bengali
 * independent vowels, Telugu transliteration and vowel signs). */
typedef enum {
    KB_IME_NONE = 0,
    KB_IME_TELEX,      /* Vietnamese Telex */
    KB_IME_HANGUL,     /* Korean 2-set (Dubeolsik) composition */
    KB_IME_KANA,       /* Japanese romaji -> kana -> kanji */
    KB_IME_PINYIN,     /* Chinese pinyin -> hanzi */
    KB_IME_TAMIL99,    /* Tamil 99 (auto pulli, vowel joins consonant) */
    KB_IME_TAMIL_TW,   /* Tamil Typewriter (visual-order glyph keys) */
    KB_IME_TARAVINYAS, /* Tamil Taravinyas (place + manner of articulation) */
    KB_IME_BENGALI_NJ, /* Bengali National (Jatiya): automatic vowel forming */
    KB_IME_TELUGU_RTS, /* Telugu RTS: Latin words transliterated as typed */
    KB_IME_TELUGU_POTHANA, /* Telugu Pothana: one key per letter */
    KB_IME_TELUGU_APPLE,   /* Telugu Apple: one key per letter */
} kb_ime_t;

/* Input method of the active layout (KB_IME_NONE for plain layouts). */
kb_ime_t kb_layout_ime(void);

/* Input method of the given layout (KB_IME_NONE for plain layouts). */
kb_ime_t kb_layout_ime_of(kb_layout_id_t layout);

/* Returns the UTF-8 string for a given HID keycode + modifier.
 * The returned pointer is valid until the next call.
 * Returns NULL if the keycode does not produce a character.
 * Caps Lock (kb_layout_set_caps_lock()) is applied here.
 *
 * Dead keys (the accent keys of the European layouts) are handled
 * here too, so this call has state: a dead key returns NULL and is
 * remembered; the next character key returns the accented letter
 * ("a" after the acute dead key -> a-acute), the accent itself after
 * Space or the same dead key, or the accent followed by the
 * character when the two do not combine. A key that produces no
 * character drops a pending accent. Call it once per key press. */
const char *kb_layout_translate(uint8_t keycode, uint8_t modifier);

/* True while a dead key waits for the next character (the last
 * kb_layout_translate() call returned NULL for a dead key). */
bool kb_layout_dead_key_pending(void);

/* True when the active layout has an AltGr layer. Right Alt is then
 * AltGr (it types characters) and must not act as Alt for Alt+letter
 * shortcuts; on other layouts either Alt key works. */
bool kb_layout_has_altgr(void);

/* Custom characters: keys of a user keymap (the matrix keyboard's
 * keyboard.json, see matrix_kbd_json.h) that type a character the US
 * layout has no key for are sent as the otherwise unused HID usages
 * KB_LAYOUT_CUSTOM_KEY_FIRST + i, which kb_layout_translate() turns into
 * cps[i] in every layout (without Caps Lock; a pending dead key
 * combines as usual). n = 0 removes them. The array is copied. */
#define KB_LAYOUT_CUSTOM_KEY_FIRST 0xA5
#define KB_LAYOUT_CUSTOM_KEY_COUNT 59     /* 0xA5 .. 0xDF */
void kb_layout_set_custom_chars(const uint32_t *cps, int n);

/* HID keycode of the Caps Lock key. */
#define KB_KEYCODE_CAPS_LOCK 0x39

/* Caps Lock state, as on a PC keyboard: while on, Shift is inverted on
 * letter keys only -- keys whose Shift output is an uppercase letter
 * (A-Z, accented Latin, Cyrillic). Digits, symbols and AltGr are not
 * affected. On the Hebrew layout, whose Shift layer is Latin capitals
 * (SI 1452), Caps Lock therefore types Latin capitals, like Windows.
 * The state is shared by all layouts and keyboards. */
void kb_layout_set_caps_lock(bool on);
bool kb_layout_get_caps_lock(void);

/* True when the active layout uses the Caps Lock key as Backspace
 * (Colemak). The caller translates the key. */
bool kb_layout_caps_is_backspace(void);

/* Get the active keyboard layout */
kb_layout_id_t kb_layout_get(void);

/* Get the display name for a layout (e.g. "US", "UA", "DE", "DE-CH") */
const char *kb_layout_name(kb_layout_id_t layout);

/* Human-readable name of a layout (e.g. "German", "Tamil Typewriter"),
 * for the Active layouts picker. */
const char *kb_layout_long_name(kb_layout_id_t layout);

/* Cycle to the next active layout (see kb_layout_set_active()) and
 * return its id. Layouts excluded from the active set are skipped. */
kb_layout_id_t kb_layout_next(void);

/* Make a layout the current one (e.g. the one saved before a restart).
 * Refuses (returns false, no change) a layout that is not compiled in
 * or not in the active set. */
bool kb_layout_select(kb_layout_id_t layout);

/* Switch to a Latin layout for typing a file or project name, so the
 * name is not written in another script: the current layout if it is
 * Latin, else the first active Latin layout after it in Ctrl+L order,
 * else US even when US is not in the active set. Layouts that go
 * through an input method (VI, JA, Telugu RTS, ...) do not count as
 * Latin here. Returns the layout that was current before, to be given
 * back with kb_layout_restore(). */
kb_layout_id_t kb_layout_force_latin(void);

/* Return to a layout saved by kb_layout_force_latin(). */
void kb_layout_restore(kb_layout_id_t layout);

/* True when the active layout produces right-to-left script (Hebrew) */
bool kb_layout_is_rtl(void);

/* Resolves a HID keycode to the lowercase ASCII letter that Ctrl-combo
 * keyboard shortcuts should match against, given the active layout:
 *  - Latin layouts (US, DE, FR, ...) resolve to whichever letter that
 *    physical key actually produces on the national layout's normal
 *    (unshifted) layer -- not limited to the classic 26-key US letter
 *    block, since a layout can move a Latin letter onto a key that is
 *    a symbol on US. E.g. Ctrl+Z lands on the key printed Z on a
 *    German (QWERTZ) keyboard, not the US Z position; French AZERTY
 *    puts "m" on the semicolon key, so Ctrl+M on a French keyboard is
 *    that key, not the US M position. A key that produces a
 *    non-letter under this layout has no Ctrl-shortcut letter.
 *  - Non-Latin layouts (Ukrainian, Hebrew, ...) fall back to the
 *    classic 26-key US physical letter block (0x04..0x1D), since
 *    there is no national Latin letter to remap the shortcut to --
 *    Ctrl+N keeps working exactly as if the US layout were active.
 * Returns 0 when the keycode has no shortcut letter under these rules. */
char kb_layout_shortcut_char(uint8_t keycode);

/* ------------------------------------------------------------------
 * Active layout set -- the "Active language layouts" user setting.
 *
 * A layout must be compiled in (Kconfig) before it can be part of the
 * active set. kb_layout_next() (Ctrl+L / Win+Space) only cycles through
 * layouts in this set, so users who only need one or two layouts do
 * not have to page through every compiled-in layout to get back to
 * the one they want.
 * ------------------------------------------------------------------ */

/* True when a layout is in the active (rotated) set. */
bool kb_layout_is_active(kb_layout_id_t layout);

/* Number of layouts currently in the active set. Always >= 1. */
int kb_layout_active_count(void);

/* Add or remove a layout from the active set. Refuses to remove the
 * last remaining active layout (returns false, no change) so the
 * set is never empty. If the currently selected layout is removed,
 * switches immediately to the next active layout. */
bool kb_layout_set_active(kb_layout_id_t layout, bool active);

/* Bitmask of the active set (bit N = layout id N), for persistence.
 * 64 bits: the "all" language pack (Linux) has more than 32 layouts. */
uint64_t kb_layout_get_active_mask(void);

/* Restores an active-set bitmask (e.g. loaded from NVS). Bits for
 * layouts that are not compiled in are ignored. If the result would
 * be empty, falls back to the built-in default set. */
void kb_layout_set_active_mask(uint64_t mask);

#ifdef __cplusplus
}
#endif
