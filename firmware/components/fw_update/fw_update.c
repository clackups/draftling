/*
 * Firmware update from a file on the SD card -- see fw_update.h.
 */
#include "fw_update.h"

#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "nvs.h"
#include "sdkconfig.h"

static const char *TAG = "fw_update";

#ifndef DRAFTLING_BOARD_ID
#define DRAFTLING_BOARD_ID "unknown"
#endif

/* ---- Draftling app description ----
 *
 * Placed right after ESP-IDF's esp_app_desc_t at the start of the
 * first image segment, so it sits at a fixed offset in every image
 * file: header, first segment header, esp_app_desc_t. Only add fields
 * at the end; raise format when an old updater must refuse a new
 * image. */
#define DRAFTLING_DESC_MAGIC  0x54465244u   /* "DRFT" */
#define DRAFTLING_DESC_FORMAT 1u

typedef struct {
    uint32_t magic;
    uint32_t format;
    char     board[32];     /* DRAFTLING_BOARD_ID */
    char     pack[16];      /* CONFIG_DRAFTLING_LANG_PACK_NAME */
    uint32_t reserved[8];
} draftling_desc_t;

const __attribute__((section(".rodata_custom_desc"))) draftling_desc_t draftling_custom_desc = {
    .magic  = DRAFTLING_DESC_MAGIC,
    .format = DRAFTLING_DESC_FORMAT,
    .board  = DRAFTLING_BOARD_ID,
    .pack   = CONFIG_DRAFTLING_LANG_PACK_NAME,
};

#define DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))

/* NVS: the version an update replaced and the one it installed, read
 * once on the next boot. */
#define NVS_NS   "fwupdate"
#define NVS_PREV "prev"
#define NVS_NEW  "new"

const char *fw_update_board_id(void) { return draftling_custom_desc.board; }
const char *fw_update_lang_pack(void) { return draftling_custom_desc.pack; }

bool fw_update_supported(void)
{
    return esp_ota_get_next_update_partition(NULL) != NULL;
}

/* The start of an image file: everything check_header() reads. */
typedef struct {
    esp_image_header_t         hdr;
    esp_image_segment_header_t seg;
    esp_app_desc_t             app;
    draftling_desc_t           drf;
} __attribute__((packed)) image_head_t;
_Static_assert(offsetof(image_head_t, app) == DESC_OFFSET, "layout");

/* Check the first n bytes of an image of size bytes; NULL when it is a
 * Draftling image for this board that fits the spare slot, else why
 * not. Fills img (all but path) on success. */
static const char *check_header(const void *buf, size_t n, size_t size,
                                fw_update_image_t *img)
{
    image_head_t head;
    memset(&head, 0, sizeof(head));
    memcpy(&head, buf, n < sizeof(head) ? n : sizeof(head));

    if (n < offsetof(image_head_t, drf) ||
        head.hdr.magic != ESP_IMAGE_HEADER_MAGIC ||
        head.app.magic_word != ESP_APP_DESC_MAGIC_WORD)
        return "not a firmware image";
    if (head.hdr.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID)
        return "the image is for another chip";
    const esp_app_desc_t *own = esp_app_get_description();
    if (strncmp(head.app.project_name, own->project_name, sizeof(own->project_name)) != 0)
        return "not a Draftling image";
    if (n < sizeof(head) || head.drf.magic != DRAFTLING_DESC_MAGIC)
        return "the image is from a release that cannot be installed this way";
    if (head.drf.format > DRAFTLING_DESC_FORMAT)
        return "the image needs a newer updater: install it over USB";
    if (strncmp(head.drf.board, draftling_custom_desc.board, sizeof(head.drf.board)) != 0)
        return "the image is for another board";

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) return "no spare firmware slot";
    if (size < sizeof(head) || size > part->size) return "the image is too large";

    img->size = size;
    snprintf(img->version, sizeof(img->version), "%.*s",
             (int)sizeof(head.app.version), head.app.version);
    snprintf(img->pack, sizeof(img->pack), "%.*s",
             (int)sizeof(head.drf.pack), head.drf.pack);
    return NULL;
}

