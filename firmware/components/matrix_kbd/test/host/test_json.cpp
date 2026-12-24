/*
 * Host test of keyboard.json (matrix_kbd_json.cpp) on a simulated key
 * matrix: BOARD_HEADER is the board's header (microjournal_rev6.h or
 * microjournal_rev8.h), JSON_DIR the folder of the upstream default
 * keymaps (rev6_default.json, rev8_default.json, from the Micro
 * Journal user guides). Keys are pressed through the driver's own
 * scan loop and the events are typed through kb_layout (US), as the
 * editor does.
 */
#include "stub_idf.h"
#include "../../matrix_kbd.cpp"
#include "../../matrix_kbd_json.cpp"
#include BOARD_HEADER
#include "kb_layout.h"

#include <string>
#include <vector>

static bool s_key_down[KBD_ROWS * KBD_COLS];
static int  s_pin_level[64];
static int  s_scans_left;
static std::vector<kb_event_t> s_events;
static int  s_fail;

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    s_pin_level[pin] = (int)level;
    return ESP_OK;
}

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

/* Press keys in order, release them all; what the presses type. A key
 * without text shows as <HID usage> with +S / +C / +A for Shift, Ctrl,
 * Alt. */
static std::string press(const std::vector<int> &keys)
{
    s_events.clear();
    for (int k : keys) { s_key_down[k] = true; scans(3); }
    for (int k : keys) s_key_down[k] = false;
    scans(3);
    std::string out;
    for (const kb_event_t &ev : s_events) {
        if (!ev.pressed) continue;
        bool ctl = ev.modifier & (KB_MOD_LCTRL | KB_MOD_RCTRL | KB_MOD_LALT |
                                  KB_MOD_RALT | KB_MOD_LGUI | KB_MOD_RGUI);
        const char *t = ctl ? NULL : kb_layout_translate(ev.keycode, ev.modifier);
        if (t && (unsigned char)t[0] >= 0x20) { out += t; continue; }
        char b[24];
        snprintf(b, sizeof(b), "<%02X%s%s%s>", ev.keycode,
                 (ev.modifier & (KB_MOD_LSHIFT | KB_MOD_RSHIFT)) ? "+S" : "",
                 (ev.modifier & (KB_MOD_LCTRL | KB_MOD_RCTRL)) ? "+C" : "",
                 (ev.modifier & (KB_MOD_LALT | KB_MOD_RALT)) ? "+A" : "");
        out += b;
    }
    return out;
}

static void check(const char *what, const std::vector<int> &keys, const char *want)
{
    std::string got = press(keys);
    if (got != want) {
        s_fail++;
        printf("FAIL: %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want);
    }
}

static std::string read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("FAIL: cannot read %s\n", path); exit(1); }
    std::string s;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}

static bool apply_json(const std::string &json, std::string *err = NULL)
{
    char e[128] = "";
    int rc = matrix_kbd_json_apply(json.data(), json.size(), MATRIX_KBD_JSON_MICROJOURNAL, e, sizeof(e));
    if (err) *err = e;
    return rc == 0;
}

static void expect_error(const char *json, const char *want)
{
    std::string err;
    if (apply_json(json, &err)) {
        s_fail++;
        printf("FAIL: accepted: %s\n", json);
    } else if (err.find(want) == std::string::npos) {
        s_fail++;
        printf("FAIL: error \"%s\", want \"%s\"\n", err.c_str(), want);
    } else {
        printf("error ok: %s\n", err.c_str());
    }
}

/* A main layer: key 0 = e0, key 1 = e1, key 2 = LOWER, the rest "". */
static std::string main_layer(const char *e0, const char *e1, const char *extra = "")
{
    std::string s = std::string("{\"main\": [") + e0 + ", " + e1 + ", \"LOWER\"";
    for (int i = 3; i < KBD_ROWS * KBD_COLS; i++) s += ", \"\"";
    return s + "]" + extra + "}";
}

