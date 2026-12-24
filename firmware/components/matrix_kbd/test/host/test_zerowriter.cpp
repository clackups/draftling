/*
 * Host test of matrix_kbd's UART source with the Zerowriter Ink+ keymap
 * (main/boards/zerowriter_ink.h): feeds the bytes the Zerowriter
 * keyboard sends (key numbers, modifier down / up) and checks the key
 * events and the characters kb_layout makes of them. Then the same with
 * the Zerowriter firmware's default keymap.json (JSON_DIR
 * zw_default_keymap.json, from github.com/zerowriter/zerowriter_ink
 * utils/keymaps/keymap.json), and a keymap.json with characters on the
 * Alt, Meta and Ctrl layers.
 */
#include "stub_idf.h"
#include "../../matrix_kbd.cpp"
#include "../../matrix_kbd_json.cpp"
#include "zerowriter_ink.h"
#include "kb_layout.h"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static std::vector<uint8_t> s_in;
static std::vector<kb_event_t> s_events;

static int read_input(void *buf, uint32_t len)
{
    uint32_t n = s_in.size() < len ? (uint32_t)s_in.size() : len;
    memcpy(buf, s_in.data(), n);
    s_in.erase(s_in.begin(), s_in.begin() + n);
    if (s_in.empty()) s_stop = true;
    return (int)n;
}

void vTaskDelay(uint32_t ticks) { (void)ticks; }
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level) { (void)pin; (void)level; return ESP_OK; }
int gpio_get_level(gpio_num_t pin) { (void)pin; return 1; }

static void on_event(const kb_event_t *ev) { s_events.push_back(*ev); }

static void feed(const std::vector<uint8_t> &bytes)
{
    s_events.clear();
    s_in = bytes;
    s_stop = false;
    uart_task(NULL);
}

/* The characters of the press events. */
static std::string typed(void)
{
    std::string out;
    for (const kb_event_t &ev : s_events) {
        if (!ev.pressed) continue;
        const char *c = kb_layout_translate(ev.keycode, ev.modifier);
        if (c) out += c;
    }
    return out;
}

static int s_fail;

static void expect_text(const char *what, const std::vector<uint8_t> &bytes,
                        const char *want)
{
    feed(bytes);
    std::string got = typed();
    printf("%-24s -> \"%s\"\n", what, got.c_str());
    if (got != want) { s_fail++; printf("FAIL: want \"%s\"\n", want); }
}

static void expect_key(const char *what, const std::vector<uint8_t> &bytes,
                       uint8_t hid, uint8_t mods)
{
    feed(bytes);
    int presses = 0, releases = 0;
    bool ok = false;
    for (const kb_event_t &ev : s_events) {
        if (ev.pressed) { presses++; ok = ev.keycode == hid && ev.modifier == mods; }
        else releases++;
    }
    printf("%-24s -> %d press(es), HID 0x%02X mods 0x%02X\n", what, presses,
           presses ? s_events[0].keycode : 0, presses ? s_events[0].modifier : 0);
    if (presses != 1 || releases != 1 || !ok) {
        s_fail++;
        printf("FAIL: want one press + release of HID 0x%02X mods 0x%02X\n", hid, mods);
    }
}

static void base_suite(void)
{
    /* Every printable key, unshifted and with Shift held. */
    std::vector<uint8_t> all, shifted = { 240 };
    for (uint8_t k = 0; k <= 60; k++) {
        if (k == 13 || k == 14 || k == 28 || k == 40 || k == 41 || k == 52 ||
            (k >= 53 && k <= 55) || k >= 57) continue;
        all.push_back(k);
        shifted.push_back(k);
    }
    shifted.push_back(241);
    expect_text("keys 0..56", all,
                "`1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,./ ");
    expect_text("Shift + keys 0..56", shifted,
                "~!@#$%^&*()_+QWERTYUIOP{}|ASDFGHJKL:\"ZXCVBNM<>? ");
    /* A repeated key (the keyboard repeats it itself). */
    expect_text("repeat", { 15, 15, 15 }, "qqq");

    expect_key("Backspace", { 13 }, 0x2A, 0);
    expect_key("Tab", { 14 }, 0x2B, 0);
    expect_key("Caps Lock", { 28 }, 0x39, 0);
    expect_key("Enter", { 40 }, 0x28, 0);
    expect_key("Left", { 57 }, 0x50, 0);
    expect_key("Up", { 58 }, 0x52, 0);
    expect_key("Down", { 59 }, 0x51, 0);
    expect_key("Right", { 60 }, 0x4F, 0);
    expect_key("Ctrl+S", { 242, 30, 243 }, 0x16, KB_MOD_LCTRL);
    expect_key("Alt+I", { 244, 22, 245 }, 0x0C, KB_MOD_LALT);
    expect_key("Ctrl+Shift+Z", { 242, 240, 42, 241, 243 }, 0x1D,
               KB_MOD_LCTRL | KB_MOD_LSHIFT);
    expect_key("Meta+` = Esc", { 246, 0, 247 }, 0x29, 0);
    expect_key("Meta+1 = F1", { 246, 1, 247 }, 0x3A, 0);
    expect_key("Meta+0 = F10", { 246, 10, 247 }, 0x43, 0);
    expect_key("Meta+= = F12", { 246, 12, 247 }, 0x45, 0);
    expect_key("Meta+Backspace = Del", { 246, 13, 247 }, 0x4C, 0);
    expect_key("Meta+Left = Home", { 246, 57, 247 }, 0x4A, 0);
    expect_key("Meta+Right = End", { 246, 60, 247 }, 0x4D, 0);
    expect_key("Meta+Up = PgUp", { 246, 58, 247 }, 0x4B, 0);
    expect_key("Meta+Down = PgDn", { 246, 59, 247 }, 0x4E, 0);
    expect_key("Meta+q = q", { 246, 15, 247 }, 0x14, 0);
    expect_key("Ctrl+Alt+D", { 242, 244, 31, 245, 243 }, 0x07,
               KB_MOD_LCTRL | KB_MOD_LALT);
    /* Meta released: back to the base layer. */
    expect_key("` after Meta", { 246, 247, 0 }, 0x35, 0);
    /* Bytes outside the protocol do nothing. */
    feed({ 61, 100, 200, 239, 248, 255 });
    if (!s_events.empty()) { s_fail++; printf("FAIL: events from unknown bytes\n"); }

}