static const char *check_file(const char *path, fw_update_image_t *img)
{
    FILE *f = fopen(path, "rb");
    if (!f) return "cannot read the file";
    image_head_t head;
    size_t n = fread(&head, 1, sizeof(head), f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (size <= 0) return "not a firmware image";
    const char *bad = check_header(&head, n, (size_t)size, img);
    if (!bad) snprintf(img->path, sizeof(img->path), "%s", path);
    return bad;
}

static bool is_candidate(const char *name)
{
    size_t len = strlen(name);
    return len > 13 && strncasecmp(name, "draftling", 9) == 0 &&
           strcasecmp(name + len - 4, ".bin") == 0;
}

esp_err_t fw_update_find(const char *dir, fw_update_image_t *img, const char **why)
{
    *why = "no firmware file found";
    if (!fw_update_supported()) {
        *why = "this device's partition table has no spare firmware slot";
        return ESP_ERR_NOT_SUPPORTED;
    }
    DIR *d = opendir(dir);
    if (!d) return ESP_ERR_NOT_FOUND;
    esp_err_t ret = ESP_ERR_NOT_FOUND;
    struct dirent *e;
    char path[FW_UPDATE_PATH_MAX];
    memset(img, 0, sizeof(*img));
    while ((e = readdir(d)) != NULL) {
        if (!is_candidate(e->d_name)) continue;
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path))
            continue;
        const char *bad = check_file(path, img);
        if (!bad) { ret = ESP_OK; break; }
        ESP_LOGI(TAG, "%s: %s", e->d_name, bad);
        /* Report the problem of a file that looked like an image (the
         * flasher's bootloader and partition-table files do not). */
        if (strcmp(bad, "not a firmware image") != 0) *why = bad;
    }
    closedir(d);
    return ret;
}

/* ---- Writing an image from a source ---- */

/* Fill buf with exactly n bytes; false on an error or an early end. */
typedef bool (*src_read_fn)(void *src, char *buf, size_t n);

static esp_err_t install_from(const fw_update_image_t *img, src_read_fn rd, void *src,
                              const char *read_error,
                              fw_update_progress_cb_t cb, void *ctx, const char **why)
{
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) { *why = "no spare firmware slot"; return ESP_ERR_NOT_SUPPORTED; }
    /* Internal RAM: the flash write runs with the cache off. */
    const size_t chunk = 4096;
    char *buf = (char *)heap_caps_malloc(chunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) { *why = "out of memory"; return ESP_ERR_NO_MEM; }

    esp_ota_handle_t h = 0;
    bool begun = false;
    esp_err_t err = ESP_OK;
    size_t done = 0;
    int last = -1;
    ESP_LOGI(TAG, "Installing %s (%u bytes) into %s", img->path,
             (unsigned)img->size, part->label);
    while (done < img->size) {
        size_t want = img->size - done < chunk ? img->size - done : chunk;
        if (!rd(src, buf, want)) { err = ESP_FAIL; *why = read_error; break; }
        if (!begun) {
            /* The image may have changed since it was checked: check
             * the first chunk again before anything is erased. */
            fw_update_image_t again;
            const char *bad = check_header(buf, want, img->size, &again);
            if (!bad && strcmp(again.version, img->version) != 0)
                bad = "the image changed while it was being installed";
            if (bad) { err = ESP_ERR_INVALID_VERSION; *why = bad; break; }
            err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h);
            if (err != ESP_OK) { *why = "cannot start the update"; break; }
            begun = true;
        }
        err = esp_ota_write(h, buf, want);
        if (err != ESP_OK) { *why = "cannot write to flash"; break; }
        done += want;
        int pct = (int)((uint64_t)done * 100 / img->size);
        if (cb && pct != last) { cb(pct, ctx); last = pct; }
    }
    if (err != ESP_OK) {
        if (begun) esp_ota_abort(h);
        goto out;
    }
    err = esp_ota_end(h);   /* checks the image: checksum, SHA-256 */
    if (err != ESP_OK) {
        *why = (err == ESP_ERR_OTA_VALIDATE_FAILED) ? "the image is damaged"
                                                    : "cannot finish the update";
        goto out;
    }
    err = esp_ota_set_boot_partition(part);
    if (err != ESP_OK) {
        *why = "cannot switch to the new firmware";
        goto out;
    }

    /* Remember the versions before and after, for the next boot. */
    nvs_handle_t nh;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nh) == ESP_OK) {
        nvs_set_str(nh, NVS_PREV, esp_app_get_description()->version);
        nvs_set_str(nh, NVS_NEW, img->version);
        nvs_commit(nh);
        nvs_close(nh);
    }
    ESP_LOGI(TAG, "Update installed; %s starts on the next boot", part->label);

