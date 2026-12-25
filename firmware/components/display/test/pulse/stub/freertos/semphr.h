/* Mutexes (and vTaskSuspend()) for epd_pulse.cpp; the Linux program's
 * FreeRTOS stand-in has neither. */
#pragma once
#include <mutex>
#include "freertos/task.h"
typedef std::mutex *SemaphoreHandle_t;
static inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new std::mutex; }
static inline void xSemaphoreTake(SemaphoreHandle_t m, TickType_t) { m->lock(); }
static inline void xSemaphoreGive(SemaphoreHandle_t m) { m->unlock(); }
extern "C" void vTaskSuspend(TaskHandle_t t);
