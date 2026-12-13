#include "wifi_file_server.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <inttypes.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <esp_cpu.h>
#include <esp_err.h>
#include <esp_http_server.h>
#include <esp_netif.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <mdns.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include "sd_card.h"
#include "wifi_manager.h"

extern const unsigned char _binary_index_html_start[];
extern const unsigned char _binary_index_html_end[];

static const char *TAG = "WiFiFileServer";

static constexpr size_t PATH_MAX_LEN = 384;
static constexpr size_t FULL_PATH_MAX = 512;
static constexpr size_t QUERY_MAX_LEN = 1024;
static constexpr size_t FORM_MAX_LEN = 8192;
static constexpr size_t IO_CHUNK = 4096;
static constexpr int ZIP_MAX_ENTRIES = 256;
static constexpr int ZIP_MAX_DEPTH = 16;
static constexpr uint64_t MAX_UPLOAD_BYTES = UINT32_MAX;

static constexpr EventBits_t EVENT_STOP = BIT0;

/* Password: PASSWORD_LEN characters of PASSWORD_ALPHABET, generated on
 * the device, or one the user typed (USER_PASSWORD_MIN..PASSWORD_MAX
 * printable ASCII characters, the WPA2 passphrase rules), kept in NVS
 * (namespace "websrv", key "passwd"; "pwuser" = 1 for the user's own).
 * It protects the web pages in both modes and is the WPA2 key of the
 * access point. The user's own password is never shown: not on the
 * screen, not in a QR code, not in a redirect. */
static constexpr size_t PASSWORD_LEN = 8;
static constexpr size_t USER_PASSWORD_MIN = 8;
static constexpr size_t PASSWORD_MAX = 63;
static const char PASSWORD_ALPHABET[] = "abcdefghijklmnopqrstuvwxyz0123456789";
static const char *NVS_NS = "websrv";
static const char *NVS_KEY_PASSWORD = "passwd";
static const char *NVS_KEY_USER = "pwuser";
static const char *NVS_KEY_THEME = "theme";
static const char *NVS_KEY_MDNS_STA = "mdnssta";

/* Sessions: a random token in an HttpOnly, SameSite=Strict cookie.
 * SameSite=Strict keeps the browser from sending it with requests that
 * other sites start (CSRF); the Host check below stops DNS rebinding. */
static constexpr int SESSION_MAX = 4;
static constexpr size_t SESSION_TOKEN_LEN = 32;       /* hex characters */
static constexpr int64_t SESSION_IDLE_US = 12LL * 3600 * 1000000;
#define SESSION_COOKIE "dsid"
static constexpr int LOGIN_FREE_FAILURES = 3;
static constexpr int64_t LOGIN_DELAY_US = 2LL * 1000000;
static constexpr int64_t LOGIN_LOCKOUT_US = 60LL * 1000000;
static constexpr int LOGIN_LOCKOUT_FAILURES = 10;

typedef struct {
    char name[PATH_MAX_LEN + 1];
    uint32_t crc;
    uint32_t size;
    uint32_t offset;
    bool directory;
} zip_entry_t;

static httpd_handle_t s_httpd;
static bool s_mdns_initialized_here;
static bool s_mdns_service_added_here;
static bool s_mdns_available;
static TaskHandle_t s_task;
static EventGroupHandle_t s_events;
static volatile wifi_file_server_state_t s_state = WIFI_FILE_SERVER_STOPPED;
static wifi_file_server_mode_t s_requested_mode = WIFI_FILE_SERVER_MODE_AP;
static wifi_file_server_mode_t s_active_mode = WIFI_FILE_SERVER_MODE_AP;
static bool s_sta_connected_before_start;
static char s_ip[20] = "";
static char s_ssid[34] = "";
static char s_error[96] = "";
static char s_password[PASSWORD_MAX + 1] = "";
static bool s_password_user;   /* s_password is the user's own */

typedef struct {
    char token[SESSION_TOKEN_LEN + 1];
    int64_t last_used_us;
    /* The IPv4 address the session logged in from (0 = unknown). The
     * phone's connectivity checks carry no cookie, so the access point
     * answers them as "online" only for an address with a session. */
    uint32_t client_v4;
} session_t;

/* Touched only by the HTTP server task (handlers run one at a time) and
 * by server_task after httpd_stop(). */
static session_t s_sessions[SESSION_MAX];
static int s_login_failures;
static int64_t s_login_blocked_until_us;
static portMUX_TYPE s_state_mux = portMUX_INITIALIZER_UNLOCKED;

static void stop_network(bool exiting);
static bool ap_mode_active(void);
static esp_err_t redirect_to_page(httpd_req_t *req);
static esp_err_t captive_probe_success(httpd_req_t *req);
static bool is_captive_probe(const char *uri);
static char *read_form_body(httpd_req_t *req);

static void set_state(wifi_file_server_state_t state, const char *error = NULL)
{
    portENTER_CRITICAL(&s_state_mux);
    s_state = state;
    if (error) {
        snprintf(s_error, sizeof(s_error), "%s", error);
    } else if (state != WIFI_FILE_SERVER_ERROR) {
        s_error[0] = '\0';
    }
    portEXIT_CRITICAL(&s_state_mux);
}

static void set_network_info(const char *ip, const char *ssid,
                             wifi_file_server_mode_t mode)
{
    portENTER_CRITICAL(&s_state_mux);
    snprintf(s_ip, sizeof(s_ip), "%s", ip ? ip : "");
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid ? ssid : "");
    s_active_mode = mode;
    portEXIT_CRITICAL(&s_state_mux);
}

static void clear_network_info(void)
{
    portENTER_CRITICAL(&s_state_mux);
    s_ip[0] = '\0';
    s_ssid[0] = '\0';
    portEXIT_CRITICAL(&s_state_mux);
}

static bool copy_checked(char *out, size_t out_size, const char *value)
{
    if (!out || out_size == 0 || !value) return false;
    size_t n = strlen(value);
    if (n >= out_size) return false;
    memcpy(out, value, n + 1);
    return true;
}

/* A random value in [0, bound). esp_random() is a true RNG while the
 * radio (WiFi or Bluetooth) runs; the cycle counter, sampled when the
 * user asked for the password, is mixed in for the boards where neither
 * runs at that moment. Rejection sampling keeps the result unbiased. */
static uint32_t random_below(uint32_t bound, uint32_t salt)
{
    uint32_t limit = UINT32_MAX - (UINT32_MAX % bound);
    for (;;) {
        uint32_t v = esp_random() ^ salt;
        salt = salt * 2654435761u + (uint32_t)esp_cpu_get_cycle_count();
        if (v < limit) return v % bound;
    }
}

static void make_password(char *out)
{
    uint32_t salt = (uint32_t)esp_cpu_get_cycle_count() ^
                    (uint32_t)esp_timer_get_time();
    for (size_t i = 0; i < PASSWORD_LEN; i++)
        out[i] = PASSWORD_ALPHABET[random_below(sizeof(PASSWORD_ALPHABET) - 1, salt)];
    out[PASSWORD_LEN] = '\0';
}

static bool password_well_formed(const char *pw)
{
    if (strlen(pw) != PASSWORD_LEN) return false;
    for (const char *p = pw; *p; p++)
        if (!strchr(PASSWORD_ALPHABET, *p)) return false;
    return true;
}

/* The user's own: what a WPA2 passphrase may be (8..63 printable ASCII
 * characters), without a space at either end, which the page's login
 * field trims. */
static bool user_password_well_formed(const char *pw)
{
    size_t n = strlen(pw);
    if (n < USER_PASSWORD_MIN || n > PASSWORD_MAX) return false;
    for (const char *p = pw; *p; p++)
        if (*p < 0x20 || *p > 0x7E) return false;
    return pw[0] != ' ' && pw[n - 1] != ' ';
}

static esp_err_t store_password(const char *pw, bool user)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_str(handle, NVS_KEY_PASSWORD, pw);
    if (err == ESP_OK) err = nvs_set_u8(handle, NVS_KEY_USER, user ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

static void set_password(const char *pw, bool user)
{
    portENTER_CRITICAL(&s_state_mux);
    snprintf(s_password, sizeof(s_password), "%s", pw);
    s_password_user = user;
    portEXIT_CRITICAL(&s_state_mux);
}

/* Load the password from NVS into s_password, generating and storing a
 * new one when there is none (or a damaged one). */
static esp_err_t load_password(void)
{
    char pw[PASSWORD_MAX + 8] = "";
    uint8_t user = 0;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        size_t sz = sizeof(pw);
        err = nvs_get_str(handle, NVS_KEY_PASSWORD, pw, &sz);
        if (err == ESP_OK && nvs_get_u8(handle, NVS_KEY_USER, &user) != ESP_OK)
            user = 0;
        nvs_close(handle);
    }
    bool ok = user ? user_password_well_formed(pw) : password_well_formed(pw);
    if (err != ESP_OK || !ok) {
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND &&
            err != ESP_ERR_NVS_INVALID_LENGTH)
            return err;
        user = 0;
        make_password(pw);
        err = store_password(pw, false);
        if (err != ESP_OK) return err;
    }
    set_password(pw, user != 0);
    memset(pw, 0, sizeof(pw));
    return ESP_OK;
}

static bool url_decode_range(const char *input, size_t length,
                             char *out, size_t out_size, bool allow_newline = false)
{
    if (!input || !out || out_size == 0) return false;
    size_t used = 0;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)input[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            if (i + 2 >= length) return false;
            int hi = hex(input[i + 1]), lo = hex(input[i + 2]);
            if (hi < 0 || lo < 0) return false;
            c = (unsigned char)((hi << 4) | lo);
            i += 2;
        }
        if ((c < 0x20 && !(allow_newline && c == '\n')) ||
            c == 0x7f || c == '\0' || used + 1 >= out_size) return false;
        out[used++] = (char)c;
    }
    out[used] = '\0';
    return true;
}

static bool url_decode(const char *input, char *out, size_t out_size)
{
    return input && url_decode_range(input, strlen(input), out, out_size);
}

static bool get_query_value(httpd_req_t *req, const char *key,
                            char *out, size_t out_size, bool required)
{
    char query[QUERY_MAX_LEN];
    char encoded[QUERY_MAX_LEN];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        out[0] = '\0';
        return !required;
    }
    if (httpd_query_key_value(query, key, encoded, sizeof(encoded)) != ESP_OK) {
        out[0] = '\0';
        return !required;
    }
    return url_decode(encoded, out, out_size);
}

