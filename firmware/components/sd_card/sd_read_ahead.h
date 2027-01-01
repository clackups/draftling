#pragma once
#include <sdmmc_cmd.h>

/* Put the read-ahead between FatFs and the mounted card; call again
 * after every mount or format. Without memory for the buffer the card
 * works as before. */
void sd_read_ahead_install(sdmmc_card_t *card);
