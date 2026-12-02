#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <esp_err.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    WIFI_STATE_IDLE,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,
    WIFI_STATE_DISCONNECTED,
    WIFI_STATE_ERROR,
} wifi_state_t;

typedef void (*wifi_state_callback_t)(wifi_state_t state);

/* One de-duplicated access point found by wifi_manager_scan(). Kept
 * deliberately narrow (no raw esp_wifi_types.h fields) since this is
 * the type UI code consumes. */
typedef struct {
    char ssid[33];
    int8_t rssi;
    bool open; /* true = no password required (WIFI_AUTH_OPEN) */
    bool known; /* the system already has this network's password (the
                 * Linux program: a NetworkManager profile); the UI
                 * connects without asking for it */
} wifi_scan_result_t;

#define WIFI_SCAN_MAX_RESULTS 24

esp_err_t wifi_manager_init(void);
esp_err_t wifi_manager_connect(void);
/* Start an open or WPA2 access point without blocking. When the station
 * is already connected it remains connected in AP+STA mode. */
esp_err_t wifi_manager_start_ap(const char *ssid, const char *password);
/* Stop the access point and restore the station mode that was active
 * before wifi_manager_start_ap(). */
esp_err_t wifi_manager_stop_ap(void);
const char *wifi_manager_get_ap_ip(void);
/* Stations associated with the access point (0 when it is not up). */
int wifi_manager_ap_station_count(void);
/* Blocking (up to ~30 s). Returns ESP_ERR_INVALID_STATE without doing
 * anything when another connect or scan is already running. On failure
 * the driver is left stopped, so the next attempt starts clean. */
esp_err_t wifi_manager_connect_to(const char *ssid, const char *password, bool save);
esp_err_t wifi_manager_disconnect(void);
wifi_state_t wifi_manager_get_state(void);
bool wifi_manager_is_connected(void);

/* The network can be reached (Git sync, Draftbox). On a device that is
 * the WiFi connection, wifi_manager_is_connected(); the Linux program
 * may also be online through a cable while its WiFi is off, and then
 * reports WiFi disconnected but the network up. */
bool wifi_manager_network_up(void);
void wifi_manager_set_callback(wifi_state_callback_t callback);
const char *wifi_manager_get_ip(void);
const char *wifi_manager_get_ssid(void);

/* Blocking scan for visible access points (call from a background
 * task, not the LVGL task -- like wifi_manager_connect_to(), this can
 * take a few seconds). Results are de-duplicated by SSID (the
 * strongest RSSI of any BSSID sharing that SSID is kept), sorted
 * strongest-first, and hidden (blank-SSID) networks are skipped.
 * Writes up to max_results entries into `results` and the actual
 * count into *out_count. Returns ESP_ERR_INVALID_STATE while a
 * connect is in progress. */
esp_err_t wifi_manager_scan(wifi_scan_result_t *results, int max_results, int *out_count);

/* Write ssid/password to /sdcard/wifi.cfg in the same two-line format
 * that wifi_manager_connect() reads back (SSID on line 1, password on
 * line 2), overwriting any existing file. */
esp_err_t wifi_manager_save_to_file(const char *ssid, const char *password);

/* SSID that wifi_manager_connect() (Ctrl+W) would use: the one in
 * /sdcard/wifi.cfg, else the one remembered in NVS. Copies it into
 * `ssid` (empty string when none) and returns whether one was found.
 * Reads the SD card, so it is not free -- call it when building a menu,
 * not per frame. */
bool wifi_manager_get_configured_ssid(char *ssid, size_t ssid_sz);

/* Like wifi_manager_get_configured_ssid(), but also copies the
 * password (empty for an open network). */
bool wifi_manager_get_configured(char *ssid, size_t ssid_sz,
                                 char *pass, size_t pass_sz);

/* Disconnect and erase every stored WiFi credential from NVS: the
 * SSID / password Draftling remembers, and the WiFi driver's own
 * saved station config. /sdcard/wifi.cfg is not touched. */
esp_err_t wifi_manager_forget(void);

/* True when the most recent connection attempt failed because the AP
 * rejected the credentials (wrong password / security mode). Such a
 * failure is reported at once, without the retries used for other
 * errors such as a weak signal. Reset at the start of every attempt. */
bool wifi_manager_last_failure_was_auth(void);

/* True once the STA interface has a global-scope IPv6 address
 * (RA-advertised SLAAC prefix, not just the auto-assigned link-local
 * address every interface gets). Callers use this to decide whether
 * the network is IPv4/IPv6 dual-stack -- e.g. to pick the WiFi status
 * icon, or to prefer an AAAA lookup for an outgoing connection. */
bool wifi_manager_has_global_ipv6(void);

#ifdef __cplusplus
}
#endif
