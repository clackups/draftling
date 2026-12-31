#include <cstdio>
#include <cstring>
#include "sdkconfig.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include "lvgl.h"

#include "lvgl_port.h"
#include "display.h"

static const char *TAG = "LvglPort";

#define LVGL_TICK_PERIOD_MS    5
#define LVGL_TASK_MAX_DELAY_MS 500
#if defined(CONFIG_DRAFTLING_DISPLAY_RLCD) || defined(CONFIG_DRAFTLING_DISPLAY_GRAY) || \
    defined(CONFIG_DRAFTLING_DISPLAY_SSD2677) || defined(CONFIG_DRAFTLING_DISPLAY_SPI2HDMI)
/* Respect the editor's 20 ms key timer instead of imposing a 50 ms
 * polling floor: fast displays, and an e-paper one whose refresh runs
 * on a task of its own. */
#define LVGL_TASK_MIN_DELAY_MS 5
#else
#define LVGL_TASK_MIN_DELAY_MS 50
#endif
#define BYTES_PER_PIXEL        2   /* LV_COLOR_FORMAT_RGB565 */

static SemaphoreHandle_t s_lvgl_mux = NULL;

/* User-requested display rotation (DRAFTLING_DISPLAY_ROTATE_ANGLE).
 * LVGL v9.2's lv_display_set_rotation only swaps the reported
 * horizontal / vertical resolution -- it does NOT rotate the
 * rendered buffer before handing it to the flush callback. We
 * therefore software-rotate each partial tile here, in flush_cb,
 * before pushing it to the display backend.
 *
 * s_phys_w / s_phys_h are the panel dimensions in the
 * pre-user-rotation (backend-native) orientation; flush_cb maps
 * the LVGL-coordinate tile back into this space.
 *
 * s_rotate_deg is the *effective* rotation used by flush_cb. It is
 * the build-time base rotation (s_base_rotate_deg, from
 * DRAFTLING_DISPLAY_ROTATE_ANGLE) optionally combined with a runtime
 * 180-degree flip toggled from the editor's Settings menu
 * (draftling_lvgl_port_set_flip180). A 180 flip never changes the
 * reported panel resolution, so it can be applied at runtime without
 * rebuilding the LVGL widget tree -- only a full repaint is needed. */
static int       s_base_rotate_deg = 0;
static bool      s_flip180         = false;
static int       s_rotate_deg = 0;
/* One LVGL display per panel; the first is LVGL's default display. */
#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
#define PORT_DISPLAYS 2
#else
#define PORT_DISPLAYS 1
#endif
static lv_display_t *s_disp[PORT_DISPLAYS] = {};
static int       s_phys_w     = 0;
static int       s_phys_h     = 0;
static uint16_t *s_rot_buf    = NULL;
static size_t    s_rot_buf_px = 0;

/* "2x scale" setting (display_scale.h): 1 or 2. LVGL renders into a
 * canvas of (s_phys_w / s_scale) x (s_phys_h / s_scale); flush_cb
 * rotates each tile in that scaled frame, then expands every pixel into
 * an s_scale x s_scale block (s_scale_buf) before pushing it. */
static int       s_scale        = 1;
static uint16_t *s_scale_buf    = NULL;
static size_t    s_scale_buf_px = 0;

/* Grow a PSRAM tile buffer to hold at least px_count pixels. */
static uint16_t *ensure_tile_buf(uint16_t **buf, size_t *cap, size_t px_count)
{
    if (px_count > *cap) {
        if (*buf) heap_caps_free(*buf);
        *buf = (uint16_t *)heap_caps_malloc(px_count * sizeof(uint16_t),
                                            MALLOC_CAP_SPIRAM);
        assert(*buf);
        *cap = px_count;
    }
    return *buf;
}

/* Expand an RGB565 tile (w x h) so every pixel becomes an
 * s x s block; dst is (w * s) x (h * s). */
static void upscale_tile_rgb565(const uint16_t *src, uint16_t *dst,
                                int w, int h, int s)
{
    int dst_w = w * s;
    for (int j = 0; j < h; j++) {
        const uint16_t *srow = src + (size_t)j * w;
        uint16_t *drow = dst + (size_t)j * s * dst_w;
        for (int i = 0; i < w; i++) {
            uint16_t c = srow[i];
            for (int k = 0; k < s; k++) drow[i * s + k] = c;
        }
        for (int r = 1; r < s; r++) {
            memcpy(drow + (size_t)r * dst_w, drow, (size_t)dst_w * sizeof(uint16_t));
        }
    }
}

