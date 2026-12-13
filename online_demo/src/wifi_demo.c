/*
 * Online demo: WiFi. Nothing goes on the network.
 *
 * A scan finds a few made-up networks. Connecting takes a moment and
 * then succeeds -- on a secured network only with a password of at
 * least 8 characters, so the "wrong password" path can be seen too.
 * Credentials are kept like on the device: the networks in
 * /sdcard/wifi.cfg (see wifi_cfg.h) win over the copy in NVS; of
 * several, the first one the made-up scan finds is joined.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "lvgl.h"
#include "nvs.h"
#include "sd_card.h"
#include "wifi_manager.h"

static const char *TAG = "WiFiDemo";

#define WIFI_CFG_PATH "/sdcard/wifi.cfg"
#define CONNECT_MS 1500

typedef struct {
    const char *ssid;
    int8_t rssi;
    bool open;
} demo_net_t;

static const demo_net_t s_nets[] = {
    { "Draftling Cafe", -48, true },
    { "HomeNet",        -55, false },
    { "Library-Guest",  -67, true },
    { "Office 5G",      -74, false },
    { "Neighbour",      -86, false },
};

static wifi_state_t s_state = WIFI_STATE_IDLE;
static wifi_state_callback_t s_callback;
static char s_ssid[33];
static char s_ip[16];
static bool s_auth_failed;
static bool s_none_in_range;
static bool s_ipv6;
static lv_timer_t *s_pending;
static bool s_pending_ok;

static void set_state(wifi_state_t st)
{
    s_state = st;
    if (s_callback) s_callback(st);
}

static const demo_net_t *find_net(const char *ssid)
{
    for (size_t i = 0; i < sizeof(s_nets) / sizeof(s_nets[0]); i++) {
        if (strcmp(s_nets[i].ssid, ssid) == 0) return &s_nets[i];
    }
    return NULL;
}

static int load_from_file(wifi_network_t *nets, int max)
{
    char *buf = NULL;
    size_t len = 0;
    if (sd_card_read_file(WIFI_CFG_PATH, &buf, &len) != ESP_OK || !buf) return 0;
    int n = wifi_cfg_parse(buf, len, nets, max);
    free(buf);
    return n;
}

static bool load_from_nvs(char *ssid, size_t ssid_sz, char *pass, size_t pass_sz)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) != ESP_OK) return false;
    bool ok = nvs_get_str(h, "ssid", ssid, &ssid_sz) == ESP_OK &&
              nvs_get_str(h, "pass", pass, &pass_sz) == ESP_OK;
    nvs_close(h);
    return ok && ssid[0];
}

static void save_to_nvs(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

int wifi_manager_get_networks(wifi_network_t *nets, int max)
{
    if (!nets || max <= 0) return 0;
    int n = load_from_file(nets, max);
    if (n > 0) return n;
    memset(&nets[0], 0, sizeof(nets[0]));
    return load_from_nvs(nets[0].ssid, sizeof(nets[0].ssid),
                         nets[0].pass, sizeof(nets[0].pass)) ? 1 : 0;
}

static void connect_done_cb(lv_timer_t *t)
{
    lv_timer_delete(t);
    s_pending = NULL;
    if (s_pending_ok) {
        snprintf(s_ip, sizeof(s_ip), "192.168.1.%d", 20 + (int)(strlen(s_ssid) * 7 % 200));
        s_ipv6 = true;
        ESP_LOGI(TAG, "Connected to %s (simulated)", s_ssid);
        set_state(WIFI_STATE_CONNECTED);
    } else {
        s_ssid[0] = '\0';
        set_state(WIFI_STATE_ERROR);
    }
}

esp_err_t wifi_manager_init(void)
{
    return ESP_OK;
}

esp_err_t wifi_manager_connect(void)
{
    wifi_network_t nets[WIFI_CFG_MAX_NETWORKS];
    int n = wifi_manager_get_networks(nets, WIFI_CFG_MAX_NETWORKS);
    if (n == 0) {
        ESP_LOGE(TAG, "No WiFi credentials found");
        return ESP_ERR_NOT_FOUND;
    }
    s_none_in_range = false;
    if (n == 1) return wifi_manager_connect_to(nets[0].ssid, nets[0].pass, true);
    for (int i = 0; i < n; i++) {
        if (find_net(nets[i].ssid))
            return wifi_manager_connect_to(nets[i].ssid, nets[i].pass, true);
    }
    s_none_in_range = true;
    s_auth_failed = false;
    s_ssid[0] = '\0';
    set_state(WIFI_STATE_ERROR);
    return ESP_FAIL;
}

/* The outcome is known at once; the state changes follow over the next
 * moment, as they do while the device associates. */
