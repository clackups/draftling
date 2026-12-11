#pragma once

/* wifi.cfg: the WiFi networks Draftling connects to, in the root of the
 * SD card. Plain C without ESP-IDF calls, shared by the device's
 * wifi_manager.cpp, the Linux program and the online demo (and built
 * by the host test in test/).
 *
 * Two formats are read:
 *
 * - the original one: two lines, the SSID and the password (empty or
 *   missing for an open network);
 *
 * - the current one: key=value lines, one ssid="..." line per network
 *   followed by its password="..." line, networks in the order they
 *   are tried. Blank lines and lines starting with '#' are ignored.
 *   Every value is in double quotes; inside them \" is a quote and \\
 *   a backslash (another backslash stays as it is). Spaces and tabs
 *   around keys and quoted values are ignored. A network whose SSID or
 *   password is not quoted, or holds a quote that is not escaped, is
 *   skipped. A network without a password line is open.
 *
 * A file is in the current format when its first line that is neither
 * blank nor a comment starts with "ssid=". wifi_cfg_format() always
 * writes the current format. */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_CFG_MAX_NETWORKS 8

typedef struct {
    char ssid[33];   /* 1..32 bytes */
    char pass[65];   /* empty for an open network */
} wifi_network_t;

/* Parse the text of wifi.cfg (need not be NUL-terminated) into at most
 * `max` networks; returns how many. An SSID that is empty or too long,
 * or named a second time, is skipped, and so is a network whose password
 * is too long (it could never connect). */
int wifi_cfg_parse(const char *text, size_t len, wifi_network_t *nets, int max);

/* Write the networks in the current format into `out` (NUL-terminated).
 * Returns the length, or -1 when it does not fit or a name or password
 * holds a line break. */
int wifi_cfg_format(const wifi_network_t *nets, int n, char *out, size_t out_sz);

/* Bytes wifi_cfg_format() needs for any WIFI_CFG_MAX_NETWORKS networks. */
#define WIFI_CFG_TEXT_MAX (300 + WIFI_CFG_MAX_NETWORKS * (8 + 2 * 32 + 12 + 2 * 64 + 3))

/* Add a network or update the one with this SSID, in place: an existing
 * network keeps its place in the order, a new one goes last (replacing
 * the last one when the list is full). An empty password does not
 * replace a saved one: the network picker connects to a network the
 * system knows without asking for its password again. Returns the new
 * count, or -1 for an SSID or password the file cannot hold (see
 * wifi_cfg_format()). */
int wifi_cfg_put(wifi_network_t *nets, int n, int max,
                 const char *ssid, const char *pass);

/* Index of the network with this SSID, or -1. */
int wifi_cfg_find(const wifi_network_t *nets, int n, const char *ssid);

#ifdef __cplusplus
}
#endif
