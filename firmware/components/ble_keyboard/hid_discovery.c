/* ESP-IDF 6.1's BLE HID host reads into arrays of 10 services,
 * 20 characteristics and 20 descriptors. Bluedroid returns the total
 * number of matches, even when fewer fit. Keep the host inside those
 * arrays, and find HID even on a device with many unrelated services
 * (the Wireless Voyager puts HID twelfth). All queries use the local
 * GATT cache. Only esp_hid calls these functions, always at offset 0. */
/* This source is built in esp_hid, but calls the original functions. */
#undef esp_ble_gattc_get_service
#undef esp_ble_gattc_get_all_char
#undef esp_ble_gattc_get_all_descr
#undef esp_ble_gattc_write_char_descr
#include <esp_gattc_api.h>

esp_gatt_status_t draftling_hid_get_service(
    esp_gatt_if_t iface, uint16_t conn, esp_bt_uuid_t *filter,
    esp_gattc_service_elem_t *out, uint16_t *count, uint16_t offset)
{
    const uint16_t capacity = *count;
    esp_gatt_status_t status = esp_ble_gattc_get_service(iface, conn, filter,
                                                        out, count, offset);
    if (status != ESP_GATT_OK || *count <= capacity) return status;
    *count = capacity;
    if (filter || offset) return status;

    /* Keep the HID instances in handle order, followed by the other
     * services read_device_services() uses, as space permits. */
    static const uint16_t wanted[] = {
        ESP_GATT_UUID_HID_SVC, ESP_GATT_UUID_BATTERY_SERVICE_SVC,
        ESP_GATT_UUID_DEVICE_INFO_SVC, 0x1800 /* Generic Access */
    };
    uint16_t used = 0;
    for (unsigned i = 0; i < sizeof(wanted) / sizeof(wanted[0]) && used < capacity; ++i) {
        esp_bt_uuid_t uuid = { .len = ESP_UUID_LEN_16 };
        uuid.uuid.uuid16 = wanted[i];
        uint16_t room = capacity - used, n = room;
        status = esp_ble_gattc_get_service(iface, conn, &uuid, out + used, &n, 0);
        if (status == ESP_GATT_OK && n) {
            used += n < room ? n : room;
        } else if (i == 0) {
            /* No HID result. Keep the original bounded first page. */
            return ESP_GATT_OK;
        }
    }
    *count = used;
    return ESP_GATT_OK;
}

esp_gatt_status_t draftling_hid_get_all_char(
    esp_gatt_if_t iface, uint16_t conn, uint16_t start, uint16_t end,
    esp_gattc_char_elem_t *out, uint16_t *count, uint16_t offset)
{
    const uint16_t capacity = *count;
    esp_gatt_status_t status = esp_ble_gattc_get_all_char(iface, conn, start,
                                                         end, out, count, offset);
    if (*count > capacity) *count = capacity;
    return status;
}

esp_gatt_status_t draftling_hid_get_all_descr(
    esp_gatt_if_t iface, uint16_t conn, uint16_t handle,
    esp_gattc_descr_elem_t *out, uint16_t *count, uint16_t offset)
{
    const uint16_t capacity = *count;
    esp_gatt_status_t status = esp_ble_gattc_get_all_descr(iface, conn, handle,
                                                          out, count, offset);
    if (*count > capacity) *count = capacity;
    return status;
}

/* esp_hid subscribes to the reports with Write Commands
 * (ESP_GATT_WRITE_TYPE_NO_RSP). A Client Characteristic Configuration
 * descriptor takes a Write Request only: a keyboard may ignore the
 * command without telling, and then connects but never sends a key.
 * esp_hid waits for the write event either way. */
esp_err_t draftling_hid_write_char_descr(
    esp_gatt_if_t iface, uint16_t conn, uint16_t handle, uint16_t len,
    uint8_t *value, esp_gatt_write_type_t type, esp_gatt_auth_req_t auth)
{
    (void)type;
    return esp_ble_gattc_write_char_descr(iface, conn, handle, len, value,
                                          ESP_GATT_WRITE_TYPE_RSP, auth);
}