esp_err_t wifi_manager_connect_to(const char *ssid, const char *password, bool save)
{
    if (s_pending) return ESP_ERR_INVALID_STATE;
    s_none_in_range = false;
    /* The picker's "[saved]" networks come without their password. */
    wifi_network_t nets[WIFI_CFG_MAX_NETWORKS];
    if (!password || !password[0]) {
        int n = wifi_manager_get_networks(nets, WIFI_CFG_MAX_NETWORKS);
        int i = wifi_cfg_find(nets, n, ssid);
        if (i >= 0) password = nets[i].pass;
    }
    const demo_net_t *net = find_net(ssid);
    bool secured = net ? !net->open : (password && password[0]);
    s_auth_failed = secured && (!password || strlen(password) < 8);
    s_pending_ok = !s_auth_failed;
    s_ip[0] = '\0';
    s_ipv6 = false;
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    set_state(WIFI_STATE_CONNECTING);
    s_pending = lv_timer_create(connect_done_cb, CONNECT_MS, NULL);
    if (s_pending_ok && save) save_to_nvs(ssid, password ? password : "");
    return s_pending_ok ? ESP_OK : ESP_FAIL;
}

esp_err_t wifi_manager_disconnect(void)
{
    if (s_pending) {
        lv_timer_delete(s_pending);
        s_pending = NULL;
    }
    s_ip[0] = '\0';
    s_ipv6 = false;
    set_state(WIFI_STATE_DISCONNECTED);
    return ESP_OK;
}

wifi_state_t wifi_manager_get_state(void) { return s_state; }
bool wifi_manager_is_connected(void) { return s_state == WIFI_STATE_CONNECTED; }
bool wifi_manager_network_up(void) { return wifi_manager_is_connected(); }
void wifi_manager_set_callback(wifi_state_callback_t cb) { s_callback = cb; }
const char *wifi_manager_get_ip(void) { return s_ip; }
const char *wifi_manager_get_ssid(void) { return s_ssid; }
bool wifi_manager_last_failure_was_auth(void) { return s_auth_failed; }
bool wifi_manager_last_failure_none_in_range(void) { return s_none_in_range; }
bool wifi_manager_has_global_ipv6(void) { return s_ipv6; }

esp_err_t wifi_manager_scan(wifi_scan_result_t *results, int max_results, int *out_count)
{
    if (s_pending) return ESP_ERR_INVALID_STATE;
    int n = 0;
    for (size_t i = 0; i < sizeof(s_nets) / sizeof(s_nets[0]) && n < max_results; i++) {
        snprintf(results[n].ssid, sizeof(results[n].ssid), "%s", s_nets[i].ssid);
        results[n].rssi = s_nets[i].rssi;
        results[n].open = s_nets[i].open;
        results[n].known = false;
        n++;
    }
    wifi_network_t nets[WIFI_CFG_MAX_NETWORKS];
    int nn = wifi_manager_get_networks(nets, WIFI_CFG_MAX_NETWORKS);
    for (int i = 0; i < n; i++) {
        int k = wifi_cfg_find(nets, nn, results[i].ssid);
        results[i].known = !results[i].open && k >= 0 && nets[k].pass[0];
    }
    *out_count = n;
    return ESP_OK;
}

esp_err_t wifi_manager_save_networks(const wifi_network_t *nets, int n)
{
    if (!nets || n < 0) return ESP_ERR_INVALID_ARG;
    char buf[WIFI_CFG_TEXT_MAX];
    int len = wifi_cfg_format(nets, n, buf, sizeof(buf));
    if (len < 0) return ESP_ERR_INVALID_ARG;
    return sd_card_write_file(WIFI_CFG_PATH, buf, (size_t)len);
}

esp_err_t wifi_manager_save_to_file(const char *ssid, const char *password)
{
    if (!ssid) return ESP_ERR_INVALID_ARG;
    wifi_network_t nets[WIFI_CFG_MAX_NETWORKS];
    int n = load_from_file(nets, WIFI_CFG_MAX_NETWORKS);
    n = wifi_cfg_put(nets, n, WIFI_CFG_MAX_NETWORKS, ssid, password);
    return n < 0 ? ESP_ERR_INVALID_ARG : wifi_manager_save_networks(nets, n);
}

bool wifi_manager_get_configured(char *ssid, size_t ssid_sz, char *pass, size_t pass_sz)
{
    wifi_network_t nets[WIFI_CFG_MAX_NETWORKS];
    bool ok = wifi_manager_get_networks(nets, WIFI_CFG_MAX_NETWORKS) > 0;
    if (ssid && ssid_sz) snprintf(ssid, ssid_sz, "%s", ok ? nets[0].ssid : "");
    if (pass && pass_sz) snprintf(pass, pass_sz, "%s", ok ? nets[0].pass : "");
    return ok;
}

bool wifi_manager_get_configured_ssid(char *ssid, size_t ssid_sz)
{
    char p[65];
    if (!ssid || ssid_sz == 0) return false;
    return wifi_manager_get_configured(ssid, ssid_sz, p, sizeof(p));
}

esp_err_t wifi_manager_forget(void)
{
    wifi_manager_disconnect();
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    return ESP_OK;
}
