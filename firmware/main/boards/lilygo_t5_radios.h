#pragma once

/*
 * Shared by the LilyGO T5 E-Paper S3 Pro / Pro Lite and the original
 * H752 (lilygo_t5_epd_s3_pro.cpp, lilygo_t5_epd_s3_pro_h752.cpp): the
 * SX1262 LoRa radio and the MIA-M10Q GPS receiver, which Draftling does
 * not use. See lilygo_t5_radios.cpp.
 */

/* Put the radio / the receiver into its lowest-power state. */
void t5_lora_sleep(void);
void t5_gps_sleep(void);

/* Both of the above; the after_sd hook. */
void t5_disable_radios_at_boot(void);

/* LoRa CS high, so that the radio ignores the SD card's SPI traffic;
 * the before_sd hook. */
void t5_deselect_lora(void);
