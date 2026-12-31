/* keep_awake.h -- keeps the chip out of automatic light sleep
 * (CONFIG_DRAFTLING_LIGHT_SLEEP) while something runs that a sleep would
 * stop and that takes no power management lock of its own: a PWM output,
 * an e-paper panel the chip scans itself. ESP-IDF's SPI, I2C and SDMMC
 * drivers take theirs. No-op on other builds. */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_DRAFTLING_LIGHT_SLEEP)
#include <esp_pm.h>

class KeepAwake {
public:
    explicit constexpr KeepAwake(const char *name) : m_name(name) {}
    /* Not counted: hold(true) twice is one hold. One task at a time. */
    void hold(bool on)
    {
        if (on == m_held) return;
        if (!m_lock && esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, m_name,
                                          &m_lock) != ESP_OK) return;
        if (on) esp_pm_lock_acquire(m_lock);
        else    esp_pm_lock_release(m_lock);
        m_held = on;
    }
private:
    const char          *m_name;
    esp_pm_lock_handle_t m_lock = nullptr;
    bool                 m_held = false;
};
#else
class KeepAwake {
public:
    explicit constexpr KeepAwake(const char *) {}
    void hold(bool) {}
};
#endif