out:
    free(buf);
    if (err != ESP_OK) ESP_LOGE(TAG, "Update failed: %s (%s)", *why, esp_err_to_name(err));
    return err;
}

static bool file_read(void *src, char *buf, size_t n)
{
    return fread(buf, 1, n, (FILE *)src) == n;
}

esp_err_t fw_update_install(const fw_update_image_t *img,
                            fw_update_progress_cb_t cb, void *ctx,
                            const char **why)
{
    *why = NULL;
    FILE *f = fopen(img->path, "rb");
    if (!f) { *why = "cannot read the file"; return ESP_ERR_NOT_FOUND; }
    esp_err_t err = install_from(img, file_read, f, "read error on the SD card",
                                 cb, ctx, why);
    fclose(f);
    if (err == ESP_OK) {
        /* Not installed again on the next look. */
        char done_path[FW_UPDATE_PATH_MAX + 8];
        snprintf(done_path, sizeof(done_path), "%s.done", img->path);
        remove(done_path);
        if (rename(img->path, done_path) != 0)
            ESP_LOGW(TAG, "Could not rename %s", img->path);
    }
    return err;
}

/* ---- Over the network: the web flasher's manifest ----
 *
 * manifest.json: { "boards": [ { "id": ..., "releases": [ { "tag",
 * "parts": [ { "path", "offset" } ], "languagePacks": [ { "id",
 * "parts" } ] } ] } ] }. The newest release is the first one; its app
 * image is the part that is not the bootloader, partition table or
 * otadata. Paths are relative to the manifest's folder. */

#define MANIFEST_MAX (512 * 1024)
#define NET_TIMEOUT_MS 20000

/* A minimal JSON reader: just enough to walk the manifest. */
typedef struct { const char *p, *end; } js_t;

static void js_ws(js_t *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t'))
        j->p++;
}

static bool js_peek(js_t *j, char c) { js_ws(j); return j->p < j->end && *j->p == c; }

static bool js_eat(js_t *j, char c)
{
    if (!js_peek(j, c)) return false;
    j->p++;
    return true;
}

/* A string into out (escapes other than \" \\ \/ are kept as they
 * are: the names looked for have none); out may be NULL. *cut (may be
 * NULL) tells whether it did not fit. */
static bool js_str_cut(js_t *j, char *out, size_t n, bool *cut)
{
    if (cut) *cut = false;
    if (!js_eat(j, '"')) return false;
    size_t k = 0;
    while (j->p < j->end && *j->p != '"') {
        char c = *j->p++;
        if (c == '\\' && j->p < j->end) {
            char e = *j->p++;
            c = (e == '"' || e == '\\' || e == '/') ? e : '?';
        }
        if (out && k + 1 < n) out[k++] = c;
        else if (out && cut) *cut = true;
    }
    if (out && n) out[k] = '\0';
    return js_eat(j, '"');
}

/* A string value: one that does not fit fails, since a path or tag cut
 * short would point at another file. */