/* The two LVGL draw buffers per display handed to lv_display_set_buffers(). Kept
 * so draftling_lvgl_port_clear_buffers() can wipe stale rendered
 * pixels out of BOTH of them (see that function for why the panel
 * framebuffer alone is not enough). */
static uint8_t  *s_draw_buf1[PORT_DISPLAYS] = {};
static uint8_t  *s_draw_buf2[PORT_DISPLAYS] = {};
static size_t    s_draw_buf_size = 0;

/* Rotate an RGB565 tile (w x h) in src by 90 / 180 / 270 degrees CW
 * into dst. Caller guarantees dst has enough room for w*h pixels. */
static void rotate_tile_rgb565(const uint16_t *src, uint16_t *dst,
                               int w, int h, int rotate_deg)
{
    switch (rotate_deg) {
    case 90: {
        /* (i, j) -> (h - 1 - j, i); dest is h wide, w tall */
        int dst_w = h;
        for (int j = 0; j < h; j++) {
            int di = h - 1 - j;
            const uint16_t *srow = src + (size_t)j * w;
            for (int i = 0; i < w; i++) {
                dst[(size_t)i * dst_w + di] = srow[i];
            }
        }
        break;
    }
    case 180: {
        /* (i, j) -> (w - 1 - i, h - 1 - j) */
        for (int j = 0; j < h; j++) {
            const uint16_t *srow = src + (size_t)j * w;
            uint16_t *drow = dst + (size_t)(h - 1 - j) * w;
            for (int i = 0; i < w; i++) {
                drow[w - 1 - i] = srow[i];
            }
        }
        break;
    }
    case 270: {
        /* (i, j) -> (j, w - 1 - i); dest is h wide, w tall */
        int dst_w = h;
        for (int j = 0; j < h; j++) {
            const uint16_t *srow = src + (size_t)j * w;
            for (int i = 0; i < w; i++) {
                dst[(size_t)(w - 1 - i) * dst_w + j] = srow[i];
            }
        }
        break;
    }
    default:
        break;
    }
}

/* Translate the lvgl_port's rotation angle (s_rotate_deg, the sense
 * used by rotate_tile_rgb565() / map_area_to_physical() above) into the
 * lv_display_set_rotation() argument.
 *
 * flush_cb rotates each tile itself, with a rotation sense OPPOSITE to
 * LVGL's own lv_display_rotate_area() / lv_display_rotate_point(). We
 * still have to call lv_display_set_rotation() -- LVGL needs it to swap
 * the reported resolution for the widget tree, and (the subtle part) it
 * is also what LVGL uses to rotate incoming touch points in
 * indev_pointer_proc() (lv_display_rotate_point(); the only consumer
 * here, since we never enable matrix_rotation). So feed LVGL the
 * MIRRORED quarter turn: 90 <-> 270, with 0 and 180 unchanged. Then
 * lv_display_rotate_point()'s physical->logical map is the exact
 * inverse of flush_cb's logical->physical pixel map, and a tap lands
 * where the finger is in every orientation (portrait included). */
static lv_display_rotation_t lvgl_rotation_for_port_deg(int port_deg)
{
    switch ((360 - ((port_deg % 360) + 360) % 360) % 360) {
    case 90:  return LV_DISPLAY_ROTATION_90;
    case 180: return LV_DISPLAY_ROTATION_180;
    case 270: return LV_DISPLAY_ROTATION_270;
    default:  return LV_DISPLAY_ROTATION_0;
    }
}

/* Map the LVGL (logical, post-rotation) tile area to physical panel
 * coordinates and dimensions. */
