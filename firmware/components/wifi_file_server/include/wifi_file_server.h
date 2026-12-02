#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <esp_err.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WIFI_FILE_SERVER_STOPPED,
    WIFI_FILE_SERVER_STARTING,
    WIFI_FILE_SERVER_RUNNING,
    WIFI_FILE_SERVER_STOPPING,
    WIFI_FILE_SERVER_ERROR,
} wifi_file_server_state_t;

typedef enum {
    WIFI_FILE_SERVER_MODE_AP,
    WIFI_FILE_SERVER_MODE_STA,
} wifi_file_server_mode_t;

esp_err_t wifi_file_server_start(wifi_file_server_mode_t mode);
void wifi_file_server_stop(void);
wifi_file_server_state_t wifi_file_server_get_state(void);
wifi_file_server_mode_t wifi_file_server_get_mode(void);
wifi_file_server_mode_t wifi_file_server_get_active_mode(void);
bool wifi_file_server_ap_password_is_set(void);
bool wifi_file_server_get_ap_password(char *password, size_t password_size);
void wifi_file_server_get_info(char *ip, size_t ip_size,
                               char *ssid, size_t ssid_size,
                               char *error, size_t error_size);

#ifdef __cplusplus
}
#endif
