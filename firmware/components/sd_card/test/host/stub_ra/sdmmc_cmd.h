#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
typedef struct { struct { int capacity, sector_size; } csd; } sdmmc_card_t;
typedef enum { SDMMC_ERASE_ARG, SDMMC_DISCARD_ARG } sdmmc_erase_arg_t;
esp_err_t sdmmc_get_status(sdmmc_card_t *);
esp_err_t sdmmc_read_sectors(sdmmc_card_t *, void *, size_t, size_t);
esp_err_t sdmmc_write_sectors(sdmmc_card_t *, const void *, size_t, size_t);
esp_err_t sdmmc_can_trim(sdmmc_card_t *);
esp_err_t sdmmc_can_discard(sdmmc_card_t *);
esp_err_t sdmmc_erase_sectors(sdmmc_card_t *, size_t, size_t, sdmmc_erase_arg_t);
static inline const char *esp_err_to_name(int) { return "error"; }