static void map_area_to_physical(const lv_area_t *area, int rotate_deg,
                                 int phys_w, int phys_h,
                                 int *px, int *py, int *pw, int *ph)
{
    int x1 = area->x1, y1 = area->y1, x2 = area->x2, y2 = area->y2;
    int w  = x2 - x1 + 1;
    int h  = y2 - y1 + 1;

    switch (rotate_deg) {
    case 90:
        *px = phys_w - 1 - y2;
        *py = x1;
        *pw = h;
        *ph = w;
        break;
    case 180:
        *px = phys_w - 1 - x2;
        *py = phys_h - 1 - y2;
        *pw = w;
        *ph = h;
        break;
    case 270:
        *px = y1;
        *py = phys_h - 1 - x2;
        *pw = h;
        *ph = w;
        break;
    default:
        *px = x1;
        *py = y1;
        *pw = w;
        *ph = h;
        break;
    }
}

extern "C" void draftling_lvgl_port_map_to_physical(int x, int y, int w, int h,
                                                    int *px, int *py, int *pw, int *ph)
{
    lv_area_t area;
    area.x1 = x;
    area.y1 = y;
    area.x2 = x + w - 1;
    area.y2 = y + h - 1;
    map_area_to_physical(&area, s_rotate_deg, s_phys_w / s_scale,
                         s_phys_h / s_scale, px, py, pw, ph);
    *px *= s_scale;
    *py *= s_scale;
    *pw *= s_scale;
    *ph *= s_scale;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *color_map)
{
    int w = area->x2 - area->x1 + 1;
    int h = area->y2 - area->y1 + 1;
    bool last = lv_display_flush_is_last(disp);

#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
    display_select(disp == s_disp[0] ? 0 : 1);
#endif

    /* Software-rotate the tile into the backend-native panel
     * orientation, then translate the area to physical coords. The
     * RLCD per-pixel fallback further down also needs rotated
     * coordinates, so we always do the mapping when a user rotation
     * is configured. */
    int phys_x = area->x1, phys_y = area->y1, phys_w = w, phys_h = h;
    uint8_t *push_buf = color_map;

    if (s_rotate_deg == 90 || s_rotate_deg == 180 || s_rotate_deg == 270) {
        size_t px_count = (size_t)w * (size_t)h;
        ensure_tile_buf(&s_rot_buf, &s_rot_buf_px, px_count);
        rotate_tile_rgb565((const uint16_t *)color_map, s_rot_buf,
                           w, h, s_rotate_deg);
        push_buf = (uint8_t *)s_rot_buf;
        /* With the 2x scale on, rotate in the scaled-down panel frame;
         * the upscale below then moves it to physical coordinates. */
        map_area_to_physical(area, s_rotate_deg, s_phys_w / s_scale,
                             s_phys_h / s_scale,
                             &phys_x, &phys_y, &phys_w, &phys_h);
    }

    if (s_scale > 1) {
        size_t px_count = (size_t)phys_w * phys_h * s_scale * s_scale;
        ensure_tile_buf(&s_scale_buf, &s_scale_buf_px, px_count);
        upscale_tile_rgb565((const uint16_t *)push_buf, s_scale_buf,
                            phys_w, phys_h, s_scale);
        push_buf = (uint8_t *)s_scale_buf;
        phys_x *= s_scale;
        phys_y *= s_scale;
        phys_w *= s_scale;
        phys_h *= s_scale;
    }

    /* Fast path: if the backend supports it, push the LVGL RGB565
     * framebuffer directly to the panel without going through our
     * per-pixel 1-bpp conversion. The epdiy and color LCD backends
     * use this, as does the RLCD 2x4-pixel layout (not the Rev.8 type 1
     * module, which uses the per-pixel path below). */
    if (display_push_rgb565(phys_x, phys_y, phys_w, phys_h, push_buf)) {
        /* LVGL may slice a single dirty region into multiple
         * draw-buffer-sized chunks (in PARTIAL render mode) or invalidate
         * several disjoint regions in one cycle. Only trigger the panel
         * refresh on the final chunk so all pushes accumulate into a
         * single dirty bounding box and produce a single e-paper
         * refresh - otherwise the user sees the same screen update
         * twice (once for the cursor and once for the title bar) on
         * every keystroke. */
        if (last) {
            display_flush();
        }
        lv_disp_flush_ready(disp);
        return;
    }

    /* push_buf is already rotated and scaled into the physical
     * rectangle (phys_x, phys_y, phys_w, phys_h). */
    const uint16_t *buf = (const uint16_t *)push_buf;
    for (int y = 0; y < phys_h; y++) {
        for (int x = 0; x < phys_w; x++) {
#if defined(CONFIG_DRAFTLING_DISPLAY_COLOR)
            /* Color backends should always have handled the push via
             * display_push_rgb565() above; reaching here means the
             * backend declined a region we cannot otherwise convert
             * faithfully (we have no per-pixel color setter). Drop
             * the per-pixel call so we do not collapse the color
             * image to monochrome. */
            (void)x; (void)y; (void)buf;
#else
            uint8_t color = (*buf < 0x7FFF) ? 0x00 : 0xFF;
            display_set_pixel(phys_x + x, phys_y + y, color);
#endif
            buf++;
        }
    }
    if (last) {
        display_flush();
    }
    lv_disp_flush_ready(disp);
}

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
/* No periodic tick timer: it would end every light sleep after 5 ms. */
static TaskHandle_t s_lvgl_task = NULL;
static void (*s_wake_hook)(void) = NULL;

