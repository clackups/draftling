/* Zerowriter Ink (Soldered Inkplate 5 Gen2): the pins the SD card
 * updater needs. Keep in step with firmware/main/boards/zerowriter_ink.h. */
#pragma once

#include "driver/i2c_master.h"
#include "driver/spi_common.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SDUP_BOARD_NAME  "Zerowriter Ink"

/* MicroSD on SPI2; its supply is PCAL6416A (I2C 0x20) P1_2, LOW = on. */
#define SDUP_SD_HOST     SPI2_HOST
#define SDUP_SD_MOSI     13
#define SDUP_SD_MISO     12
#define SDUP_SD_SCK      14
#define SDUP_SD_CS       15

/* The maker's layout (boards/zerowriter_ink_stock.csv): the firmware
 * goes into app1, which lies outside the updater's own slot
 * (0x20000 .. 0x90000, inside app0); these regions are erased: nvs,
 * otadata, spiffs, coredump (the maker's full image leaves them
 * blank). */
#define SDUP_STOCK_APP_OFFSET  0x150000
#define SDUP_STOCK_APP_SIZE    0x140000
#define SDUP_STOCK_OTADATA     0xe000
#define SDUP_STOCK_OTA_SEQ     2        /* (2 - 1) % 2 = 1: app1 */
static const struct { uint32_t off, size; } SDUP_STOCK_ERASE[] = {
    { 0x9000,   0x5000   },    /* nvs */
    { 0xe000,   0x2000   },    /* otadata */
    { 0x290000, 0x160000 },    /* spiffs */
    { 0x3f0000, 0x10000  },    /* coredump */
};

/* SD supply on: PCAL6416A port 1 output P1_2 LOW, P1_1 (battery
 * divider) as Draftling sets it; only the port-1 registers (0x03
 * output, 0x07 direction) are written. */
static inline void sdup_board_sd_power_on(void)
{
    i2c_master_bus_config_t bc = {
        .i2c_port = -1,
        .sda_io_num = 21,
        .scl_io_num = 22,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    if (i2c_new_master_bus(&bc, &bus) != ESP_OK) return;
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x20,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(bus, &dc, &dev) == ESP_OK) {
        uint8_t out[2] = { 0x03, (uint8_t)(1u << 1) };
        uint8_t dir[2] = { 0x07, (uint8_t)~((1u << 1) | (1u << 2)) };
        i2c_master_transmit(dev, out, 2, 100);
        i2c_master_transmit(dev, dir, 2, 100);
        i2c_master_bus_rm_device(dev);
    }
    i2c_del_master_bus(bus);
    vTaskDelay(pdMS_TO_TICKS(50));
}