static bool js_str(js_t *j, char *out, size_t n)
{
    bool cut = false;
    return js_str_cut(j, out, n, &cut) && !cut;
}

static bool js_skip(js_t *j, int depth)
{
    if (depth > 32) return false;
    js_ws(j);
    if (j->p >= j->end) return false;
    char c = *j->p;
    if (c == '"') return js_str(j, NULL, 0);
    if (c == '{' || c == '[') {
        char close = (c == '{') ? '}' : ']';
        j->p++;
        if (js_eat(j, close)) return true;
        do {
            if (c == '{') {
                if (!js_str(j, NULL, 0) || !js_eat(j, ':')) return false;
            }
            if (!js_skip(j, depth + 1)) return false;
        } while (js_eat(j, ','));
        return js_eat(j, close);
    }
    while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']' &&
           *j->p != ' ' && *j->p != '\n' && *j->p != '\r' && *j->p != '\t')
        j->p++;   /* number, true, false, null */
    return true;
}

/* Walk the members of an object: for each key, cb is called with the
 * reader at its value and must consume it. */
typedef bool (*js_member_fn)(js_t *j, const char *key, void *ctx);

static bool js_object(js_t *j, js_member_fn cb, void *ctx)
{
    if (!js_eat(j, '{')) return false;
    if (js_eat(j, '}')) return true;
    char key[32];
    do {
        /* A longer key is one we do not know: cut short, it matches
         * none of ours and its value is skipped. */
        if (!js_str_cut(j, key, sizeof(key), NULL) || !js_eat(j, ':')) return false;
        if (!cb(j, key, ctx)) return false;
    } while (js_eat(j, ','));
    return js_eat(j, '}');
}

/* Walk the elements of an array: cb consumes each one. */
typedef bool (*js_elem_fn)(js_t *j, int index, void *ctx);

static bool js_array(js_t *j, js_elem_fn cb, void *ctx)
{
    if (!js_eat(j, '[')) return false;
    if (js_eat(j, ']')) return true;
    int i = 0;
    do {
        if (!cb(j, i++, ctx)) return false;
    } while (js_eat(j, ','));
    return js_eat(j, ']');
}

typedef struct {
    char path[FW_UPDATE_PATH_MAX];   /* the app image found */
} parts_ctx_t;

static bool part_member(js_t *j, const char *key, void *ctx)
{
    if (strcmp(key, "path") != 0) return js_skip(j, 0);
    char path[FW_UPDATE_PATH_MAX];
    if (!js_str(j, path, sizeof(path))) return false;
    size_t len = strlen(path);
    static const char *const not_app[] = {
        "-bootloader.bin", "-partition-table.bin", "-otadata.bin",
    };
    if (len < 4 || strcmp(path + len - 4, ".bin") != 0) return true;
    for (size_t i = 0; i < sizeof(not_app) / sizeof(not_app[0]); i++) {
        size_t sl = strlen(not_app[i]);
        if (len >= sl && strcmp(path + len - sl, not_app[i]) == 0) return true;
    }
    snprintf(((parts_ctx_t *)ctx)->path, sizeof(((parts_ctx_t *)ctx)->path), "%s", path);
    return true;
}

static bool part_elem(js_t *j, int i, void *ctx)
{
    (void)i;
    return js_peek(j, '{') ? js_object(j, part_member, ctx) : js_skip(j, 0);
}

typedef struct {
    char id[24];
    parts_ctx_t parts;
} pack_ctx_t;

static bool pack_member(js_t *j, const char *key, void *ctx)
{
    pack_ctx_t *pc = (pack_ctx_t *)ctx;
    if (strcmp(key, "id") == 0) {
        /* Another board's or pack's long id must not spoil the list:
         * one that does not fit just matches nothing. */
        bool cut;
        if (!js_str_cut(j, pc->id, sizeof(pc->id), &cut)) return false;
        if (cut) pc->id[0] = '\0';
        return true;
    }
    if (strcmp(key, "parts") == 0) return js_array(j, part_elem, &pc->parts);
    return js_skip(j, 0);
}

