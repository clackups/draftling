#pragma once

#include <stddef.h>
#include <stdint.h>

#define ESP_UUID_LEN_16 2
#define ESP_GATT_UUID_HID_SVC 0x1812
#define ESP_GATT_UUID_BATTERY_SERVICE_SVC 0x180f
#define ESP_GATT_UUID_DEVICE_INFO_SVC 0x180a

typedef enum { ESP_GATT_OK = 0, ESP_GATT_NOT_FOUND = 10 } esp_gatt_status_t;
typedef uint8_t esp_gatt_if_t;
typedef struct {
    uint16_t len;
    union { uint16_t uuid16; } uuid;
} esp_bt_uuid_t;
typedef struct { uint16_t start_handle; esp_bt_uuid_t uuid; } esp_gattc_service_elem_t;
typedef struct { uint16_t char_handle; } esp_gattc_char_elem_t;
typedef struct { uint16_t handle; } esp_gattc_descr_elem_t;

esp_gatt_status_t esp_ble_gattc_get_service(esp_gatt_if_t, uint16_t, esp_bt_uuid_t *,
                                            esp_gattc_service_elem_t *, uint16_t *, uint16_t);
esp_gatt_status_t esp_ble_gattc_get_all_char(esp_gatt_if_t, uint16_t, uint16_t, uint16_t,
                                             esp_gattc_char_elem_t *, uint16_t *, uint16_t);
esp_gatt_status_t esp_ble_gattc_get_all_descr(esp_gatt_if_t, uint16_t, uint16_t,
                                              esp_gattc_descr_elem_t *, uint16_t *, uint16_t);
