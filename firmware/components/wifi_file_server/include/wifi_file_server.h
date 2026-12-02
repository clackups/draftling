#pragma once

/* Browser file manager for the SD card (or the flash document storage),
 * served over HTTP either on the configured WiFi network or on an access
 * point of its own. See docs/wifi-file-server.md.
 *
 * Access is always protected by a password: 8 characters of a-z / 0-9,
 * generated on the device and kept in NVS. The access point uses it as
 * its WPA2 key too. Only peers on the local subnet may connect. */

#include <stdbool.h>
#include <stddef.h>
#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_FILE_SERVER_AP_SSID "Draftling"

typedef enum {
    WIFI_FILE_SERVER_STOPPED,
    WIFI_FILE_SERVER_STARTING,
    WIFI_FILE_SERVER_RUNNING,
    WIFI_FILE_SERVER_STOPPING,
    WIFI_FILE_SERVER_ERROR,
} wifi_file_server_state_t;

typedef enum {
    WIFI_FILE_SERVER_MODE_AP,   /* access point of its own */
    WIFI_FILE_SERVER_MODE_STA,  /* the configured WiFi network */
} wifi_file_server_mode_t;

/* Start the server task; the network comes up in the background
 * (wifi_file_server_get_state()). */
esp_err_t wifi_file_server_start(wifi_file_server_mode_t mode);
void wifi_file_server_stop(void);
wifi_file_server_state_t wifi_file_server_get_state(void);
wifi_file_server_mode_t wifi_file_server_get_active_mode(void);
void wifi_file_server_get_info(char *ip, size_t ip_size,
                               char *ssid, size_t ssid_size,
                               char *error, size_t error_size);

/* Clients joined to the access point (0 in WiFi network mode). */
int wifi_file_server_ap_client_count(void);

/* The password (password_size > 8), generated and saved on first use. */
esp_err_t wifi_file_server_get_password(char *password, size_t password_size);
/* Replace the password with a new random one. Refused while the server
 * runs. */
esp_err_t wifi_file_server_new_password(void);

#ifdef __cplusplus
}
#endif
