#pragma once
#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

/* ---- QMI8658 6-axis IMU ---- */
typedef struct {
    float ax, ay, az;   /* g, in screen coordinates: +x right, +y down, +z out of the screen */
    float gx, gy, gz;   /* deg/s, same axes */
    float temp_c;
} imu_data_t;

esp_err_t imu_init(void);
bool imu_present(void);
esp_err_t imu_enable(bool on);   /* sensors are powered down when not used */
esp_err_t imu_read(imu_data_t *d);

/* ---- PCF85063 RTC ---- */
esp_err_t rtc_init(void);        /* also sets the system clock from the RTC */
bool rtc_present(void);
esp_err_t rtc_set(const struct tm *t); /* also updates the system clock */