static bool get_form_value(const char *form, const char *key,
                           char *out, size_t out_size, bool required)
{
    size_t key_len = strlen(key);
    const char *field = form;
    while (field && *field) {
        const char *end = strchr(field, '&');
        size_t field_len = end ? (size_t)(end - field) : strlen(field);
        const char *equals = static_cast<const char *>(memchr(field, '=', field_len));
        if (equals && (size_t)(equals - field) == key_len &&
            memcmp(field, key, key_len) == 0) {
            return url_decode_range(equals + 1,
                field_len - (size_t)(equals + 1 - field), out, out_size,
                strcmp(key, "paths") == 0);
        }
        field = end ? end + 1 : NULL;
    }
    out[0] = '\0';
    return !required;
}

static bool hidden_component(const char *component)
{
    return component[0] == '.';
}

/* One name of a path. FatFs takes '\\' as a separator as well as '/',
 * so a backslash would smuggle "proj\\.git\\config" past the
 * hidden-name check; ':' could name a drive. The characters FAT does not
 * allow, control characters, and the leading / trailing spaces and
 * trailing dots FAT silently drops (" .git", "x." == "x") are refused
 * too, so the name checked is the name the card stores. */
static bool component_allowed(const char *c)
{
    size_t len = strlen(c);
    if (len == 0 || hidden_component(c)) return false;  /* ".", "..", ".git" */
    if (c[0] == ' ' || c[len - 1] == ' ' || c[len - 1] == '.') return false;
    for (const unsigned char *p = (const unsigned char *)c; *p; p++) {
        if (*p < 0x20 || *p == 0x7f || strchr("\\:*?\"<>|", *p)) return false;
    }
    return true;
}

static bool valid_relative_path(const char *relative, bool allow_root)
{
    if (!relative || strlen(relative) > PATH_MAX_LEN) return false;
    if (!relative[0]) return allow_root;
    if (relative[0] == '/' || relative[strlen(relative) - 1] == '/') return false;

    const char *part = relative;
    while (*part) {
        const char *end = strchr(part, '/');
        size_t len = end ? (size_t)(end - part) : strlen(part);
        if (len == 0 || len > 255) return false;
        char component[256];
        memcpy(component, part, len);
        component[len] = '\0';
        if (!component_allowed(component)) return false;
        if (!end) break;
        part = end + 1;
    }
    return true;
}

static bool resolve_path(const char *relative, char *full, size_t full_size,
                         bool allow_root)
{
    if (!valid_relative_path(relative, allow_root)) return false;
    const char *mount = sd_card_get_mount_point();
    if (!mount || !mount[0]) return false;
    int n = relative[0]
        ? snprintf(full, full_size, "%s/%s", mount, relative)
        : snprintf(full, full_size, "%s", mount);
    return n > 0 && (size_t)n < full_size;
}

static bool is_supported_text(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".md") ||
                   !strcasecmp(dot, ".fountain") || !strcasecmp(dot, ".cfg"));
}

/* FAT names are case-insensitive: "Proj" contains "proj/sub". */
static bool path_is_within(const char *base, const char *candidate)
{
    size_t n = strlen(base);
    if (strlen(candidate) < n) return false;
    return strncasecmp(base, candidate, n) == 0 &&
           (candidate[n] == '\0' || candidate[n] == '/');
}

static bool parent_directory(const char *path, char *parent, size_t parent_size)
{
    if (!copy_checked(parent, parent_size, path)) return false;
    char *slash = strrchr(parent, '/');
    if (!slash) return false;
    if (slash == parent) slash[1] = '\0';
    else *slash = '\0';
    return true;
}

static bool make_upload_temp(const char *destination, char *temporary, size_t size)
{
    char parent[FULL_PATH_MAX];
    const char *base = strrchr(destination, '/');
    if (!base || !parent_directory(destination, parent, sizeof(parent))) return false;
    base++;
    for (int attempt = 0; attempt < 8; attempt++) {
        uint32_t nonce = esp_random();
        int n = snprintf(temporary, size, "%s/.%s-%08" PRIx32 ".upload",
                         parent, base, nonce);
        if (n <= 0 || (size_t)n >= size) return false;
        if (!sd_card_file_exists(temporary)) return true;
    }
    return false;
}

static esp_err_t begin_upload(const char *relative, char *destination,
                              size_t destination_size, char *temporary,
                              size_t temporary_size, FILE **out,
                              bool overwrite_existing = false)
{
    if (!sd_card_is_ready()) return ESP_ERR_INVALID_STATE;
    if (!resolve_path(relative, destination, destination_size, false) ||
        sd_card_is_dir(destination) ||
        (!overwrite_existing && sd_card_file_exists(destination))) {
        return ESP_ERR_INVALID_ARG;
    }
    char parent[FULL_PATH_MAX];
    if (!parent_directory(destination, parent, sizeof(parent)) ||
        !sd_card_is_dir(parent) ||
        !make_upload_temp(destination, temporary, temporary_size)) {
        return ESP_ERR_INVALID_ARG;
    }
    FILE *file = fopen(temporary, "wb");
    if (!file) return ESP_FAIL;
    *out = file;
    return ESP_OK;
}

static esp_err_t finish_upload(FILE **file, const char *temporary,
                               const char *destination,
                               bool overwrite_existing = false)
{
    if (!file || !*file) return ESP_ERR_INVALID_STATE;
    FILE *f = *file;
    *file = NULL;
    bool ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        remove(temporary);
        return ESP_FAIL;
    }
    esp_err_t err = overwrite_existing
                        ? sd_card_replace_with(temporary, destination)
                        : sd_card_rename(temporary, destination);
    if (err != ESP_OK) {
        remove(temporary);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t send_json_error(httpd_req_t *req, const char *status,
                                 const char *message)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    char body[192];
    snprintf(body, sizeof(body), "{\"error\":\"%s\"}", message ? message : "Request failed");
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t send_json_string(httpd_req_t *req, const char *value)
{
    if (httpd_resp_send_chunk(req, "\"", 1) != ESP_OK) return ESP_FAIL;
    char out[256];
    size_t used = 0;
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        const char *escape = NULL;
        char encoded[7];
        if (*p == '"' || *p == '\\') {
            encoded[0] = '\\';
            encoded[1] = (char)*p;
            encoded[2] = '\0';
            escape = encoded;
        } else if (*p < 0x20) {
            snprintf(encoded, sizeof(encoded), "\\u%04x", *p);
            escape = encoded;
        } else {
            encoded[0] = (char)*p;
            encoded[1] = '\0';
            escape = encoded;
        }
        size_t n = strlen(escape);
        if (used + n >= sizeof(out)) {
            if (httpd_resp_send_chunk(req, out, used) != ESP_OK) return ESP_FAIL;
            used = 0;
        }
        memcpy(out + used, escape, n);
        used += n;
    }
    if (used && httpd_resp_send_chunk(req, out, used) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, "\"", 1);
}

static bool read_body(httpd_req_t *req, char *buffer, size_t capacity);
static char *read_form_body(httpd_req_t *req);

static esp_err_t list_handler(httpd_req_t *req)
{
    char relative[PATH_MAX_LEN + 1];
    char directory[FULL_PATH_MAX];
    if (!get_query_value(req, "path", relative, sizeof(relative), false) ||
        !resolve_path(relative, directory, sizeof(directory), true) ||
        !sd_card_is_dir(directory)) {
        return send_json_error(req, "400 Bad Request", "Invalid folder path");
    }

    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    esp_err_t err = sd_card_list_dir(directory, &entries, &count);
    if (err != ESP_OK) return send_json_error(req, "500 Internal Server Error", "Could not read folder");

    httpd_resp_set_type(req, "application/json");
    if (httpd_resp_send_chunk(req, "{\"items\":[", HTTPD_RESP_USE_STRLEN) != ESP_OK) {
        sd_card_free_list(entries);
        return ESP_FAIL;
    }
    bool first = true;
    for (int i = 0; i < count; i++) {
        if (hidden_component(entries[i].name)) continue;
        char child_relative[PATH_MAX_LEN + 1];
        char full[FULL_PATH_MAX];
        if (relative[0]) {
            int n = snprintf(child_relative, sizeof(child_relative), "%s/%s",
                             relative, entries[i].name);
            if (n <= 0 || (size_t)n >= sizeof(child_relative)) continue;
        } else if (!copy_checked(child_relative, sizeof(child_relative), entries[i].name)) {
            continue;
        }
        int n = snprintf(full, sizeof(full), "%s/%s", directory, entries[i].name);
        if (n <= 0 || (size_t)n >= sizeof(full)) continue;
        struct stat st = {};
        if (stat(full, &st) != 0) continue;

        if (!first && httpd_resp_send_chunk(req, ",", 1) != ESP_OK) break;
        first = false;
        if (httpd_resp_send_chunk(req, "{\"name\":", HTTPD_RESP_USE_STRLEN) != ESP_OK ||
            send_json_string(req, entries[i].name) != ESP_OK ||
            httpd_resp_send_chunk(req, ",\"path\":", HTTPD_RESP_USE_STRLEN) != ESP_OK ||
            send_json_string(req, child_relative) != ESP_OK) break;
        char properties[96];
        n = snprintf(properties, sizeof(properties), ",\"dir\":%s,\"size\":%llu}",
                     S_ISDIR(st.st_mode) ? "true" : "false",
                     (unsigned long long)(S_ISDIR(st.st_mode) ? 0 : st.st_size));
        if (n <= 0 || (size_t)n >= sizeof(properties) ||
            httpd_resp_send_chunk(req, properties, n) != ESP_OK) break;
    }
    sd_card_free_list(entries);
    return httpd_resp_send_chunk(req, "]}", HTTPD_RESP_USE_STRLEN) == ESP_OK
        ? httpd_resp_send_chunk(req, "", 0) : ESP_FAIL;
}

