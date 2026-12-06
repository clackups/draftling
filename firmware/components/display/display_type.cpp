#include "display_type.h"

#include "sdkconfig.h"
#include <nvs.h>
#include <nvs_flash.h>

#if defined(CONFIG_DRAFTLING_DISPLAY_SWITCHABLE)
#define TYPE_COUNT   CONFIG_DRAFTLING_DISPLAY_TYPES
#define TYPE_DEFAULT CONFIG_DRAFTLING_DISPLAY_TYPE_DEFAULT
#else
#define TYPE_COUNT   1
#define TYPE_DEFAULT 1
#endif

static const char *NVS_NS       = "disptype";
static const char *NVS_KEY_TYPE = "type";

/* Frozen for the session, see display_type.h. */
static int s_type = TYPE_DEFAULT;

static int read_saved(void)
{
    int t = TYPE_DEFAULT;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t u = 0;
        if (nvs_get_u8(h, NVS_KEY_TYPE, &u) == ESP_OK &&
            u >= 1 && u <= TYPE_COUNT) {
            t = u;
        }
        nvs_close(h);
    }
    return t;
}

extern "C" void display_type_init(void)
{
    s_type = read_saved();
}

extern "C" int display_type_get(void)
{
    return s_type;
}

extern "C" int display_type_count(void)
{
    return TYPE_COUNT;
}

extern "C" int display_type_select_next(void)
{
    int next = s_type % TYPE_COUNT + 1;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_KEY_TYPE, (uint8_t)next);
        nvs_commit(h);
        nvs_close(h);
    }
    return next;
}