int main()
{
    static const matrix_kbd_uart_t uart = {
        KBD_UART_NUM, KBD_UART_RX_PIN, KBD_UART_BAUD,
        { KBD_KEY_SHIFT, KBD_KEY_CTRL, KBD_KEY_ALT, KBD_KEY_META },
    };
    static const matrix_kbd_config_t cfg = {
        NULL, NULL, KBD_ROWS, KBD_COLS,
        &KBD_LAYERS[0][0], (uint8_t)(sizeof(KBD_LAYERS) / sizeof(KBD_LAYERS[0])),
        KBD_SHIFT_LAYER, &uart,
    };
    stub_uart_read = read_input;
    if (matrix_kbd_init(&cfg) != 0) { printf("FAIL: init\n"); return 1; }
    matrix_kbd_set_callback(on_event);
    kb_layout_select(KB_LAYOUT_US);

    printf("-- built-in keymap\n");
    base_suite();

    char err[128] = "";
    std::ifstream f(JSON_DIR "/zw_default_keymap.json");
    std::stringstream ss;
    ss << f.rdbuf();
    std::string def = ss.str();
    if (def.empty() ||
        matrix_kbd_json_apply(def.data(), def.size(), MATRIX_KBD_JSON_ZEROWRITER,
                              err, sizeof(err)) != 0) {
        printf("FAIL: default keymap.json: %s\n", err);
        return 1;
    }
    printf("-- Zerowriter default keymap.json\n");
    base_suite();

    /* Characters on the layers: Alt+q e-acute, Shift+Alt+q E-acute,
     * Meta+1 euro (instead of F1), Ctrl+w em dash, a section sign on
     * the ` key; everything else as without them. */
    static const char CUSTOM[] =
        "{ \"keymapNormal\": [\"\\u00a7\"],\n"
        "  \"keymapAlt\": [\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\u00e9\"],\n"
        "  \"keymapShiftAlt\": [\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\u00c9\"],\n"
        "  \"keymapMeta\": [\"\", \"\u20ac\"],\n"
        "  \"keymapCtrl\": [\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\u2014\"] }";
    if (matrix_kbd_json_apply(CUSTOM, strlen(CUSTOM), MATRIX_KBD_JSON_ZEROWRITER,
                              err, sizeof(err)) != 0) {
        printf("FAIL: custom keymap.json: %s\n", err);
        return 1;
    }
    printf("-- custom keymap.json\n");
    expect_text("`", { 0 }, "\xC2\xA7");
    expect_text("Alt+q", { 244, 15, 245 }, "\xC3\xA9");
    expect_text("Shift+Alt+q", { 240, 244, 15, 245, 241 }, "\xC3\x89");
    expect_text("Meta+1", { 246, 1, 247 }, "\xE2\x82\xAC");
    expect_text("Ctrl+w", { 242, 16, 243 }, "\xE2\x80\x94");
    expect_key("Alt+I (shortcut)", { 244, 22, 245 }, 0x0C, KB_MOD_LALT);
    expect_key("Ctrl+S (shortcut)", { 242, 30, 243 }, 0x16, KB_MOD_LCTRL);
    expect_key("Meta+2 = F2", { 246, 2, 247 }, 0x3B, 0);
    expect_key("Meta+Left = Home", { 246, 57, 247 }, 0x4A, 0);
    expect_text("q", { 15 }, "q");
    expect_key("Alt+q has no Alt", { 244, 15, 245 }, KB_LAYOUT_CUSTOM_KEY_FIRST + 1, 0);

    /* Errors: no keymapNormal, an unknown layer. */
    static const char *const BAD[] = {
        "{ \"keymapShift\": [] }",
        "{ \"keymapNormal\": [], \"keymapFn\": [] }",
    };
    for (const char *b : BAD) {
        err[0] = '\0';
        if (matrix_kbd_json_apply(b, strlen(b), MATRIX_KBD_JSON_ZEROWRITER,
                                  err, sizeof(err)) == 0) {
            s_fail++;
            printf("FAIL: accepted %s\n", b);
        } else {
            printf("refused: %s\n", err);
        }
    }

    if (s_fail) { printf("%d FAILED\n", s_fail); return 1; }
    printf("all passed\n");
    return 0;
}