static esp_err_t send_file(httpd_req_t *req, const char *relative, bool as_text)
{
    char path[FULL_PATH_MAX];
    if (!resolve_path(relative, path, sizeof(path), false) || sd_card_is_dir(path) ||
        !sd_card_file_exists(path)) {
        return send_json_error(req, "404 Not Found", "File not found");
    }
    if (as_text && !is_supported_text(path)) {
        return send_json_error(req, "415 Unsupported Media Type",
                               "Only TXT, MD, Fountain and CFG files can be read here");
    }
    FILE *file = fopen(path, "rb");
    if (!file) return send_json_error(req, "500 Internal Server Error", "Could not open file");

    if (as_text) {
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
    } else {
        httpd_resp_set_type(req, "application/octet-stream");
        char filename[128];
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        size_t used = 0;
        while (base[used] && used + 1 < sizeof(filename)) {
            unsigned char c = (unsigned char)base[used];
            filename[used] = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'
                                 ? (char)c : '_';
            used++;
        }
        filename[used] = '\0';
        char disposition[180];
        snprintf(disposition, sizeof(disposition),
                 "attachment; filename=\"%s\"", filename[0] ? filename : "download");
        httpd_resp_set_hdr(req, "Content-Disposition", disposition);
    }
    char *buffer = (char *)malloc(IO_CHUNK);
    if (!buffer) {
        fclose(file);
        return send_json_error(req, "503 Service Unavailable", "Not enough memory");
    }
    esp_err_t result = ESP_OK;
    for (;;) {
        size_t n = fread(buffer, 1, IO_CHUNK, file);
        if (n && httpd_resp_send_chunk(req, buffer, n) != ESP_OK) {
            result = ESP_FAIL;
            break;
        }
        if (n < IO_CHUNK) {
            if (ferror(file)) result = ESP_FAIL;
            break;
        }
    }
    free(buffer);
    fclose(file);
    if (result != ESP_OK) return result;
    return httpd_resp_send_chunk(req, "", 0);
}

static esp_err_t read_handler(httpd_req_t *req)
{
    char relative[PATH_MAX_LEN + 1];
    if (!get_query_value(req, "path", relative, sizeof(relative), true))
        return send_json_error(req, "400 Bad Request", "Invalid file path");
    return send_file(req, relative, true);
}

static esp_err_t finish_save(FILE **file, const char *temporary,
                             const char *destination)
{
    if (!file || !*file) return ESP_ERR_INVALID_STATE;
    FILE *f = *file;
    *file = NULL;
    bool ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        remove(temporary);
        return ESP_FAIL;
    }
    return sd_card_replace_with(temporary, destination);
}

static esp_err_t save_handler(httpd_req_t *req)
{
    char relative[PATH_MAX_LEN + 1], destination[FULL_PATH_MAX];
    char temporary[FULL_PATH_MAX];
    if (!get_query_value(req, "path", relative, sizeof(relative), true) ||
        !resolve_path(relative, destination, sizeof(destination), false)) {
        return send_json_error(req, "400 Bad Request", "Invalid file path");
    }
    if (!is_supported_text(destination))
        return send_json_error(req, "415 Unsupported Media Type",
                               "Only TXT, MD, Fountain and CFG files can be saved here");
    if (!sd_card_file_exists(destination) || sd_card_is_dir(destination))
        return send_json_error(req, "404 Not Found", "File not found");
    if (!make_upload_temp(destination, temporary, sizeof(temporary)))
        return send_json_error(req, "500 Internal Server Error",
                               "Could not create temporary file");

    FILE *file = fopen(temporary, "wb");
    if (!file)
        return send_json_error(req, "500 Internal Server Error",
                               "Could not open temporary file");

    char *buffer = (char *)malloc(IO_CHUNK);
    if (!buffer) {
        fclose(file);
        remove(temporary);
        return send_json_error(req, "503 Service Unavailable",
                               "Not enough memory");
    }
    size_t remaining = req->content_len;
    while (remaining > 0) {
        size_t wanted = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        int n = httpd_req_recv(req, buffer, wanted);
        if (n <= 0 || fwrite(buffer, 1, (size_t)n, file) != (size_t)n) {
            free(buffer);
            fclose(file);
            remove(temporary);
            return send_json_error(req, "500 Internal Server Error",
                                   "Save write failed");
        }
        remaining -= (size_t)n;
    }
    free(buffer);
    esp_err_t err = finish_save(&file, temporary, destination);
    if (err != ESP_OK)
        return send_json_error(req, "500 Internal Server Error",
                               "Could not save file");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t download_handler(httpd_req_t *req)
{
    char relative[PATH_MAX_LEN + 1];
    if (!get_query_value(req, "path", relative, sizeof(relative), true))
        return send_json_error(req, "400 Bad Request", "Invalid file path");
    return send_file(req, relative, false);
}

static esp_err_t info_handler(httpd_req_t *req)
{
    char ip[20], ssid[34];
    wifi_file_server_get_info(ip, sizeof(ip), ssid, sizeof(ssid), NULL, 0);
    char url[40];
    if (wifi_file_server_has_mdns())
        snprintf(url, sizeof(url), "http://draftling.local/");
    else
        snprintf(url, sizeof(url), "http://%s/", ip);
    httpd_resp_set_type(req, "application/json");
    if (httpd_resp_send_chunk(req, "{\"url\":", HTTPD_RESP_USE_STRLEN) != ESP_OK ||
        send_json_string(req, url) != ESP_OK ||
        httpd_resp_send_chunk(req, ",\"ip\":", HTTPD_RESP_USE_STRLEN) != ESP_OK ||
        send_json_string(req, ip) != ESP_OK ||
        httpd_resp_send_chunk(req, ",\"ssid\":", HTTPD_RESP_USE_STRLEN) != ESP_OK ||
        send_json_string(req, ssid) != ESP_OK ||
        httpd_resp_send_chunk(req, "}", 1) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, "", 0);
}

static esp_err_t theme_get_handler(httpd_req_t *req)
{
    char theme[8] = "light";
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        size_t size = sizeof(theme);
        err = nvs_get_str(handle, NVS_KEY_THEME, theme, &size);
        nvs_close(handle);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            snprintf(theme, sizeof(theme), "light");
        } else if (err != ESP_OK) {
            return send_json_error(req, "500 Internal Server Error",
                                   "Could not read the saved appearance");
        }
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        return send_json_error(req, "500 Internal Server Error",
                               "Could not read the saved appearance");
    }
    if (strcmp(theme, "light") && strcmp(theme, "dark"))
        snprintf(theme, sizeof(theme), "light");
    httpd_resp_set_type(req, "application/json");
    char body[24];
    snprintf(body, sizeof(body), "{\"theme\":\"%s\"}", theme);
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t theme_post_handler(httpd_req_t *req)
{
    char *form = read_form_body(req);
    char theme[8];
    bool valid = !form || !get_form_value(form, "theme", theme,
                                          sizeof(theme), true) ||
                 (strcmp(theme, "light") && strcmp(theme, "dark"));
    free(form);
    if (valid)
        return send_json_error(req, "400 Bad Request", "Invalid appearance");

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return send_json_error(req, "500 Internal Server Error",
                               "Could not save the appearance");
    err = nvs_set_str(handle, NVS_KEY_THEME, theme);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    if (err != ESP_OK)
        return send_json_error(req, "500 Internal Server Error",
                               "Could not save the appearance");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t stop_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, "{\"ok\":true}");
    if (err == ESP_OK) xEventGroupSetBits(s_events, EVENT_STOP);
    return err;
}

static bool read_body(httpd_req_t *req, char *buffer, size_t capacity)
{
    if (req->content_len <= 0 || (size_t)req->content_len >= capacity) return false;
    size_t used = 0;
    while (used < (size_t)req->content_len) {
        int n = httpd_req_recv(req, buffer + used, req->content_len - used);
        if (n <= 0) return false;
        used += (size_t)n;
    }
    buffer[used] = '\0';
    return true;
}

static char *read_form_body(httpd_req_t *req)
{
    if (req->content_len <= 0 || (size_t)req->content_len >= FORM_MAX_LEN) return NULL;
    char *form = (char *)malloc((size_t)req->content_len + 1);
    if (!form) return NULL;
    if (!read_body(req, form, (size_t)req->content_len + 1)) {
        free(form);
        return NULL;
    }
    return form;
}

