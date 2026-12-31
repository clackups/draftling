/*
 * The shortest connection interval of boards that light-sleep
 * (CONFIG_DRAFTLING_LIGHT_SLEEP).
 *
 * Keyboards ask for an interval of 7.5 to 11.25 ms once they are
 * connected, and Bluedroid grants whatever they ask for. The controller
 * switches the radio off only for gaps of more than 7.5 ms, so at 7.5 ms
 * it stays on all the time, and a little above it is hardly worth it.
 * The central decides, so these wrappers (linked with -Wl,--wrap) of the
 * two HCI commands that set an interval raise it to MIN_INTERVAL. The
 * slave latency goes down in proportion: the keyboard may still skip as
 * much time as it asked for.
 */
#include <stdbool.h>
#include <stdint.h>

#define MIN_INTERVAL 12     /* 1.25 ms units: 15 ms */

static void raise_interval(uint16_t *min, uint16_t *max, uint16_t *latency)
{
    if (*min >= MIN_INTERVAL) return;
    if (*max < MIN_INTERVAL) {
        const uint32_t events = (*latency + 1u) * *max / MIN_INTERVAL;
        *latency = events > 1 ? (uint16_t)(events - 1) : 0;
        *max = MIN_INTERVAL;
    }
    *min = MIN_INTERVAL;
}

bool __real_btsnd_hcic_ble_upd_ll_conn_params(uint16_t handle, uint16_t min,
        uint16_t max, uint16_t latency, uint16_t timeout,
        uint16_t min_len, uint16_t max_len);
bool __real_btsnd_hcic_ble_rc_param_req_reply(uint16_t handle, uint16_t min,
        uint16_t max, uint16_t latency, uint16_t timeout,
        uint16_t min_len, uint16_t max_len);

/* Our own requests, and those a keyboard makes over L2CAP. */
bool __wrap_btsnd_hcic_ble_upd_ll_conn_params(uint16_t handle, uint16_t min,
        uint16_t max, uint16_t latency, uint16_t timeout,
        uint16_t min_len, uint16_t max_len)
{
    raise_interval(&min, &max, &latency);
    return __real_btsnd_hcic_ble_upd_ll_conn_params(handle, min, max, latency,
                                                    timeout, min_len, max_len);
}

/* The answer to a keyboard's link layer request. */
bool __wrap_btsnd_hcic_ble_rc_param_req_reply(uint16_t handle, uint16_t min,
        uint16_t max, uint16_t latency, uint16_t timeout,
        uint16_t min_len, uint16_t max_len)
{
    raise_interval(&min, &max, &latency);
    return __real_btsnd_hcic_ble_rc_param_req_reply(handle, min, max, latency,
                                                    timeout, min_len, max_len);
}