typedef struct {
    const char *pack;      /* the language pack wanted */
    bool        found;     /* its app image is in path */
    char        tag[32];
    char        path[FW_UPDATE_PATH_MAX];
} rel_ctx_t;

static bool pack_elem(js_t *j, int i, void *ctx)
{
    (void)i;
    rel_ctx_t *rc = (rel_ctx_t *)ctx;
    pack_ctx_t pc;
    memset(&pc, 0, sizeof(pc));
    if (!js_object(j, pack_member, &pc)) return false;
    if (strcmp(pc.id, rc->pack) == 0 && pc.parts.path[0]) {
        snprintf(rc->path, sizeof(rc->path), "%s", pc.parts.path);
        rc->found = true;
    }
    return true;
}

static bool release_member(js_t *j, const char *key, void *ctx)
{
    rel_ctx_t *rc = (rel_ctx_t *)ctx;
    if (strcmp(key, "tag") == 0) return js_str(j, rc->tag, sizeof(rc->tag));
    if (strcmp(key, "parts") == 0) {
        parts_ctx_t pc = { "" };
        if (!js_array(j, part_elem, &pc)) return false;
        if (strcmp(rc->pack, "default") == 0 && pc.path[0]) {
            snprintf(rc->path, sizeof(rc->path), "%s", pc.path);
            rc->found = true;
        }
        return true;
    }
    if (strcmp(key, "languagePacks") == 0) return js_array(j, pack_elem, rc);
    return js_skip(j, 0);
}

static bool release_elem(js_t *j, int i, void *ctx)
{
    /* Only the newest (first) release. */
    return i == 0 ? js_object(j, release_member, ctx) : js_skip(j, 0);
}

typedef struct {
    rel_ctx_t   rel;
    bool        board_seen;
    bool        is_ours;   /* the board object being read */
    const char *rel_at;    /* its "releases" value, read once id is known */
} board_ctx_t;

static bool board_member(js_t *j, const char *key, void *ctx)
{
    board_ctx_t *bc = (board_ctx_t *)ctx;
    if (strcmp(key, "id") == 0) {
        char id[48];
        bool cut;
        if (!js_str_cut(j, id, sizeof(id), &cut)) return false;
        bc->is_ours = !cut && strcmp(id, draftling_custom_desc.board) == 0;
        return true;
    }
    if (strcmp(key, "releases") == 0) {
        js_ws(j);
        bc->rel_at = j->p;
        return js_skip(j, 0);
    }
    return js_skip(j, 0);
}

static bool board_elem(js_t *j, int i, void *ctx)
{
    (void)i;
    board_ctx_t *bc = (board_ctx_t *)ctx;
    bc->is_ours = false;
    bc->rel_at = NULL;
    if (!js_object(j, board_member, bc)) return false;
    if (bc->is_ours && !bc->board_seen && bc->rel_at) {
        bc->board_seen = true;
        js_t r = { bc->rel_at, j->end };
        return js_array(&r, release_elem, &bc->rel);
    }
    return true;
}

static bool root_member(js_t *j, const char *key, void *ctx)
{
    if (strcmp(key, "boards") == 0) return js_array(j, board_elem, ctx);
    return js_skip(j, 0);
}

/* The response's Content-Range, caught as its header arrives:
 * esp_http_client_get_header() reads the request's headers, not the
 * response's. */
typedef struct { char content_range[64]; } net_resp_t;

static esp_err_t net_event(esp_http_client_event_t *e)
{
    net_resp_t *r = (net_resp_t *)e->user_data;
    if (r && e->event_id == HTTP_EVENT_ON_HEADER && e->header_key && e->header_value &&
        strcasecmp(e->header_key, "Content-Range") == 0)
        snprintf(r->content_range, sizeof(r->content_range), "%s", e->header_value);
    return ESP_OK;
}

