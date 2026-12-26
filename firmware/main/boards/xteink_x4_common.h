#pragma once

/* Shared by the Xteink X4 Pro and X4 Classic (xteink_x4_common.cpp). */

/* Release the pads held through deep sleep and switch the peripheral
 * rail on, before any display / touch / SD card bring-up. */
void xteink_x4_rail_on(void);