static esp_err_t mkdir_handler(httpd_req_t *req)
{
    char *form = read_form_body(req);
    char relative[PATH_MAX_LEN + 1], path[FULL_PATH_MAX];
    bool valid = !form;
    if (!valid) {
        valid = !get_form_value(form, "path", relative, sizeof(relative), true) ||
                !resolve_path(relative, path, sizeof(path), false);
    }
    free(form);
    if (valid) {
        return send_json_error(req, "400 Bad Request", "Invalid folder path");
    }
    if (sd_card_file_exists(path))
        return send_json_error(req, "409 Conflict", "That name already exists");
    esp_err_t err = sd_card_mkdir(path);
    if (err != ESP_OK) return send_json_error(req, "500 Internal Server Error", "Could not create folder");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t copy_directory_recursive(char *source, char *target, int depth)
{
    if (depth > ZIP_MAX_DEPTH) return ESP_ERR_INVALID_SIZE;
    sd_card_file_entry_t *items = NULL;
    int count = 0;
    esp_err_t err = sd_card_list_dir(source, &items, &count);
    if (err != ESP_OK) return err;
    for (int i = 0; i < count && err == ESP_OK; i++) {
        if (hidden_component(items[i].name)) continue;
        size_t source_len = strlen(source), target_len = strlen(target);
        if (source_len >= FULL_PATH_MAX || target_len >= FULL_PATH_MAX) {
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        int a = snprintf(source + source_len, FULL_PATH_MAX - source_len,
                         "/%s", items[i].name);
        int b = snprintf(target + target_len, FULL_PATH_MAX - target_len,
                         "/%s", items[i].name);
        if (a <= 0 || b <= 0 || (size_t)a >= FULL_PATH_MAX - source_len ||
            (size_t)b >= FULL_PATH_MAX - target_len) {
            err = ESP_ERR_INVALID_SIZE;
        } else if (sd_card_is_dir(source)) {
            err = sd_card_mkdir(target);
            if (err == ESP_OK)
                err = copy_directory_recursive(source, target, depth + 1);
        } else {
            err = sd_card_copy_file(source, target);
        }
        source[source_len] = '\0';
        target[target_len] = '\0';
    }
    sd_card_free_list(items);
    return err;
}

static esp_err_t overwrite_move_file(const char *source, const char *target)
{
    char parent[FULL_PATH_MAX], temporary[FULL_PATH_MAX];
    const char *base = strrchr(target, '/');
    if (!base || !parent_directory(target, parent, sizeof(parent)))
        return ESP_ERR_INVALID_ARG;
    base++;

    bool found = false;
    for (int attempt = 0; attempt < 8; attempt++) {
        int n = snprintf(temporary, sizeof(temporary), "%s/.%s-%08" PRIx32 ".dtmp",
                         parent, base, esp_random());
        if (n <= 0 || (size_t)n >= sizeof(temporary))
            return ESP_ERR_INVALID_SIZE;
        if (!sd_card_file_exists(temporary)) {
            found = true;
            break;
        }
    }
    if (!found) return ESP_FAIL;

    esp_err_t err = sd_card_copy_file(source, temporary);
    if (err != ESP_OK) return err;
    err = sd_card_replace_with(temporary, target);
    if (err != ESP_OK) return err;
    return sd_card_delete_file(source);
}

static esp_err_t move_copy_handler(httpd_req_t *req, bool copy)
{
    char source_rel[PATH_MAX_LEN + 1], target_rel[PATH_MAX_LEN + 1];
    char source[FULL_PATH_MAX], target[FULL_PATH_MAX];
    char overwrite_text[8];
    char *form = read_form_body(req);
    bool valid = !form;
    if (!valid) {
        valid = !get_form_value(form, "src", source_rel, sizeof(source_rel), true) ||
                !get_form_value(form, "dst", target_rel, sizeof(target_rel), true) ||
                !get_form_value(form, "overwrite", overwrite_text,
                                sizeof(overwrite_text), false) ||
                !resolve_path(source_rel, source, sizeof(source), false) ||
                !resolve_path(target_rel, target, sizeof(target), false);
    }
    bool overwrite = !valid && !strcmp(overwrite_text, "1");
    if (!valid && overwrite_text[0] && strcmp(overwrite_text, "0") &&
        strcmp(overwrite_text, "1")) {
        valid = true;
    }
    free(form);
    if (valid) {
        return send_json_error(req, "400 Bad Request", "Invalid source or destination");
    }
    if (copy && overwrite)
        return send_json_error(req, "400 Bad Request", "Overwrite is only supported for file moves");
    if (!sd_card_file_exists(source))
        return send_json_error(req, "404 Not Found", "Source not found");
    if (!copy && !strcasecmp(source, target))
        return httpd_resp_sendstr(req, "{\"ok\":true}");
    bool target_exists = sd_card_file_exists(target);
    bool source_is_dir = sd_card_is_dir(source);
    if (target_exists &&
        (!overwrite || copy || source_is_dir || sd_card_is_dir(target))) {
        return send_json_error(req, "409 Conflict",
                               sd_card_is_dir(target)
                                   ? "A folder with that name already exists"
                                   : "Destination already exists");
    }
    char parent[FULL_PATH_MAX];
    if (!parent_directory(target, parent, sizeof(parent)) || !sd_card_is_dir(parent) ||
        path_is_within(source, target)) {
        return send_json_error(req, "400 Bad Request", "Invalid destination folder");
    }

    esp_err_t err;
    if (!copy) {
        err = target_exists ? overwrite_move_file(source, target)
                            : sd_card_rename(source, target);
    } else if (source_is_dir) {
        err = sd_card_mkdir(target);
        if (err == ESP_OK) {
            err = copy_directory_recursive(source, target, 0);
            if (err != ESP_OK) sd_card_remove_tree(target);
        }
    } else {
        err = sd_card_copy_file(source, target);
    }
    if (err != ESP_OK)
        return send_json_error(req, "500 Internal Server Error",
                               copy ? "Could not duplicate item" : "Could not move item");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t move_handler(httpd_req_t *req)
{
    return move_copy_handler(req, false);
}

static esp_err_t copy_handler(httpd_req_t *req)
{
    return move_copy_handler(req, true);
}

static esp_err_t rename_handler(httpd_req_t *req)
{
    char source_rel[PATH_MAX_LEN + 1], target_rel[PATH_MAX_LEN + 1];
    char source[FULL_PATH_MAX], target[FULL_PATH_MAX];
    char source_parent[FULL_PATH_MAX], target_parent[FULL_PATH_MAX];
    char *form = read_form_body(req);
    bool valid = !form;
    if (!valid) {
        valid = !get_form_value(form, "src", source_rel, sizeof(source_rel), true) ||
                !get_form_value(form, "dst", target_rel, sizeof(target_rel), true) ||
                !resolve_path(source_rel, source, sizeof(source), false) ||
                !resolve_path(target_rel, target, sizeof(target), false);
    }
    free(form);
    if (valid)
        return send_json_error(req, "400 Bad Request", "Invalid source or destination");
    if (!sd_card_file_exists(source))
        return send_json_error(req, "404 Not Found", "Source not found");
    if (sd_card_is_dir(source) ||
        !parent_directory(source, source_parent, sizeof(source_parent)) ||
        !parent_directory(target, target_parent, sizeof(target_parent)) ||
        strcmp(source_parent, target_parent) != 0) {
        return send_json_error(req, "400 Bad Request",
                               "Rename a file within its current folder");
    }
    if (sd_card_file_exists(target))
        return send_json_error(req, "409 Conflict", "Destination already exists");
    esp_err_t err = sd_card_rename(source, target);
    if (err != ESP_OK)
        return send_json_error(req, "500 Internal Server Error", "Could not rename file");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t delete_handler(httpd_req_t *req)
{
    char *form = read_form_body(req);
    char relative[PATH_MAX_LEN + 1], path[FULL_PATH_MAX];
    bool valid = !form;
    if (!valid) {
        valid = !get_form_value(form, "path", relative, sizeof(relative), true) ||
                !resolve_path(relative, path, sizeof(path), false);
    }
    free(form);
    if (valid) {
        return send_json_error(req, "400 Bad Request", "Invalid item path");
    }
    if (!sd_card_file_exists(path))
        return send_json_error(req, "404 Not Found", "Item not found");
    esp_err_t err = sd_card_is_dir(path) ? sd_card_remove_tree(path)
                                         : sd_card_delete_file(path);
    if (err != ESP_OK) return send_json_error(req, "500 Internal Server Error", "Could not delete item");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t upload_handler(httpd_req_t *req)
{
    char relative[PATH_MAX_LEN + 1], destination[FULL_PATH_MAX], temporary[FULL_PATH_MAX];
    char overwrite_text[8];
    FILE *file = NULL;
    if (!get_query_value(req, "path", relative, sizeof(relative), true) ||
        !get_query_value(req, "overwrite", overwrite_text, sizeof(overwrite_text), false) ||
        (overwrite_text[0] && strcmp(overwrite_text, "0") &&
         strcmp(overwrite_text, "1")))
        return send_json_error(req, "400 Bad Request", "Invalid upload path");
    bool overwrite = !strcmp(overwrite_text, "1");
    if ((uint64_t)req->content_len > MAX_UPLOAD_BYTES)
        return send_json_error(req, "413 Payload Too Large",
                               "Uploads are limited to 4 GiB minus 1 byte");
    if (!resolve_path(relative, destination, sizeof(destination), false))
        return send_json_error(req, "400 Bad Request", "Invalid upload path");
    if (sd_card_is_dir(destination))
        return send_json_error(req, "409 Conflict",
                               "A folder with that name already exists");
    if (sd_card_file_exists(destination) && !overwrite)
        return send_json_error(req, "409 Conflict", "Destination already exists");
    esp_err_t err = begin_upload(relative, destination, sizeof(destination),
                                 temporary, sizeof(temporary), &file, overwrite);
    if (err != ESP_OK) {
        if (sd_card_is_dir(destination))
            return send_json_error(req, "409 Conflict",
                                   "A folder with that name already exists");
        if (!overwrite && sd_card_file_exists(destination))
            return send_json_error(req, "409 Conflict", "Destination already exists");
        if (err == ESP_ERR_INVALID_STATE)
            return send_json_error(req, "503 Service Unavailable",
                                   "Storage is not available");
        return send_json_error(req, "500 Internal Server Error",
                               "Could not create upload file");
    }

    char *buffer = (char *)malloc(IO_CHUNK);
    if (!buffer) {
        fclose(file);
        remove(temporary);
        return send_json_error(req, "503 Service Unavailable", "Not enough memory");
    }
    size_t remaining = req->content_len;
    while (remaining > 0) {
        size_t wanted = remaining > IO_CHUNK ? IO_CHUNK : remaining;
        int n = httpd_req_recv(req, buffer, wanted);
        if (n <= 0 || (size_t)n > wanted ||
            fwrite(buffer, 1, (size_t)n, file) != (size_t)n) {
            free(buffer);
            fclose(file);
            remove(temporary);
            return send_json_error(req, "500 Internal Server Error", "Upload write failed");
        }
        remaining -= n;
    }
    free(buffer);
    err = finish_upload(&file, temporary, destination, overwrite);
    if (err != ESP_OK) {
        if (!overwrite && sd_card_file_exists(destination))
            return send_json_error(req, "409 Conflict", "Destination already exists");
        return send_json_error(req, "500 Internal Server Error", "Could not finish upload");
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static void zip_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void zip_u32(uint8_t *p, uint32_t value)
{
    zip_u16(p, (uint16_t)value);
    zip_u16(p + 2, (uint16_t)(value >> 16));
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1));
    }
    return crc;
}

typedef struct {
    httpd_req_t *request;
    zip_entry_t *entries;
    int count;
    uint32_t offset;
    char *buffer;
    bool failed;
} zip_writer_t;

static bool zip_send(zip_writer_t *zip, const void *data, size_t size)
{
    if (zip->failed || size > UINT32_MAX - zip->offset) return false;
    if (httpd_resp_send_chunk(zip->request, (const char *)data, size) != ESP_OK) {
        zip->failed = true;
        return false;
    }
    zip->offset += (uint32_t)size;
    return true;
}

static bool zip_add_entry(zip_writer_t *zip, const char *relative,
                          const char *full, bool is_dir)
{
    if (zip->count >= ZIP_MAX_ENTRIES || strlen(relative) >= PATH_MAX_LEN) return false;
    zip_entry_t *entry = &zip->entries[zip->count];
    if (!copy_checked(entry->name, sizeof(entry->name), relative)) return false;
    if (is_dir) {
        size_t n = strlen(entry->name);
        if (n + 1 >= sizeof(entry->name)) return false;
        entry->name[n++] = '/';
        entry->name[n] = '\0';
    }
    entry->directory = is_dir;
    entry->offset = zip->offset;
    entry->size = 0;
    entry->crc = 0;

    uint8_t header[30] = {};
    zip_u32(header, 0x04034b50);
    zip_u16(header + 4, 20);
    zip_u16(header + 6, is_dir ? 0x0800 : 0x0808);
    zip_u16(header + 8, 0);
    zip_u16(header + 10, 0);
    zip_u16(header + 12, 0x0021);
    zip_u16(header + 26, (uint16_t)strlen(entry->name));
    if (!zip_send(zip, header, sizeof(header)) ||
        !zip_send(zip, entry->name, strlen(entry->name))) return false;

    if (is_dir) {
        zip->count++;
        return true;
    }
    FILE *file = fopen(full, "rb");
    if (!file) return false;
    uint32_t crc = 0xffffffffu;
    uint32_t size = 0;
    for (;;) {
        size_t n = fread(zip->buffer, 1, IO_CHUNK, file);
        if (n) {
            if (n > UINT32_MAX - size || !zip_send(zip, zip->buffer, n)) {
                fclose(file);
                return false;
            }
            size += (uint32_t)n;
            crc = crc32_update(crc, (const uint8_t *)zip->buffer, n);
        }
        if (n < IO_CHUNK) {
            if (ferror(file)) {
                fclose(file);
                return false;
            }
            break;
        }
    }
    fclose(file);
    crc ^= 0xffffffffu;
    uint8_t descriptor[16] = {};
    zip_u32(descriptor, 0x08074b50);
    zip_u32(descriptor + 4, crc);
    zip_u32(descriptor + 8, size);
    zip_u32(descriptor + 12, size);
    if (!zip_send(zip, descriptor, sizeof(descriptor))) return false;
    entry->crc = crc;
    entry->size = size;
    zip->count++;
    return true;
}

static bool zip_add_tree(zip_writer_t *zip, char *relative, char *full, int depth)
{
    if (depth > ZIP_MAX_DEPTH) return false;
    if (!sd_card_is_dir(full)) return zip_add_entry(zip, relative, full, false);
    if (!zip_add_entry(zip, relative, full, true)) return false;

    sd_card_file_entry_t *items = NULL;
    int count = 0;
    if (sd_card_list_dir(full, &items, &count) != ESP_OK) return false;
    bool ok = true;
    for (int i = 0; i < count && ok; i++) {
        if (hidden_component(items[i].name)) continue;
        size_t relative_len = strlen(relative), full_len = strlen(full);
        if (relative_len >= PATH_MAX_LEN + 1 || full_len >= FULL_PATH_MAX) {
            ok = false;
            break;
        }
        int a = snprintf(relative + relative_len,
                         PATH_MAX_LEN + 1 - relative_len, "/%s", items[i].name);
        int b = snprintf(full + full_len, FULL_PATH_MAX - full_len,
                         "/%s", items[i].name);
        if (a <= 0 || b <= 0 ||
            (size_t)a >= PATH_MAX_LEN + 1 - relative_len ||
            (size_t)b >= FULL_PATH_MAX - full_len) {
            ok = false;
        } else {
            ok = zip_add_tree(zip, relative, full, depth + 1);
        }
        relative[relative_len] = '\0';
        full[full_len] = '\0';
    }
    sd_card_free_list(items);
    return ok;
}

static esp_err_t zip_handler(httpd_req_t *req)
{
    char *form = read_form_body(req);
    char *paths = (char *)malloc(FORM_MAX_LEN);
    if (!form || !paths) {
        free(form);
        free(paths);
        return send_json_error(req, "503 Service Unavailable", "Not enough memory");
    }
    if (!get_form_value(form, "paths", paths, FORM_MAX_LEN, true)) {
        free(form);
        free(paths);
        return send_json_error(req, "400 Bad Request", "No items selected");
    }
    free(form);

    zip_entry_t *entries = (zip_entry_t *)calloc(ZIP_MAX_ENTRIES, sizeof(zip_entry_t));
    char *buffer = (char *)malloc(IO_CHUNK);
    if (!entries || !buffer) {
        free(paths);
        free(entries);
        free(buffer);
        return send_json_error(req, "503 Service Unavailable", "Not enough memory for ZIP");
    }

    httpd_resp_set_type(req, "application/zip");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"draftling-files.zip\"");
    zip_writer_t zip = { req, entries, 0, 0, buffer, false };
    bool ok = true;
    char *cursor = paths;
    while (*cursor && ok) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        size_t n = strlen(cursor);
        if (n && cursor[n - 1] == '\r') cursor[--n] = '\0';
        char relative[PATH_MAX_LEN + 1];
        char full[FULL_PATH_MAX];
        if (n && copy_checked(relative, sizeof(relative), cursor) &&
            resolve_path(relative, full, sizeof(full), false) &&
            sd_card_file_exists(full)) {
            ok = zip_add_tree(&zip, relative, full, 0);
        } else {
            ok = false;
        }
        if (!end) break;
        cursor = end + 1;
    }
    free(paths);

    uint32_t central_offset = zip.offset;
    for (int i = 0; i < zip.count && ok; i++) {
        zip_entry_t *entry = &entries[i];
        size_t name_len = strlen(entry->name);
        uint8_t header[46] = {};
        zip_u32(header, 0x02014b50);
        zip_u16(header + 4, 20);
        zip_u16(header + 6, 20);
        zip_u16(header + 8, entry->directory ? 0x0800 : 0x0808);
        zip_u16(header + 10, 0);
        zip_u16(header + 12, 0);
        zip_u16(header + 14, 0x0021);
        zip_u32(header + 16, entry->crc);
        zip_u32(header + 20, entry->size);
        zip_u32(header + 24, entry->size);
        zip_u16(header + 28, (uint16_t)name_len);
        zip_u32(header + 38, entry->directory ? 0x10 : 0);
        zip_u32(header + 42, entry->offset);
        ok = zip_send(&zip, header, sizeof(header)) &&
             zip_send(&zip, entry->name, name_len);
    }

    uint32_t central_size = zip.offset - central_offset;
    if (ok) {
        uint8_t end[22] = {};
        zip_u32(end, 0x06054b50);
        zip_u16(end + 8, (uint16_t)zip.count);
        zip_u16(end + 10, (uint16_t)zip.count);
        zip_u32(end + 12, central_size);
        zip_u32(end + 16, central_offset);
        ok = zip_send(&zip, end, sizeof(end));
    }
    free(buffer);
    free(entries);
    if (!ok) return ESP_FAIL;
    return httpd_resp_send_chunk(req, "", 0);
}

/* ---- Request checks ---- */

static void set_common_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}

/* Answer with an error and close the connection, so a refused request's
 * body (an upload) is not read to its end first. */
static esp_err_t refuse(httpd_req_t *req, const char *status, const char *message)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    send_json_error(req, status, message);
    return ESP_FAIL;
}