static esp_http_client_handle_t net_open(const char *url, const char *range, net_resp_t *resp)
{
    esp_http_client_config_t cfg = {0};
    cfg.url = url;
    cfg.event_handler = net_event;
    cfg.user_data = resp;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = NET_TIMEOUT_MS;
    cfg.buffer_size = 4096;
    cfg.buffer_size_tx = 1024;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    esp_http_client_set_header(c, "User-Agent", "draftling-updater");
    esp_http_client_set_header(c, "Accept-Encoding", "identity");
    if (range) esp_http_client_set_header(c, "Range", range);
    if (esp_http_client_open(c, 0) != ESP_OK) {
        esp_http_client_cleanup(c);
        return NULL;
    }
    return c;
}

static void net_close(esp_http_client_handle_t c)
{
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
}

static bool net_read(void *src, char *buf, size_t n)
{
    esp_http_client_handle_t c = (esp_http_client_handle_t)src;
    size_t got = 0;
    while (got < n) {
        int r = esp_http_client_read(c, buf + got, (int)(n - got));
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

/* The app image's URL in the manifest at manifest_url, for this board
 * and language pack. */
static esp_err_t manifest_find(const char *manifest_url, char *url, size_t url_size,
                               char *tag, size_t tag_size, const char **why)
{
    esp_http_client_handle_t c = net_open(manifest_url, NULL, NULL);
    if (!c) { *why = "cannot connect to the update server"; return ESP_FAIL; }
    int64_t len = esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    if (status != 200) {
        net_close(c);
        *why = "the update server has no list of firmware";
        return ESP_FAIL;
    }
    size_t cap = (len > 0 && len < MANIFEST_MAX) ? (size_t)len : MANIFEST_MAX;
    char *buf = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (char *)malloc(cap);
    if (!buf) { net_close(c); *why = "out of memory"; return ESP_ERR_NO_MEM; }
    size_t n = 0;
    while (n < cap) {
        int r = esp_http_client_read(c, buf + n, (int)(cap - n));
        if (r <= 0) break;
        n += (size_t)r;
    }
    net_close(c);
    if (len > MANIFEST_MAX) {
        free(buf);
        *why = "the firmware list is too large";
        return ESP_ERR_INVALID_SIZE;
    }
    if (len > 0 && n != (size_t)len) {
        free(buf);
        *why = "the download of the firmware list broke off";
        return ESP_FAIL;
    }

    board_ctx_t bc;
    memset(&bc, 0, sizeof(bc));
    bc.rel.pack = draftling_custom_desc.pack;
    js_t j = { buf, buf + n };
    bool ok = js_object(&j, root_member, &bc);
    free(buf);
    if (!ok) { *why = "the firmware list cannot be read"; return ESP_FAIL; }
    if (!bc.board_seen) { *why = "the update server has no firmware for this board"; return ESP_ERR_NOT_FOUND; }
    if (!bc.rel.found) {
        *why = "the latest release has no image of this language pack";
        return ESP_ERR_NOT_FOUND;
    }

    /* Relative to the manifest's folder. */
    const char *slash = strrchr(manifest_url, '/');
    int base = slash ? (int)(slash - manifest_url + 1) : 0;
    if (snprintf(url, url_size, "%.*s%s", base, manifest_url, bc.rel.path) >= (int)url_size) {
        *why = "the image's address is too long";
        return ESP_ERR_INVALID_SIZE;
    }
    snprintf(tag, tag_size, "%s", bc.rel.tag);
    return ESP_OK;
}

esp_err_t fw_update_net_find(fw_update_image_t *img, const char **why)
{
    *why = NULL;
    memset(img, 0, sizeof(*img));
    if (!fw_update_supported()) {
        *why = "this device's partition table has no spare firmware slot";
        return ESP_ERR_NOT_SUPPORTED;
    }
    char url[FW_UPDATE_PATH_MAX], tag[32];
    esp_err_t err = manifest_find(CONFIG_DRAFTLING_FW_UPDATE_MANIFEST_URL, url, sizeof(url),
                                  tag, sizeof(tag), why);
    if (err != ESP_OK) return err;
    ESP_LOGI(TAG, "Latest release %s: %s", tag, url);

    /* The image's start: header, app and Draftling descriptions. */
    char range[32];
    snprintf(range, sizeof(range), "bytes=0-%u", (unsigned)(sizeof(image_head_t) - 1));
    net_resp_t resp = { "" };
    esp_http_client_handle_t c = net_open(url, range, &resp);
    if (!c) { *why = "cannot connect to the update server"; return ESP_FAIL; }
    int64_t len = esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    size_t size = 0;
    if (status == 206) {
        /* Content-Range: bytes 0-343/2257312 */
        const char *t = strrchr(resp.content_range, '/');
        if (t) size = (size_t)strtoul(t + 1, NULL, 10);
        if (size == 0) {
            net_close(c);
            ESP_LOGW(TAG, "206 without a usable Content-Range (\"%s\")", resp.content_range);
            *why = "the update server did not say how large the image is";
            return ESP_FAIL;
        }
    } else if (status == 200 && len > 0) {
        size = (size_t)len;   /* no ranges: read the start, then stop */
    } else {
        net_close(c);
        ESP_LOGW(TAG, "%s: HTTP %d", url, status);
        *why = "the image is missing on the update server";
        return ESP_ERR_NOT_FOUND;
    }
    image_head_t head;
    bool got = net_read(c, (char *)&head, sizeof(head));
    net_close(c);
    if (!got) {
        *why = "the download broke off";
        return ESP_FAIL;
    }
    const char *bad = check_header(&head, sizeof(head), size, img);
    if (bad) { *why = bad; return ESP_ERR_INVALID_VERSION; }
    snprintf(img->path, sizeof(img->path), "%s", url);
    return ESP_OK;
}

esp_err_t fw_update_net_install(const fw_update_image_t *img,
                                fw_update_progress_cb_t cb, void *ctx,
                                const char **why)
{
    *why = NULL;
    esp_http_client_handle_t c = net_open(img->path, NULL, NULL);
    if (!c) { *why = "cannot connect to the update server"; return ESP_FAIL; }
    int64_t len = esp_http_client_fetch_headers(c);
    if (esp_http_client_get_status_code(c) != 200 || len != (int64_t)img->size) {
        net_close(c);
        *why = "the image changed on the update server, try again";
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = install_from(img, net_read, c, "the download broke off",
                                 cb, ctx, why);
    net_close(c);
    return err;
}

fw_update_boot_t fw_update_boot_done(char *ver, size_t ver_size)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (run && esp_ota_get_state_partition(run, &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "New firmware accepted (%s)", run->label);
    }

    if (ver && ver_size) ver[0] = '\0';
    fw_update_boot_t res = FW_UPDATE_BOOT_NORMAL;
    nvs_handle_t nh;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nh) != ESP_OK) return res;
    char prev[32] = "", want[32] = "";
    size_t lp = sizeof(prev), lw = sizeof(want);
    if (nvs_get_str(nh, NVS_NEW, want, &lw) == ESP_OK) {
        nvs_get_str(nh, NVS_PREV, prev, &lp);
        const char *own = esp_app_get_description()->version;
        /* Running the version installed: updated. Anything else: the
         * bootloader went back to the old one (rollback). */
        if (strncmp(own, want, sizeof(want)) == 0) {
            res = FW_UPDATE_BOOT_UPDATED;
            if (ver) snprintf(ver, ver_size, "%s", prev);
        } else {
            res = FW_UPDATE_BOOT_ROLLED_BACK;
            if (ver) snprintf(ver, ver_size, "%s", want);
        }
        nvs_erase_key(nh, NVS_NEW);
        nvs_erase_key(nh, NVS_PREV);
        nvs_commit(nh);
    }
    nvs_close(nh);
    return res;
}