static uint32_t tick_get_cb(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

extern "C" void draftling_lvgl_port_wake(void)
{
    if (s_lvgl_task) xTaskNotifyGive(s_lvgl_task);
}

extern "C" void draftling_lvgl_port_set_wake_hook(void (*hook)(void))
{
    s_wake_hook = hook;
}
#else
static void tick_cb(void *arg)
{
    lv_tick_inc(LVGL_TICK_PERIOD_MS);
}
#endif

static void lvgl_task(void *arg)
{
    uint32_t delay_ms = LVGL_TASK_MAX_DELAY_MS;
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    bool woken = false;
#endif
    for (;;) {
        if (draftling_lvgl_port_lock(-1)) {
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
            if (woken && s_wake_hook) s_wake_hook();
#endif
            delay_ms = lv_timer_handler();
            draftling_lvgl_port_unlock();
        }
        if (delay_ms > LVGL_TASK_MAX_DELAY_MS) delay_ms = LVGL_TASK_MAX_DELAY_MS;
        if (delay_ms < LVGL_TASK_MIN_DELAY_MS) delay_ms = LVGL_TASK_MIN_DELAY_MS;
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
        /* With keys arriving faster than they are drawn, a notification
         * is always waiting: give the idle task its turn all the same
         * (task watchdog, light sleep). */
        if (woken) vTaskDelay(pdMS_TO_TICKS(LVGL_TASK_MIN_DELAY_MS));
        woken = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(delay_ms)) > 0;
#else
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
#endif
    }
}

#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
/* Backends that cannot check their panels: both are there (display.h). */
extern "C" __attribute__((weak)) int display_count(void) { return 2; }
extern "C" __attribute__((weak)) int display_present(int) { return DISPLAY_UNCHECKED; }
#endif

/* Create the LVGL display of panel idx, width x height before rotation. */
static void create_display(int idx, int width, int height)
{
    lv_display_t *disp = lv_display_create(width, height);
    s_disp[idx] = disp;
    /* LVGL v9 defaults to LV_COLOR_FORMAT_RGB888 (4 bytes per pixel).
     * Our flush path expects RGB565, and BYTES_PER_PIXEL below is
     * sized for RGB565. Declare it explicitly before allocating
     * buffers; otherwise LVGL writes 4-byte pixels into a half-sized
     * buffer and the panel renders mangled, ~4x-shrunk content. */
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flush_cb);

    /* Apply display rotation (see lvgl_rotation_for_port_deg for why
     * this is the mirrored quarter turn, not s_rotate_deg directly). */
    lv_display_set_rotation(disp, lvgl_rotation_for_port_deg(s_rotate_deg));