static bool all_digits(const char *p, size_t n)
{
    if (n == 0) return false;
    for (size_t i = 0; i < n; i++)
        if (p[i] < '0' || p[i] > '9') return false;
    return true;
}

/* The Host header must name the device: draftling.local or an IP
 * literal, with an optional port. A page of another site that resolves
 * its own name to the device's address (DNS rebinding) sends its own
 * name and is refused. */
static bool host_allowed(const char *host)
{
    size_t len = strlen(host);
    const char *port = NULL;
    size_t name_len = len;
    if (host[0] == '[') {
        const char *close = strchr(host, ']');
        if (!close) return false;
        if (close[1] == ':') port = close + 2;
        else if (close[1] != '\0') return false;
        name_len = (size_t)(close + 1 - host);
        if (port && !all_digits(port, strlen(port))) return false;
        return name_len > 2;
    }
    const char *colon = strchr(host, ':');
    if (colon) {
        port = colon + 1;
        name_len = (size_t)(colon - host);
        if (!all_digits(port, strlen(port))) return false;
    }
    if (name_len == strlen("draftling.local") &&
        strncasecmp(host, "draftling.local", name_len) == 0)
        return true;
    char name[16];
    if (name_len == 0 || name_len >= sizeof(name)) return false;
    memcpy(name, host, name_len);
    name[name_len] = '\0';
    struct in_addr a;
    return inet_pton(AF_INET, name, &a) == 1;
}

/* A request that changes something must come from the page itself:
 * when the browser names the origin, it must be this host. */
static bool origin_allowed(httpd_req_t *req, const char *host)
{
    char value[96];
    if (httpd_req_get_hdr_value_len(req, "Sec-Fetch-Site") > 0) {
        if (httpd_req_get_hdr_value_str(req, "Sec-Fetch-Site", value,
                                        sizeof(value)) != ESP_OK)
            return false;
        if (strcmp(value, "same-origin") != 0 && strcmp(value, "none") != 0)
            return false;
    }
    size_t len = httpd_req_get_hdr_value_len(req, "Origin");
    if (len == 0) return true;
    if (len >= sizeof(value) ||
        httpd_req_get_hdr_value_str(req, "Origin", value, sizeof(value)) != ESP_OK)
        return false;
    return strncmp(value, "http://", 7) == 0 && strcasecmp(value + 7, host) == 0;
}

static bool equal_ct(const char *a, const char *b, size_t n)
{
    unsigned char diff = 0;
    for (size_t i = 0; i < n; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

static session_t *find_session(httpd_req_t *req)
{
    char token[SESSION_TOKEN_LEN + 1];
    size_t size = sizeof(token);
    if (httpd_req_get_cookie_val(req, SESSION_COOKIE, token, &size) != ESP_OK ||
        strlen(token) != SESSION_TOKEN_LEN)
        return NULL;
    int64_t now = esp_timer_get_time();
    for (session_t &s : s_sessions) {
        if (!s.token[0]) continue;
        if (now - s.last_used_us > SESSION_IDLE_US) {
            memset(&s, 0, sizeof(s));
            continue;
        }
        if (equal_ct(s.token, token, SESSION_TOKEN_LEN)) {
            s.last_used_us = now;
            return &s;
        }
    }
    return NULL;
}

static void clear_sessions(void)
{
    memset(s_sessions, 0, sizeof(s_sessions));
    s_login_failures = 0;
    s_login_blocked_until_us = 0;
}

/* The request's peer as an IPv4 address (also IPv4-mapped IPv6); 0 when
 * it is not one. */
static uint32_t req_peer_v4(httpd_req_t *req)
{
    struct sockaddr_storage ss = {};
    socklen_t len = sizeof(ss);
    if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&ss, &len) != 0)
        return 0;
    if (ss.ss_family == AF_INET)
        return ((struct sockaddr_in *)&ss)->sin_addr.s_addr;
#if CONFIG_LWIP_IPV6
    if (ss.ss_family == AF_INET6) {
        const uint32_t *w = ((struct sockaddr_in6 *)&ss)->sin6_addr.un.u32_addr;
        if (w[0] == 0 && w[1] == 0 && w[2] == PP_HTONL(0xffffUL)) return w[3];
    }
#endif
    return 0;
}

