#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_FAST_REFRESH_OPTION)

#include "display_refresh_mode.h"

#include <nvs.h>
#include <nvs_flash.h>

static const char *NVS_NS       = "epdrefresh";
static const char *NVS_KEY_FAST = "fast";
static const char *NVS_KEY_RED  = "redink";

/* Frozen for the session -- see display_refresh_mode.h. */
static bool s_fast = false;
static bool s_red = false;

static bool read_red(void)
{
    bool v = false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t u = 0;
        if (nvs_get_u8(h, NVS_KEY_RED, &u) == ESP_OK) v = (u != 0);
        nvs_close(h);
    }
    return v;
}

/* Without a saved choice: the board's default. */
static bool read_pending(void)
{
#if CONFIG_DRAFTLING_EPD_FAST_REFRESH_DEFAULT
    bool v = true;
#else
    bool v = false;
#endif
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t u = 0;
        if (nvs_get_u8(h, NVS_KEY_FAST, &u) == ESP_OK) v = (u != 0);
        nvs_close(h);
    }
    return v;
}

extern "C" void display_refresh_mode_init(void)
{
    s_fast = read_pending();
    s_red = read_red();
}

extern "C" bool display_ink_red(void)
{
    return s_red;
}

extern "C" void display_ink_set_red(bool red)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_KEY_RED, red ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

extern "C" bool display_ink_get_pending_red(void)
{
    return read_red();
}

/* Overridden by backends with black / white / red panels. */
extern "C" __attribute__((weak)) bool display_red_ink_supported(void)
{
    return false;
}

extern "C" bool display_refresh_fast(void)
{
    return s_fast;
}

extern "C" void display_refresh_set_fast(bool fast)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_KEY_FAST, fast ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

extern "C" bool display_refresh_get_pending_fast(void)
{
    return read_pending();
}

#endif /* CONFIG_DRAFTLING_DISPLAY_FAST_REFRESH_OPTION */
