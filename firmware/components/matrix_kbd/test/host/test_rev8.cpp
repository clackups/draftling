/*
 * Host test of matrix_kbd with the MicroJournal Rev.8 keymap: presses
 * key combinations on a simulated 8 x 9 diode matrix (the driver's own
 * scan loop drives the columns and reads the rows) and checks the key
 * events it sends. Covers Ctrl+Alt+D (the display-type switch) with
 * both Alt keys, either Shift and the modifiers in every order, and the letter
 * kb_layout_shortcut_char() makes of the D key in every layout.
 */
#include "stub_idf.h"
#include "../../matrix_kbd.cpp"
#include "microjournal_rev8.h"
#include "kb_layout.h"

#include <vector>
#include <algorithm>

static bool s_key_down[KBD_ROWS * KBD_COLS];
static int  s_pin_level[64];
static int  s_scans_left;
static std::vector<kb_event_t> s_events;

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    s_pin_level[pin] = (int)level;
    return ESP_OK;
}

/* A row reads low when a pressed key connects it to a column driven
 * low (through the key's diode). */
int gpio_get_level(gpio_num_t pin)
{
    for (int r = 0; r < KBD_ROWS; r++) {
        if (KBD_ROW_PINS[r] != pin) continue;
        for (int c = 0; c < KBD_COLS; c++) {
            if (s_pin_level[KBD_COL_PINS[c]] == 0 && s_key_down[r * KBD_COLS + c])
                return 0;
        }
        return 1;
    }
    return 1;
}

void vTaskDelay(uint32_t ticks)
{
    (void)ticks;
    if (--s_scans_left <= 0) s_stop = true;
}

static void scans(int n)
{
    s_scans_left = n;
    s_stop = false;
    scan_task(NULL);
}

static void on_event(const kb_event_t *ev) { s_events.push_back(*ev); }

/* The condition process_key_event() in editor_ui.cpp tests. */
static bool is_display_switch(const kb_event_t &ev)
{
    return ev.pressed &&
           (ev.modifier & (KB_MOD_LCTRL | KB_MOD_RCTRL)) &&
           (ev.modifier & (KB_MOD_LALT | KB_MOD_RALT)) &&
           kb_layout_shortcut_char(ev.keycode) == 'd';
}

enum { K_LSHIFT = 44, K_RSHIFT = 56, K_CTRL = 59, K_WIN = 60, K_ALT = 61,
       K_SPACE = 62, K_ALTGR = 63, K_FN = 64, K_D = 33 };

static int s_fail;

/* Press `keys` one by one in this order, then release them all. True
 * when exactly one Ctrl+Alt+D event came out. */
static bool press_combo(const std::vector<int> &keys)
{
    s_events.clear();
    for (int k : keys) { s_key_down[k] = true; scans(3); }
    for (int k : keys) s_key_down[k] = false;
    scans(3);
    int n = 0;
    for (const kb_event_t &ev : s_events) if (is_display_switch(ev)) n++;
    return n == 1;
}

int main()
{
    static const matrix_kbd_config_t cfg = {
        KBD_ROW_PINS, KBD_COL_PINS, KBD_ROWS, KBD_COLS,
        &KBD_LAYERS[0][0], 2, KBD_SHIFT_LAYER, NULL,
    };
    if (matrix_kbd_init(&cfg) != 0) { printf("FAIL: init\n"); return 1; }
    matrix_kbd_set_callback(on_event);
    kb_layout_select(KB_LAYOUT_US);

    /* The keymap's view of the bottom row. */
    struct { int key; const char *name; } row[] = {
        { K_CTRL, "Ctrl" }, { K_WIN, "Win" }, { K_ALT, "Alt" },
        { K_SPACE, "Space" }, { K_ALTGR, "AltGr" }, { K_FN, "Fn" },
        { K_LSHIFT, "LShift" }, { K_RSHIFT, "RShift" }, { K_D, "D" },
    };
    for (auto &k : row) {
        s_events.clear();
        s_key_down[k.key] = true; scans(3);
        s_key_down[k.key] = false; scans(3);
        printf("key %2d %-6s -> ", k.key, k.name);
        if (s_events.empty()) printf("no event (modifier / layer key)\n");
        else printf("HID 0x%02X mods 0x%02X\n", s_events[0].keycode, s_events[0].modifier);
    }

    /* Ctrl + either Alt (+ no Shift / left / right Shift) + D, every
     * order of pressing them. */
    int combos = 0;
    for (int alt : { (int)K_ALT, (int)K_ALTGR }) {
        for (int shift : { -1, (int)K_LSHIFT, (int)K_RSHIFT }) {
            std::vector<int> mods = { K_CTRL, alt };
            if (shift >= 0) mods.push_back(shift);
            std::sort(mods.begin(), mods.end());
            do {
                std::vector<int> keys = mods;
                keys.push_back(K_D);   /* the modifiers first, D last */
                combos++;
                if (!press_combo(keys)) {
                    s_fail++;
                    printf("FAIL: no Ctrl+Alt+D from keys");
                    for (int k : keys) printf(" %d", k);
                    printf("\n");
                }
            } while (std::next_permutation(mods.begin(), mods.end()));
        }
    }
    printf("%d Ctrl+Alt+D key orders checked\n", combos);

    /* Not a display switch: Ctrl+D, Alt+D, Ctrl+Win+D. */
    for (const std::vector<int> &keys : std::vector<std::vector<int>>{
             { K_CTRL, K_D }, { K_ALT, K_D }, { K_ALTGR, K_D }, { K_CTRL, K_WIN, K_D } }) {
        if (press_combo(keys)) { s_fail++; printf("FAIL: switch without Ctrl+Alt\n"); }
    }

    /* The D keycap (HID 0x07) in every layout. */
    for (int l = 0; l < KB_LAYOUT_COUNT; l++) {
        kb_layout_select((kb_layout_id_t)l);
        char c = kb_layout_shortcut_char(0x07);
        if (c != 'd')
            printf("note: %-6s %s: the D keycap is '%c'\n", kb_layout_name((kb_layout_id_t)l),
                   kb_layout_long_name((kb_layout_id_t)l), c ? c : '?');
    }

    printf(s_fail ? "FAILED (%d)\n" : "OK\n", s_fail);
    return s_fail ? 1 : 0;
}