/* Has the device this request comes from logged in (a live session from
 * its address)? Logging out or the session expiring ends it. */
static bool peer_has_session(httpd_req_t *req)
{
    uint32_t v4 = req_peer_v4(req);
    if (!v4) return false;
    int64_t now = esp_timer_get_time();
    for (const session_t &s : s_sessions)
        if (s.token[0] && s.client_v4 == v4 && now - s.last_used_us <= SESSION_IDLE_US)
            return true;
    return false;
}

typedef struct {
    esp_err_t (*fn)(httpd_req_t *req);
    bool needs_login;
} route_t;

/* Every URI goes through here: Host check, origin check for POST, and
 * the session cookie for everything but the page and the login. */
static esp_err_t guarded_handler(httpd_req_t *req)
{
    const route_t *route = (const route_t *)req->user_ctx;
    set_common_headers(req);

    char host[64];
    size_t host_len = httpd_req_get_hdr_value_len(req, "Host");
    if (host_len == 0 || host_len >= sizeof(host) ||
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK ||
        !host_allowed(host)) {
        /* A connectivity check for another host name that our DNS sent
         * here: point it at the page (no content of ours is served). */
        if (ap_mode_active() && req->method == HTTP_GET) {
            if (!peer_has_session(req)) return redirect_to_page(req);
            if (is_captive_probe(req->uri)) return captive_probe_success(req);
        }
        return refuse(req, "421 Misdirected Request",
                      "Open the page at the address shown on the Draftling screen");
    }
    if (req->method == HTTP_POST && !origin_allowed(req, host))
        return refuse(req, "403 Forbidden", "Request from another site refused");
    if (route->needs_login && !find_session(req))
        return refuse(req, "401 Unauthorized", "Log in first");
    return route->fn(req);
}

/* Only peers on the network the server runs on (the access point's, or
 * the WiFi network's subnet) may connect. Called by the HTTP server for
 * every new connection; a non-ESP_OK result closes it. */
static bool peer_on_local_net(int sockfd)
{
    struct sockaddr_storage ss = {};
    socklen_t len = sizeof(ss);
    if (getpeername(sockfd, (struct sockaddr *)&ss, &len) != 0) return false;

    portENTER_CRITICAL(&s_state_mux);
    wifi_file_server_mode_t mode = s_active_mode;
    portEXIT_CRITICAL(&s_state_mux);
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(
        mode == WIFI_FILE_SERVER_MODE_AP ? "WIFI_AP_DEF" : "WIFI_STA_DEF");
    if (!netif) return false;

    uint32_t v4 = 0;
    bool is_v4 = false;
    if (ss.ss_family == AF_INET) {
        v4 = ((struct sockaddr_in *)&ss)->sin_addr.s_addr;
        is_v4 = true;
    }
#if CONFIG_LWIP_IPV6
    else if (ss.ss_family == AF_INET6) {
        const uint32_t *w = ((struct sockaddr_in6 *)&ss)->sin6_addr.un.u32_addr;
        if (w[0] == 0 && w[1] == 0 && w[2] == PP_HTONL(0xffffUL)) {
            v4 = w[3];                                   /* IPv4-mapped */
            is_v4 = true;
        } else if ((ntohl(w[0]) & 0xffc00000UL) == 0xfe800000UL) {
            return true;                                 /* link-local */
        } else {
            /* Same /64 prefix as one of our own addresses. */
            esp_ip6_addr_t mine[LWIP_IPV6_NUM_ADDRESSES];
            int n = esp_netif_get_all_ip6(netif, mine);
            for (int i = 0; i < n; i++) {
                if (mine[i].addr[0] == w[0] && mine[i].addr[1] == w[1] &&
                    (ntohl(mine[i].addr[0]) & 0xffc00000UL) != 0xfe800000UL)
                    return true;
            }
            return false;
        }
    }
#endif
    if (!is_v4) return false;
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(netif, &info) != ESP_OK || info.ip.addr == 0)
        return false;
    return (v4 & info.netmask.addr) == (info.ip.addr & info.netmask.addr);
}

static esp_err_t on_open(httpd_handle_t hd, int sockfd)
{
    (void)hd;
    if (peer_on_local_net(sockfd)) return ESP_OK;
    ESP_LOGW(TAG, "Connection from outside the local network refused");
    return ESP_FAIL;
}

/* ---- Login ---- */