#if defined(CONFIG_DRAFTLING_DISPLAY_RLCD) || \
    defined(CONFIG_DRAFTLING_DISPLAY_EPD) || \
    defined(CONFIG_DRAFTLING_DISPLAY_GRAY) || \
    defined(CONFIG_DRAFTLING_DISPLAY_COLOR)
    /* RLCD / e-paper / grey / colour LCD path: use PARTIAL render mode so flush_cb is
     * called once per invalidated rectangle with a tightly-packed
     * pixel buffer. This lets the display backend issue a partial
     * e-paper refresh of just the changed region (typically the
     * cursor or a single edited line) instead of repainting all
     * 540x960 pixels and running the full grayscale waveform on
     * every keystroke.
     *
     * AXS15231B color LCDs use the same PARTIAL mode: the backend
     * keeps an RGB565 framebuffer in PSRAM and streams just the
     * dirty rectangle over QSPI on every flush, avoiding a full
     * panel repaint per keystroke.
     *
     * A draw buffer sized to ~1/8 of the screen is enough to hold any
     * single LVGL invalidated region the editor produces (status bar,
     * a line of text, a dialog box) in one flush.
     *
     * The size is a multiple of LV_DRAW_BUF_ALIGN: LVGL fits as many
     * rows as the size holds, but its reshape of the buffer to those
     * rows asks for the size rounded up to the alignment and fails
     * otherwise, and the rows are then drawn with the previous area's
     * stride (possible with odd screen margins or 2x scale). */
    size_t buf_size = LV_ROUND_UP((size_t)width * height * BYTES_PER_PIXEL / 8,
                                  LV_DRAW_BUF_ALIGN);
    uint8_t *buf1 = (uint8_t *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM);
    uint8_t *buf2 = (uint8_t *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM);
    assert(buf1 && buf2);
    lv_display_set_buffers(disp, buf1, buf2, buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
#else
    size_t buf_size = LV_ROUND_UP((size_t)width * height * BYTES_PER_PIXEL,
                                  LV_DRAW_BUF_ALIGN);
    uint8_t *buf1 = (uint8_t *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM);
    uint8_t *buf2 = (uint8_t *)heap_caps_malloc(buf_size, MALLOC_CAP_SPIRAM);
    assert(buf1 && buf2);
    lv_display_set_buffers(disp, buf1, buf2, buf_size, LV_DISPLAY_RENDER_MODE_FULL);
#endif
    s_draw_buf1[idx] = buf1;
    s_draw_buf2[idx] = buf2;
    s_draw_buf_size  = buf_size;
}

extern "C" void draftling_lvgl_port_init(int width, int height, int rotate_deg,
                                         int scale)
{
    /* Stash the user-requested rotation and the backend-native panel
     * dimensions so flush_cb can software-rotate each LVGL tile back
     * into physical panel coordinates (LVGL v9.2 swaps the reported
     * horizontal/vertical resolution after lv_display_set_rotation
     * but does not rotate the rendered buffer for us). */
    s_base_rotate_deg = (rotate_deg % 360 + 360) % 360;
    if (s_base_rotate_deg != 0 && s_base_rotate_deg != 90 &&
        s_base_rotate_deg != 180 && s_base_rotate_deg != 270) {
        s_base_rotate_deg = 0;
    }
    s_flip180    = false;
    s_rotate_deg = s_base_rotate_deg;
    s_phys_w = width;
    s_phys_h = height;
    s_scale  = (scale == 2) ? 2 : 1;
    /* LVGL renders into the scaled-down canvas; flush_cb expands it. */
    width  /= s_scale;
    height /= s_scale;

    /* Recursive mutex so a task that already holds it can call
     * draftling_lvgl_port_lock() again without deadlocking. The "Sleep now"
     * menu path is the motivating case: it runs inside the LVGL
     * timer/key handler (mutex held) and then calls
     * standby_enter_sleep() -> pre_sleep_autosave(), which itself
     * takes draftling_lvgl_port_lock() to wipe the panel to white before deep
     * sleep. With a plain mutex the second take would block forever
     * and the screen would never get the white frame. */
    s_lvgl_mux = xSemaphoreCreateRecursiveMutex();
    lv_init();

#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
    const int displays = display_count();   /* 1: the other did not respond */
#else
    const int displays = 1;
#endif
    for (int i = 0; i < displays; i++) create_display(i, width, height);
    lv_display_set_default(s_disp[0]);

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    lv_tick_set_cb(tick_get_cb);
#else
    /* Tick timer */
    esp_timer_create_args_t timer_args = {};
    timer_args.callback = tick_cb;
    timer_args.name     = "lvgl_tick";
    esp_timer_handle_t timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, LVGL_TICK_PERIOD_MS * 1000));
