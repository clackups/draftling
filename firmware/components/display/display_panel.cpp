#include "display_panel.h"

#include "sdkconfig.h"

/* See display_panel.h. */
static int s_width  = CONFIG_DRAFTLING_DISPLAY_WIDTH;
static int s_height = CONFIG_DRAFTLING_DISPLAY_HEIGHT;

extern "C" void display_panel_set_size(int width, int height)
{
    if (width > 0 && height > 0) {
        s_width  = width;
        s_height = height;
    }
}

extern "C" int display_panel_width(void)
{
    return s_width;
}

extern "C" int display_panel_height(void)
{
    return s_height;
}