static esp_err_t login_handler(httpd_req_t *req)
{
    int64_t now = esp_timer_get_time();
    if (now < s_login_blocked_until_us)
        return refuse(req, "429 Too Many Requests",
                      "Too many wrong passwords; wait a moment and try again");

    char *form = read_form_body(req);
    char given[PASSWORD_MAX + 8] = "";
    bool parsed = form && get_form_value(form, "password", given, sizeof(given), true);
    free(form);
    if (!parsed) return send_json_error(req, "400 Bad Request", "Enter the password");

    char expected[PASSWORD_MAX + 1];
    portENTER_CRITICAL(&s_state_mux);
    memcpy(expected, s_password, sizeof(expected));
    bool user = s_password_user;
    portEXIT_CRITICAL(&s_state_mux);
    /* Phones like to capitalise the first letter; the generated
     * password is lower case only. The user's own is taken as typed. */
    if (!user)
        for (char *p = given; *p; p++)
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
    size_t expected_len = strlen(expected);
    bool ok = expected_len && strlen(given) == expected_len &&
              equal_ct(given, expected, expected_len);
    memset(given, 0, sizeof(given));
    memset(expected, 0, sizeof(expected));
    if (!ok) {
        s_login_failures++;
        if (s_login_failures >= LOGIN_LOCKOUT_FAILURES)
            s_login_blocked_until_us = now + LOGIN_LOCKOUT_US;
        else if (s_login_failures >= LOGIN_FREE_FAILURES)
            s_login_blocked_until_us = now + LOGIN_DELAY_US;
        ESP_LOGW(TAG, "Wrong web server password (%d)", s_login_failures);
        return send_json_error(req, "401 Unauthorized", "Wrong password");
    }
    s_login_failures = 0;
    s_login_blocked_until_us = 0;

    session_t *slot = &s_sessions[0];
    for (session_t &s : s_sessions) {
        if (!s.token[0]) { slot = &s; break; }
        if (s.last_used_us < slot->last_used_us) slot = &s;
    }
    uint8_t raw[SESSION_TOKEN_LEN / 2];
    esp_fill_random(raw, sizeof(raw));
    for (size_t i = 0; i < sizeof(raw); i++)
        snprintf(slot->token + 2 * i, 3, "%02x", raw[i]);
    slot->last_used_us = now;
    slot->client_v4 = req_peer_v4(req);

    /* httpd keeps the pointer until the response is sent; the handlers
     * run one at a time on the server task. */
    static char cookie[SESSION_TOKEN_LEN + 64];
    snprintf(cookie, sizeof(cookie), SESSION_COOKIE "=%.32s; Path=/; HttpOnly; SameSite=Strict",
             slot->token);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t logout_handler(httpd_req_t *req)
{
    session_t *s = find_session(req);
    if (s) memset(s, 0, sizeof(*s));
    httpd_resp_set_hdr(req, "Set-Cookie",
                       SESSION_COOKIE "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    /* EMBED_TXTFILES adds a NUL terminator; do not send it. */
    size_t len = _binary_index_html_end - _binary_index_html_start - 1;
    return httpd_resp_send(req, (const char *)_binary_index_html_start, len);
}

static const route_t ROUTE_ROOT     = { root_handler, false };
static const route_t ROUTE_LOGIN    = { login_handler, false };
static const route_t ROUTE_THEME_GET = { theme_get_handler, false };
static const route_t ROUTE_THEME_POST = { theme_post_handler, true };
static const route_t ROUTE_LOGOUT   = { logout_handler, true };
static const route_t ROUTE_INFO     = { info_handler, true };
static const route_t ROUTE_LIST     = { list_handler, true };
static const route_t ROUTE_READ     = { read_handler, true };
static const route_t ROUTE_SAVE     = { save_handler, true };
static const route_t ROUTE_DOWNLOAD = { download_handler, true };
static const route_t ROUTE_ZIP      = { zip_handler, true };
static const route_t ROUTE_UPLOAD   = { upload_handler, true };
static const route_t ROUTE_MKDIR    = { mkdir_handler, true };
static const route_t ROUTE_MOVE     = { move_handler, true };
static const route_t ROUTE_COPY     = { copy_handler, true };
static const route_t ROUTE_RENAME   = { rename_handler, true };
static const route_t ROUTE_DELETE   = { delete_handler, true };
static const route_t ROUTE_STOP     = { stop_handler, true };

static esp_err_t register_handlers(httpd_handle_t server)
{
    struct { const char *uri; httpd_method_t method; const route_t *route; } table[] = {
        { "/",             HTTP_GET,  &ROUTE_ROOT },
        { "/api/login",    HTTP_POST, &ROUTE_LOGIN },
        { "/api/theme",    HTTP_GET,  &ROUTE_THEME_GET },
        { "/api/theme",    HTTP_POST, &ROUTE_THEME_POST },
        { "/api/logout",   HTTP_POST, &ROUTE_LOGOUT },
        { "/api/info",     HTTP_GET,  &ROUTE_INFO },
        { "/api/list",     HTTP_GET,  &ROUTE_LIST },
        { "/api/read",     HTTP_GET,  &ROUTE_READ },
        { "/api/save",     HTTP_POST, &ROUTE_SAVE },
        { "/api/download", HTTP_GET,  &ROUTE_DOWNLOAD },
        { "/api/zip",      HTTP_POST, &ROUTE_ZIP },
        { "/api/upload",   HTTP_POST, &ROUTE_UPLOAD },
        { "/api/mkdir",    HTTP_POST, &ROUTE_MKDIR },
        { "/api/move",     HTTP_POST, &ROUTE_MOVE },
        { "/api/copy",     HTTP_POST, &ROUTE_COPY },
        { "/api/rename",   HTTP_POST, &ROUTE_RENAME },
        { "/api/delete",   HTTP_POST, &ROUTE_DELETE },
        { "/api/stop",     HTTP_POST, &ROUTE_STOP },
    };
    static_assert(sizeof(table) / sizeof(table[0]) == 18, "update max_uri_handlers");
    for (const auto &t : table) {
        httpd_uri_t uri = {};
        uri.uri = t.uri;
        uri.method = t.method;
        uri.handler = guarded_handler;
        uri.user_ctx = (void *)t.route;
        esp_err_t err = httpd_register_uri_handler(server, &uri);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

static void stop_mdns(void)
{
    portENTER_CRITICAL(&s_state_mux);
    s_mdns_available = false;
    portEXIT_CRITICAL(&s_state_mux);
    if (s_mdns_service_added_here) {
        esp_err_t err = mdns_service_remove_for_host(
            "Draftling File Server", "_http", "_tcp", "draftling");
        if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
            ESP_LOGW(TAG, "mDNS service removal failed: %s", esp_err_to_name(err));
        }
        s_mdns_service_added_here = false;
    }
    if (s_mdns_initialized_here) {
        mdns_free();
        s_mdns_initialized_here = false;
    }
}

static esp_err_t start_mdns(void)
{
    const char *failure_stage = "initialization";
    esp_err_t err = mdns_init();
    if (err == ESP_OK) {
        s_mdns_initialized_here = true;
    } else if (err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "mDNS %s failed: %s", failure_stage, esp_err_to_name(err));
        return err;
    }
    failure_stage = "hostname setup";
    err = mdns_hostname_set("draftling");
    if (err == ESP_OK) {
        failure_stage = "instance setup";
        err = mdns_instance_name_set("Draftling");
    }
    bool have_service = err == ESP_OK &&
        mdns_service_exists_with_instance("Draftling File Server", "_http",
                                          "_tcp", "draftling");
    if (err == ESP_OK && !have_service) {
        failure_stage = "HTTP service registration";
        err = mdns_service_add("Draftling File Server", "_http", "_tcp",
                               80, NULL, 0);
        if (err == ESP_OK) have_service = true;
        if (err == ESP_ERR_INVALID_ARG &&
            mdns_service_exists_with_instance("Draftling File Server", "_http",
                                              "_tcp", NULL)) {
            err = ESP_OK;
            have_service = true;
        }
    }
    if (err == ESP_OK && have_service) s_mdns_service_added_here = true;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mDNS %s failed: %s", failure_stage, esp_err_to_name(err));
        stop_mdns();
        return err;
    }
    portENTER_CRITICAL(&s_state_mux);
    s_mdns_available = true;
    portEXIT_CRITICAL(&s_state_mux);
    return ESP_OK;
}

/* ---- Captive portal (access point only) ----
 * A phone that joins an access point without internet keeps mobile data
 * as its default network, and the browser sends http://192.168.4.1/
 * there: the page times out. So the access point behaves like a hotel
 * WiFi sign-in: the DHCP server names us as the DNS server
 * (wifi_manager_start_ap()), this task answers every name with our
 * address, and the phone's connectivity check (Android's
 * /generate_204, Apple's /hotspot-detect.html, ...) gets a redirect to
 * the page. The phone then offers "Sign in to network" and opens the
 * page in its sign-in window, which uses the WiFi. */

static TaskHandle_t s_dns_task;
static volatile bool s_dns_run;

static void dns_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock >= 0) {
        struct sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(53);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 300000 };
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            ESP_LOGW(TAG, "DNS: bind failed (%d)", errno);
            close(sock);
            sock = -1;
        }
    }
    uint8_t pkt[512];
    while (sock >= 0 && s_dns_run) {
        struct sockaddr_in from = {};
        socklen_t from_len = sizeof(from);
        int n = recvfrom(sock, pkt, sizeof(pkt), 0,
                         (struct sockaddr *)&from, &from_len);
        if (n < 12) continue;                        /* timeout or runt */
        /* A standard query (QR 0, opcode 0) with exactly one question. */
        if ((pkt[2] & 0xF8) != 0 || pkt[4] != 0 || pkt[5] != 1) continue;
        int p = 12;
        while (p < n && pkt[p] != 0) {               /* the name */
            if (pkt[p] & 0xC0) { p = n; break; }     /* no compression here */
            p += pkt[p] + 1;
        }
        if (p + 5 > n) continue;
        p++;                                         /* root label */
        uint16_t qtype = (uint16_t)(pkt[p] << 8 | pkt[p + 1]);
        uint16_t qclass = (uint16_t)(pkt[p + 2] << 8 | pkt[p + 3]);
        p += 4;                                      /* end of the question */

        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
        esp_netif_ip_info_t info = {};
        if (!netif || esp_netif_get_ip_info(netif, &info) != ESP_OK) continue;
        /* Only clients of our access point. */
        if ((from.sin_addr.s_addr & info.netmask.addr) !=
            (info.ip.addr & info.netmask.addr)) continue;

        bool answer = qtype == 1 && qclass == 1 && p + 16 <= (int)sizeof(pkt);
        pkt[2] = 0x84 | (pkt[2] & 0x01);             /* response, AA, RD copied */
        pkt[3] = 0x00;                               /* RA 0, NOERROR */
        pkt[6] = 0; pkt[7] = answer ? 1 : 0;         /* ANCOUNT */
        pkt[8] = pkt[9] = pkt[10] = pkt[11] = 0;     /* NSCOUNT, ARCOUNT */
        int len = p;                                 /* drop any extra records */
        if (answer) {
            const uint8_t rr[] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4 };
            memcpy(pkt + len, rr, sizeof(rr));       /* name -> question, A, IN, TTL 10 */
            len += sizeof(rr);
            memcpy(pkt + len, &info.ip.addr, 4);
            len += 4;
        }
        /* Other types (AAAA, HTTPS, ...): no records, so the client uses A. */
        sendto(sock, pkt, len, 0, (struct sockaddr *)&from, from_len);
    }
    if (sock >= 0) close(sock);
    s_dns_task = NULL;
    vTaskDelete(NULL);
}

static void start_dns(void)
{
    if (s_dns_task) return;
    s_dns_run = true;
    if (xTaskCreate(dns_task, "websrv_dns", 3072, NULL, 4, &s_dns_task) != pdPASS) {
        s_dns_task = NULL;
        ESP_LOGW(TAG, "DNS task not started; the sign-in prompt will not appear");
    }
}

static void stop_dns(void)
{
    s_dns_run = false;
    for (int i = 0; s_dns_task && i < 40; i++) vTaskDelay(pdMS_TO_TICKS(50));
}

static bool ap_mode_active(void)
{
    portENTER_CRITICAL(&s_state_mux);
    bool ap = s_active_mode == WIFI_FILE_SERVER_MODE_AP;
    portEXIT_CRITICAL(&s_state_mux);
    return ap;
}

/* Send the client to the page. The generated password rides in the
 * fragment, as in the QR code: every client of the access point has
 * joined it with that password already, and the fragment is never sent
 * anywhere. The user's own password is left out: the page asks for it. */
static esp_err_t redirect_to_page(httpd_req_t *req)
{
    char location[48];
    portENTER_CRITICAL(&s_state_mux);
    if (s_password_user)
        snprintf(location, sizeof(location), "http://%.15s/", s_ip);
    else
        snprintf(location, sizeof(location), "http://%.15s/#pw=%.8s", s_ip, s_password);
    portEXIT_CRITICAL(&s_state_mux);
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    httpd_resp_set_hdr(req, "Connection", "close");
    esp_err_t err = httpd_resp_send(req, NULL, 0);
    memset(location, 0, sizeof(location));
    return err;
}

/* The connectivity checks of phones, computers and browsers, with the
 * exact answer each one takes as "online" (body NULL: 204 No Content).
 * Anything else, a near miss included, counts as a captive portal and
 * brings the sign-in window back. */
typedef struct {
    const char *path;
    const char *type;
    const char *body;
} captive_probe_t;

static const captive_probe_t CAPTIVE_PROBES[] = {
    /* Android, ChromeOS, Chrome */
    { "/generate_204", NULL, NULL },
    { "/gen_204", NULL, NULL },
    /* iOS, macOS (captive.apple.com, www.apple.com) */
    { "/hotspot-detect.html", "text/html",
      "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>" },
    { "/library/test/success.html", "text/html",
      "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>" },
    /* Windows */
    { "/connecttest.txt", "text/plain", "Microsoft Connect Test" },
    { "/ncsi.txt", "text/plain", "Microsoft NCSI" },
    /* Firefox (detectportal.firefox.com) */
    { "/success.txt", "text/plain", "success\n" },
    { "/canonical.html", "text/html",
      "<meta http-equiv=\"refresh\" "
      "content=\"0;url=https://support.mozilla.org/kb/captive-portal\"/>" },
};

static const captive_probe_t *find_captive_probe(const char *uri)
{
    size_t path_len = strcspn(uri, "?");
    for (const captive_probe_t &p : CAPTIVE_PROBES)
        if (strlen(p.path) == path_len && strncmp(uri, p.path, path_len) == 0)
            return &p;
    return NULL;
}

static bool is_captive_probe(const char *uri)
{
    return find_captive_probe(uri) != NULL;
}

static esp_err_t captive_probe_success(httpd_req_t *req)
{
    const captive_probe_t *p = find_captive_probe(req->uri);
    if (!p || !p->body) {
        httpd_resp_set_status(req, "204 No Content");
        return httpd_resp_send(req, NULL, 0);
    }
    httpd_resp_set_type(req, p->type);
    return httpd_resp_send(req, p->body, HTTPD_RESP_USE_STRLEN);
}

/* Unknown paths: the connectivity checks of phones and computers. */
static esp_err_t not_found_handler(httpd_req_t *req, httpd_err_code_t code)
{
    (void)code;
    if (ap_mode_active()) {
        if (!peer_has_session(req)) return redirect_to_page(req);
        if (is_captive_probe(req->uri)) return captive_probe_success(req);
    }
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    return ESP_FAIL;
}