int main()
{
    static const matrix_kbd_config_t cfg = {
        KBD_ROW_PINS, KBD_COL_PINS, KBD_ROWS, KBD_COLS,
        &KBD_LAYERS[0][0], (uint8_t)(sizeof(KBD_LAYERS) / sizeof(KBD_LAYERS[0])),
        KBD_SHIFT_LAYER, NULL,
    };
    if (matrix_kbd_init(&cfg) != 0) { printf("FAIL: init\n"); return 1; }
    matrix_kbd_set_callback(on_event);
    kb_layout_select(KB_LAYOUT_US);

#if KBD_COLS == 12
    /* MicroJournal Rev.6: 4 x 12, keys in reading order. */
    enum { MENU = 0, Q = 1, P = 10, BSPC = 11, BSLS = 12, A = 13, LSHIFT = 24,
           LOWER = 40, SPC = 41, LEFT = 43, ENTER = 47 };
    check("built-in Esc", { MENU }, "<29>");
    if (!apply_json(read_file(JSON_DIR "/rev6_default.json"))) {
        printf("FAIL: rev6_default.json\n");
        return 1;
    }
    check("MENU", { MENU }, "<3A>");
    check("q", { Q }, "q");
    check("Shift q", { LSHIFT, Q }, "Q");
    check("Lower q", { LOWER, Q }, "1");
    check("Lower Shift q", { LOWER, LSHIFT, Q }, "!");
    check("Lower Shift p", { LOWER, LSHIFT, P }, ")");
    check("backslash", { BSLS }, "\\");
    check("Shift backslash", { LSHIFT, BSLS }, "|");
    check("Backspace", { BSPC }, "<2A>");
    check("Shift Backspace = DEL", { LSHIFT, BSPC }, "<4C>");
    check("Left", { LEFT }, "<50>");
    check("Shift Left = HOME", { LSHIFT, LEFT }, "<4A>");
    check("Enter", { ENTER }, "<28>");
    check("Shift Enter keeps Shift", { LSHIFT, ENTER }, "<28+S>");
    check("Space", { SPC }, " ");
    check("a", { A }, "a");
    kb_layout_set_caps_lock(true);
    check("Caps a", { A }, "A");
    check("Caps Shift a", { LSHIFT, A }, "a");
    kb_layout_set_caps_lock(false);

    /* Characters, Ctrl, one-shot Alt. */
    std::string js = main_layer("151", "\"\\u00e8\"",
        ", \"lower\": [\"CTRL\", \"q\", \"LOWER\"]");
    if (!apply_json(js)) { printf("FAIL: custom\n"); return 1; }
    check("151 = em dash", { MENU }, "\xE2\x80\x94");
    check("\\u00e8", { Q }, "\xC3\xA8");
    {
        /* Lower (key 2) makes key 0 Ctrl and key 1 'q': Ctrl+q. */
        std::string got = press({ 2, MENU, Q });
        if (got != "<14+C>") { s_fail++; printf("FAIL: Ctrl q: %s\n", got.c_str()); }
    }

    /* The Rev.6 example of docs/microjournal.md (keyboard.json section). */
    if (!apply_json(read_file(JSON_DIR "/rev6_example.json"))) {
        printf("FAIL: rev6_example.json\n");
        return 1;
    }
    check("example: Esc", { MENU }, "<29>");
    check("example: Lower menu", { LOWER, MENU }, "<3A>");
    check("example: Lower ] = em dash", { LOWER, 39 }, "\xE2\x80\x94");
    check("example: Lower [ = Tab", { LOWER, 38 }, "<2B>");
    check("example: Shift Left selects", { LSHIFT, LEFT }, "<50+S>");
    {
        /* One-shot Ctrl: Lower + -, let go, then s. */
        press({ LOWER, 36 });
        std::string got = press({ 14 });   /* s */
        if (got != "<16+C>") { s_fail++; printf("FAIL: one-shot Ctrl s: %s\n", got.c_str()); }
    }
#else
    /* MicroJournal Rev.8: keys 0..68 in reading order. */
    enum { ESC = 0, ONE = 1, BSPC = 13, TAB = 15, Q = 16, ENTER = 28, CAPS = 30,
           QUOT = 41, LSHIFT = 44, CTRL = 59, SPACE = 62, LEFT = 66, ENC = 69 };
    check("built-in Ctrl q", { CTRL, Q }, "<14+C>");
    if (!apply_json(read_file(JSON_DIR "/rev8_default.json"))) {
        printf("FAIL: rev8_default.json\n");
        return 1;
    }
    check("Esc", { ESC }, "<29>");
    check("1", { ONE }, "1");
    check("Shift 1", { LSHIFT, ONE }, "!");
    check("Tab = space", { TAB }, " ");
    check("q", { Q }, "q");
    check("Shift q", { LSHIFT, Q }, "Q");
    check("Caps = 0", { CAPS }, "");
    check("quote key", { QUOT }, "\"");
    check("Shift quote key", { LSHIFT, QUOT }, "'");
    check("Backspace", { BSPC }, "<2A>");
    check("Enter", { ENTER }, "<28>");
    check("Space", { SPACE }, " ");
    check("Left", { LEFT }, "<50>");
    check("Shift Left selects", { LSHIFT, LEFT }, "<50+S>");
    check("Alt 1 = FILE1", { CTRL, ONE }, "");
    check("Alt q", { CTRL, Q }, "q");
    check("encoder: past the end", { ENC }, "");

    std::string js = main_layer("\"\\u2014\"", "\"\xC3\xA9\"",
        ", \"alt\": [\"MENU\", 233], \"alt-shift\": [\"\", 201]");
    if (!apply_json(js)) { printf("FAIL: custom\n"); return 1; }
    check("em dash", { ESC }, "\xE2\x80\x94");
    check("e-acute (UTF-8)", { ONE }, "\xC3\xA9");
    check("Shift e-acute: no main-shift", { LSHIFT, ONE }, "\xC3\xA9");
#endif

    /* Back to the board's keymap. */
    matrix_kbd_json_unload();
#if KBD_COLS == 12
    check("built-in again", { MENU }, "<29>");
#else
    check("built-in again", { CTRL, Q }, "<14+C>");
#endif

    expect_error("{}", "no \"main\" layer");
    expect_error("{\"main\": [\"q\", \"BOGUS\"]}", "unknown key \"BOGUS\"");
    expect_error("{\"main\": [\"q\"], \"upper\": []}", "unknown layer");
    expect_error("{\"main\": [\"q\" \"w\"]}", "']' expected");
    expect_error("{\"main\": [\"q\"]} x", "text after the end");
    expect_error("{\"main\": [1.5]}", "bad number");
    {
        std::string big = "{\"main\": [";
        for (int i = 0; i <= KBD_ROWS * KBD_COLS; i++) big += i ? ", \"a\"" : "\"a\"";
        expect_error((big + "]}").c_str(), "more than");
        /* main and main-shift full of different Cyrillic letters. */
        std::string many = "{";
        for (int l = 0; l < 2; l++) {
            many += l ? "], \"main-shift\": [" : "\"main\": [";
            for (int i = 0; i < KBD_ROWS * KBD_COLS; i++) {
                char b[16];
                snprintf(b, sizeof(b), "%s%d", i ? ", " : "", 0x400 + l * 128 + i);
                many += b;
            }
        }
        expect_error((many + "]}").c_str(), "special characters");
    }
    /* A failed load leaves the keymap as it was. */
#if KBD_COLS == 12
    check("unchanged after errors", { MENU }, "<29>");
#else
    check("unchanged after errors", { CTRL, Q }, "<14+C>");
#endif

    printf(s_fail ? "FAILED (%d)\n" : "OK\n", s_fail);
    return s_fail ? 1 : 0;
}
