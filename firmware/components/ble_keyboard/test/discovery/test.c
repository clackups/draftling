/* Host test of hid_discovery.c against a stand-in GATT cache; build and
 * run it with run.sh. */
#include <assert.h>
#include <stdio.h>
#include "../../hid_discovery.c"

static const uint16_t *services;
static unsigned service_count, queries;

/* Bluedroid copies at most the requested capacity but returns the total
 * match count, even when the caller supplied a smaller array. */
esp_gatt_status_t esp_ble_gattc_get_service(esp_gatt_if_t iface, uint16_t conn,
        esp_bt_uuid_t *uuid, esp_gattc_service_elem_t *out, uint16_t *count, uint16_t offset)
{
    assert(iface == 2 && conn == 3 && *count && !offset);
    assert(!uuid || uuid->len == ESP_UUID_LEN_16);
    ++queries;
    uint16_t hits = 0;
    for (unsigned i = 0; i < service_count; ++i) {
        if (uuid && services[i] != uuid->uuid.uuid16) continue;
        if (hits < *count) {
            out[hits].start_handle = i + 1;
            out[hits].uuid.len = ESP_UUID_LEN_16;
            out[hits].uuid.uuid.uuid16 = services[i];
        }
        ++hits;
    }
    *count = hits;
    return hits ? ESP_GATT_OK : ESP_GATT_NOT_FOUND;
}

static uint16_t total;
esp_gatt_status_t esp_ble_gattc_get_all_char(esp_gatt_if_t iface, uint16_t conn,
        uint16_t start, uint16_t end, esp_gattc_char_elem_t *out, uint16_t *count, uint16_t offset)
{
    assert(iface == 2 && conn == 3 && start == 1 && end == 50 && !offset);
    for (unsigned i = 0; i < *count && i < total; ++i) out[i].char_handle = i + 1;
    *count = total;
    return ESP_GATT_OK;
}

esp_gatt_status_t esp_ble_gattc_get_all_descr(esp_gatt_if_t iface, uint16_t conn,
        uint16_t handle, esp_gattc_descr_elem_t *out, uint16_t *count, uint16_t offset)
{
    assert(iface == 2 && conn == 3 && handle == 9 && !offset);
    for (unsigned i = 0; i < *count && i < total; ++i) out[i].handle = i + 1;
    *count = total;
    return ESP_GATT_OK;
}

static unsigned writes;
esp_err_t esp_ble_gattc_write_char_descr(esp_gatt_if_t iface, uint16_t conn, uint16_t handle,
        uint16_t len, uint8_t *value, esp_gatt_write_type_t type, esp_gatt_auth_req_t auth)
{
    assert(iface == 2 && conn == 3 && handle == 28 && len == 2 && value[0] == 1 && !value[1]);
    assert(type == ESP_GATT_WRITE_TYPE_RSP && auth == ESP_GATT_AUTH_REQ_NO_MITM);
    ++writes;
    return 0;
}

static void check_services(const uint16_t *ids, unsigned n, const uint16_t *handles, unsigned expected)
{
    esp_gattc_service_elem_t result[10];
    uint16_t count = 10;
    services = ids;
    service_count = n;
    queries = 0;
    assert(draftling_hid_get_service(2, 3, NULL, result, &count, 0) == ESP_GATT_OK);
    assert(count == expected);
    if (n <= 10) assert(queries == 1);
    for (unsigned i = 0; i < count; ++i) assert(result[i].start_handle == handles[i]);
}

int main(void)
{
    const uint16_t voyager[] = {
        0x1801, 0x1800, 0x180f, 0x180f, 0x180f, 0xff01,
        0xff02, 0x180a, 0xff03, 0xff04, 0xff05, 0x1812
    };
    check_services(voyager, 12, (uint16_t[]){12, 3, 4, 5, 8, 2}, 6);
    check_services(voyager, 11, (uint16_t[]){1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 10);
    check_services(voyager + 2, 10, (uint16_t[]){1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 10);
    check_services(voyager + 9, 3, (uint16_t[]){1, 2, 3}, 3);

    uint16_t many[12] = {0};
    many[11] = 0x1812;
    check_services(many, 12, (uint16_t[]){12}, 1);
    many[7] = 0x1812;
    check_services(many, 12, (uint16_t[]){8, 12}, 2);
    for (unsigned i = 0; i < 11; ++i) many[i] = 0x180f;
    check_services(many, 12, (uint16_t[]){12, 1, 2, 3, 4, 5, 6, 7, 8, 9}, 10);

    /* No services at all: the error is passed on, nothing is retried. */
    esp_gattc_service_elem_t none[10];
    uint16_t count = 10;
    service_count = queries = 0;
    assert(draftling_hid_get_service(2, 3, NULL, none, &count, 0) == ESP_GATT_NOT_FOUND);
    assert(count == 0 && queries == 1);

    /* A filtered query is only bounded, never reordered. */
    esp_bt_uuid_t battery = { .len = ESP_UUID_LEN_16, .uuid.uuid16 = 0x180f };
    esp_gattc_service_elem_t two[2];
    count = 2;
    services = voyager;
    service_count = 12;
    queries = 0;
    assert(draftling_hid_get_service(2, 3, &battery, two, &count, 0) == ESP_GATT_OK);
    assert(count == 2 && queries == 1);
    assert(two[0].start_handle == 3 && two[1].start_handle == 4);

    esp_gattc_char_elem_t chars[20];
    esp_gattc_descr_elem_t descs[20];
    for (total = 19; total <= 21; ++total) {
        uint16_t nc = 20, nd = 20, expected = total < 20 ? total : 20;
        assert(draftling_hid_get_all_char(2, 3, 1, 50, chars, &nc, 0) == ESP_GATT_OK);
        assert(draftling_hid_get_all_descr(2, 3, 9, descs, &nd, 0) == ESP_GATT_OK);
        assert(nc == expected && nd == expected);
        assert(chars[nc - 1].char_handle == nc && descs[nd - 1].handle == nd);
    }

    /* Subscriptions go out as Write Requests. */
    uint8_t ccc[2] = {1, 0};
    assert(draftling_hid_write_char_descr(2, 3, 28, 2, ccc, ESP_GATT_WRITE_TYPE_NO_RSP,
                                          ESP_GATT_AUTH_REQ_NO_MITM) == 0);
    assert(writes == 1);
    puts("BLE HID discovery bounds and service selection OK");
}