static esp_err_t start_http_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_open_sockets = 5;
    config.max_uri_handlers = 18;
    config.max_resp_headers = 10;
    config.recv_wait_timeout = 60;
    config.stack_size = 12288;
    config.lru_purge_enable = true;
    config.open_fn = on_open;
    clear_sessions();
    esp_err_t err = httpd_start(&s_httpd, &config);
    if (err == ESP_OK) {
        err = register_handlers(s_httpd);
        if (err == ESP_OK)
            err = httpd_register_err_handler(s_httpd, HTTPD_404_NOT_FOUND,
                                             not_found_handler);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "HTTP URI handler registration failed: %s",
                     esp_err_to_name(err));
        }
    } else {
        ESP_LOGE(TAG, "HTTP server initialization failed: %s", esp_err_to_name(err));
    }
    if (err != ESP_OK && s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    return err;
}

static void stop_http_server(void)
{
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    clear_sessions();
}

static void start_network(void)
{
    set_state(WIFI_FILE_SERVER_STARTING);
    esp_err_t err = load_password();
    if (err != ESP_OK) {
        set_state(WIFI_FILE_SERVER_ERROR, "Could not read or save the password");
        return;
    }
    wifi_file_server_mode_t mode = s_requested_mode;
    portENTER_CRITICAL(&s_state_mux);
    s_active_mode = mode;
    portEXIT_CRITICAL(&s_state_mux);

    if (mode == WIFI_FILE_SERVER_MODE_AP) {
        char password[PASSWORD_MAX + 1];
        portENTER_CRITICAL(&s_state_mux);
        memcpy(password, s_password, sizeof(password));
        portEXIT_CRITICAL(&s_state_mux);
        /* The web password is the WPA2 key too: an open network would
         * carry the password and the files in the clear. */
        err = wifi_manager_start_ap(WIFI_FILE_SERVER_AP_SSID, password);
        memset(password, 0, sizeof(password));
        if (err == ESP_OK)
            set_network_info(wifi_manager_get_ap_ip(), WIFI_FILE_SERVER_AP_SSID,
                             WIFI_FILE_SERVER_MODE_AP);
    } else {
        /* Already on one of the configured networks: stay there. */
        wifi_network_t *nets = (wifi_network_t *)calloc(WIFI_CFG_MAX_NETWORKS,
                                                        sizeof(*nets));
        int n = nets ? wifi_manager_get_networks(nets, WIFI_CFG_MAX_NETWORKS) : 0;
        bool on_configured = n > 0 && wifi_manager_is_connected() &&
                             wifi_cfg_find(nets, n, wifi_manager_get_ssid()) >= 0;
        if (nets) memset(nets, 0, sizeof(*nets) * WIFI_CFG_MAX_NETWORKS);
        free(nets);
        if (n == 0) {
            set_state(WIFI_FILE_SERVER_ERROR,
                      "No WiFi network configured; connect in F1 -> Connectivity -> WiFi");
            return;
        }
        err = on_configured ? ESP_OK : wifi_manager_connect();
        if (err == ESP_OK)
            set_network_info(wifi_manager_get_ip(), wifi_manager_get_ssid(),
                             WIFI_FILE_SERVER_MODE_STA);
    }
    if (err != ESP_OK) {
        char message[96];
        snprintf(message, sizeof(message), "%s: %s",
                 mode == WIFI_FILE_SERVER_MODE_AP
                     ? "Access point start failed" : "WiFi connection failed",
                 esp_err_to_name(err));
        set_state(WIFI_FILE_SERVER_ERROR, message);
        return;
    }

    /* draftling.local: always on the access point, where the device is
     * the only one answering; on an existing network only when the user
     * turned it on (wifi_file_server_set_mdns_on_wifi()), since many
     * clients there (Chrome on Android, Private DNS) do not resolve
     * .local names and it announces the device to the whole network.
     * A failure is not fatal: the IP address still works. */
    if ((mode == WIFI_FILE_SERVER_MODE_AP || wifi_file_server_get_mdns_on_wifi()) &&
        start_mdns() != ESP_OK)
        ESP_LOGW(TAG, "mDNS unavailable; use the IP address");
    if (mode == WIFI_FILE_SERVER_MODE_AP) start_dns();
    err = start_http_server();
    if (err != ESP_OK) {
        stop_network(true);
        char message[96];
        snprintf(message, sizeof(message), "HTTP server startup failed: %s",
                 esp_err_to_name(err));
        set_state(WIFI_FILE_SERVER_ERROR, message);
        return;
    }
    set_state(WIFI_FILE_SERVER_RUNNING);
    ESP_LOGI(TAG, "File server ready at http://%s/", s_ip);
}

static void stop_network(bool exiting)
{
    stop_http_server();
    stop_dns();
    stop_mdns();
    if (s_active_mode == WIFI_FILE_SERVER_MODE_AP) {
        esp_err_t err = wifi_manager_stop_ap();
        if (err != ESP_OK)
            ESP_LOGW(TAG, "Access point stop failed: %s", esp_err_to_name(err));
    } else if (exiting && !s_sta_connected_before_start) {
        esp_err_t err = wifi_manager_disconnect();
        if (err != ESP_OK)
            ESP_LOGW(TAG, "WiFi disconnect failed: %s", esp_err_to_name(err));
    }
    clear_network_info();
}

static void server_task(void *arg)
{
    (void)arg;
    start_network();
    xEventGroupWaitBits(s_events, EVENT_STOP, pdTRUE, pdFALSE, portMAX_DELAY);
    set_state(WIFI_FILE_SERVER_STOPPING);
    stop_network(true);
    clear_network_info();
    s_sta_connected_before_start = false;
    set_state(WIFI_FILE_SERVER_STOPPED);
    s_task = NULL;
    vTaskDelete(NULL);
}

extern "C" esp_err_t wifi_file_server_start(wifi_file_server_mode_t mode)
{
    if (mode != WIFI_FILE_SERVER_MODE_AP && mode != WIFI_FILE_SERVER_MODE_STA)
        return ESP_ERR_INVALID_ARG;
    if (!sd_card_is_ready()) return ESP_ERR_INVALID_STATE;
    if (s_task) return ESP_ERR_INVALID_STATE;
    if (!s_events) s_events = xEventGroupCreate();
    if (!s_events) return ESP_ERR_NO_MEM;
    xEventGroupClearBits(s_events, EVENT_STOP);
    s_requested_mode = mode;
    s_sta_connected_before_start =
        mode == WIFI_FILE_SERVER_MODE_STA && wifi_manager_is_connected();
    set_state(WIFI_FILE_SERVER_STARTING);
    /* Internal-RAM stack: file I/O with flash document storage turns the
     * PSRAM off (see components/sd_card/). */
    BaseType_t created = xTaskCreate(server_task, "wifi_file_server", 6144,
                                     NULL, 5, &s_task);
    if (created != pdPASS) {
        s_sta_connected_before_start = false;
        s_task = NULL;
        set_state(WIFI_FILE_SERVER_ERROR, "Could not start the file server task");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

extern "C" void wifi_file_server_stop(void)
{
    if (s_events && s_task) {
        set_state(WIFI_FILE_SERVER_STOPPING);
        xEventGroupSetBits(s_events, EVENT_STOP);
    } else {
        set_state(WIFI_FILE_SERVER_STOPPED);
    }
}

extern "C" wifi_file_server_state_t wifi_file_server_get_state(void)
{
    portENTER_CRITICAL(&s_state_mux);
    wifi_file_server_state_t state = s_state;
    portEXIT_CRITICAL(&s_state_mux);
    return state;
}

extern "C" void wifi_file_server_get_info(char *ip, size_t ip_size,
                                          char *ssid, size_t ssid_size,
                                          char *error, size_t error_size)
{
    portENTER_CRITICAL(&s_state_mux);
    if (ip && ip_size) snprintf(ip, ip_size, "%s", s_ip);
    if (ssid && ssid_size) snprintf(ssid, ssid_size, "%s", s_ssid);
    if (error && error_size) snprintf(error, error_size, "%s", s_error);
    portEXIT_CRITICAL(&s_state_mux);
}

extern "C" wifi_file_server_mode_t wifi_file_server_get_active_mode(void)
{
    portENTER_CRITICAL(&s_state_mux);
    wifi_file_server_mode_t mode = s_active_mode;
    portEXIT_CRITICAL(&s_state_mux);
    return mode;
}

extern "C" bool wifi_file_server_has_mdns(void)
{
    portENTER_CRITICAL(&s_state_mux);
    bool available = s_mdns_available;
    portEXIT_CRITICAL(&s_state_mux);
    return available;
}

extern "C" int wifi_file_server_ap_client_count(void)
{
    if (!s_task || wifi_file_server_get_active_mode() != WIFI_FILE_SERVER_MODE_AP)
        return 0;
    return wifi_manager_ap_station_count();
}

extern "C" esp_err_t wifi_file_server_get_password(char *password, size_t password_size,
                                                   bool *user_defined)
{
    if (!password || password_size <= PASSWORD_LEN) return ESP_ERR_INVALID_ARG;
    password[0] = '\0';
    if (user_defined) *user_defined = false;
    esp_err_t err = ESP_OK;
    if (!s_password[0]) err = load_password();
    if (err != ESP_OK) return err;
    portENTER_CRITICAL(&s_state_mux);
    bool user = s_password_user;
    /* The user's own password stays on the device. */
    if (!user) snprintf(password, password_size, "%s", s_password);
    portEXIT_CRITICAL(&s_state_mux);
    if (user_defined) *user_defined = user;
    return ESP_OK;
}

extern "C" esp_err_t wifi_file_server_new_password(void)
{
    if (s_task) return ESP_ERR_INVALID_STATE;
    char pw[PASSWORD_LEN + 1];
    make_password(pw);
    esp_err_t err = store_password(pw, false);
    if (err == ESP_OK) set_password(pw, false);
    memset(pw, 0, sizeof(pw));
    return err;
}

extern "C" esp_err_t wifi_file_server_set_password(const char *password)
{
    if (s_task) return ESP_ERR_INVALID_STATE;
    if (!password || !user_password_well_formed(password)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = store_password(password, true);
    if (err == ESP_OK) set_password(password, true);
    return err;
}

extern "C" bool wifi_file_server_get_mdns_on_wifi(void)
{
    nvs_handle_t handle;
    uint8_t on = 0;
    if (nvs_open(NVS_NS, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, NVS_KEY_MDNS_STA, &on);
        nvs_close(handle);
    }
    return on != 0;
}

extern "C" esp_err_t wifi_file_server_set_mdns_on_wifi(bool on)
{
    if (s_task) return ESP_ERR_INVALID_STATE;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(handle, NVS_KEY_MDNS_STA, on ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}