#endif

    /* The editor renders (and, with Devanagari, Bengali or Telugu, shapes text
     * through HarfBuzz: about 1.3 KB of stack per call) in this task. */
#ifdef CONFIG_DRAFTLING_HAS_INDIC_SHAPING
    const uint32_t lvgl_stack = 12 * 1024;
#else
    const uint32_t lvgl_stack = 8 * 1024;
#endif
#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
    xTaskCreatePinnedToCore(lvgl_task, "LVGL", lvgl_stack, NULL, 5, &s_lvgl_task, 0);
#else
    xTaskCreatePinnedToCore(lvgl_task, "LVGL", lvgl_stack, NULL, 5, NULL, 0);
#endif
    ESP_LOGI(TAG, "LVGL port initialized (%d x %dx%d, rotation=%d, scale=%d)",
             displays, width, height, s_rotate_deg, s_scale);
}

#if defined(CONFIG_DRAFTLING_DISPLAY_DUAL)
extern "C" lv_display_t *draftling_lvgl_port_second_display(void)
{
    return s_disp[1];
}
#endif

/* Runtime 180-degree flip toggle.
 *
 * The effective rotation handed to LVGL and flush_cb is the build-time
 * base rotation optionally combined with an extra 180 degrees. A 180
 * flip leaves the reported horizontal/vertical resolution unchanged
 * (unlike a 90/270 swap), so the LVGL widget tree does not need to be
 * rebuilt -- we just update lv_display_set_rotation, recompute the
 * effective rotation used by flush_cb's software-rotate path, and
 * invalidate the active screen so the whole panel repaints in the new
 * orientation. Safe to call from the LVGL task context (e.g. the
 * Settings key handler), which already holds the LVGL lock. */
extern "C" void draftling_lvgl_port_set_flip180(bool flip)
{
    if (!s_disp[0]) return;
    if (s_flip180 == flip) return;
    s_flip180    = flip;
    s_rotate_deg = (s_base_rotate_deg + (flip ? 180 : 0)) % 360;

    for (lv_display_t *d : s_disp)
        if (d) lv_display_set_rotation(d, lvgl_rotation_for_port_deg(s_rotate_deg));

    /* Repaint everything in the new orientation. display_clear() also
     * flags the next flush as a full refresh on backends that track
     * it, clearing any residue the rotated layout does not overwrite. */
    display_clear(0xFF);
    for (lv_display_t *d : s_disp) if (d) lv_obj_invalidate(lv_display_get_screen_active(d));
    ESP_LOGI(TAG, "Display flip180=%d (effective rotation=%d)",
             (int)flip, s_rotate_deg);
}

/* Wipe both LVGL draw buffers so no stale rendered pixels survive a
 * layout change (e.g. a base-font-size change that resizes every
 * widget on every screen).
 *
 * On the reflective-LCD path LVGL runs in LV_DISPLAY_RENDER_MODE_FULL
 * with two screen-sized buffers that it alternates between frames. When
 * only part of a screen is invalidated, LVGL renders the dirty region
 * into the back buffer and reuses the rest of that buffer's previous
 * (now stale) contents, then flushes the whole buffer to the panel. If
 * a buffer still holds a frame drawn with the OLD font geometry, those
 * stale pixels reappear as garbage the next time that buffer is flushed
 * -- for example after re-opening a file. Clearing the panel
 * framebuffer alone (display_clear) does not fix this because the stale
 * pixels live inside LVGL's own buffers. Zeroing both buffers here
 * forces a clean slate for whichever buffer LVGL flushes next.
 *
 * Must be called with the LVGL lock held (the Settings key handler
 * runs in the LVGL task context, which already holds it). */
extern "C" void draftling_lvgl_port_clear_buffers(void)
{
    for (uint8_t *b : s_draw_buf1) if (b) memset(b, 0, s_draw_buf_size);
    for (uint8_t *b : s_draw_buf2) if (b) memset(b, 0, s_draw_buf_size);
}

extern "C" bool draftling_lvgl_port_lock(int timeout_ms)
{
    TickType_t t = (timeout_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTakeRecursive(s_lvgl_mux, t) == pdTRUE;
}

extern "C" void draftling_lvgl_port_unlock(void)
{
    xSemaphoreGiveRecursive(s_lvgl_mux);
}
