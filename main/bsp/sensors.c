#include <stdio.h>
#include "sensors.h"
#include <string.h>
#include <sys/time.h>
#include "board.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sensors";

/* ================================================================ QMI8658 */
static i2c_master_dev_handle_t s_imu;
static bool s_imu_ok;

#define QMI_WHO_AM_I 0x00
#define QMI_CTRL1    0x02
#define QMI_CTRL2    0x03
#define QMI_CTRL3    0x04
#define QMI_CTRL5    0x06
#define QMI_CTRL7    0x08
#define QMI_TEMP_L   0x33
#define QMI_RESET    0x60

esp_err_t imu_init(void)
{
    s_imu = i2c_bus_add(QMI8658_ADDR);
    int id = s_imu ? i2c_reg_read8(s_imu, QMI_WHO_AM_I) : -1;
    if (id != 0x05) {
        ESP_LOGW(TAG, "QMI8658 not found (id %d)", id);
        return ESP_ERR_NOT_FOUND;
    }
    i2c_reg_write8(s_imu, QMI_RESET, 0xB0);
    vTaskDelay(pdMS_TO_TICKS(15));
    i2c_reg_write8(s_imu, QMI_CTRL1, 0x40);  /* register auto-increment, little endian */
    i2c_reg_write8(s_imu, QMI_CTRL2, 0x16);  /* accel +-4g, ~117 Hz */
    i2c_reg_write8(s_imu, QMI_CTRL3, 0x56);  /* gyro +-512 dps, ~117 Hz */
    i2c_reg_write8(s_imu, QMI_CTRL5, 0x11);  /* low-pass filters on */
    i2c_reg_write8(s_imu, QMI_CTRL7, 0x00);  /* sensors off until needed */
    s_imu_ok = true;
    ESP_LOGI(TAG, "QMI8658 ready");
    return ESP_OK;
}

bool imu_present(void) { return s_imu_ok; }

esp_err_t imu_enable(bool on)
{
    if (!s_imu_ok) return ESP_ERR_INVALID_STATE;
    return i2c_reg_write8(s_imu, QMI_CTRL7, on ? 0x03 : 0x00);
}

esp_err_t imu_read(imu_data_t *d)
{
    if (!s_imu_ok) return ESP_ERR_INVALID_STATE;
    uint8_t b[14];
    esp_err_t e = i2c_reg_read(s_imu, QMI_TEMP_L, b, sizeof(b));
    if (e != ESP_OK) return e;
    int16_t r[7];
    for (int i = 0; i < 7; i++) r[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
    d->temp_c = r[0] / 256.0f;
    /* The sensor X axis points to the left of the screen and Y to the top
       (silkscreen on the back of the board), Z points into the screen. */
    const float ka = 1.0f / 8192.0f, kg = 1.0f / 64.0f;
    d->ax = -r[1] * ka;
    d->ay = -r[2] * ka;
    d->az = -r[3] * ka;
    d->gx = -r[4] * kg;
    d->gy = -r[5] * kg;
    d->gz = -r[6] * kg;
    return ESP_OK;
}

/* ================================================================ PCF85063 */
static i2c_master_dev_handle_t s_rtc;
static bool s_rtc_ok;

static uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

esp_err_t rtc_init(void)
{
    s_rtc = i2c_bus_add(PCF85063_ADDR);
    uint8_t r[7];
    if (!s_rtc || i2c_reg_read(s_rtc, 0x04, r, 7) != ESP_OK) {
        ESP_LOGW(TAG, "PCF85063 not found");
        return ESP_ERR_NOT_FOUND;
    }
    s_rtc_ok = true;
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();

    struct tm t = {0};
    bool valid = !(r[0] & 0x80); /* oscillator-stop flag */
    t.tm_sec = bcd2bin(r[0] & 0x7F);
    t.tm_min = bcd2bin(r[1] & 0x7F);
    t.tm_hour = bcd2bin(r[2] & 0x3F);
    t.tm_mday = bcd2bin(r[3] & 0x3F);
    t.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
    t.tm_year = bcd2bin(r[6]) + 100;
    t.tm_isdst = -1;
    /* the factory firmware leaves a bogus year (2056): treat anything odd as unset */
    if (!valid || t.tm_year < 124 || t.tm_year > 145 || t.tm_mon < 0 || t.tm_mon > 11 || t.tm_mday < 1) {
        ESP_LOGW(TAG, "RTC time not set, using the firmware build time");
        static const char *mon = "JanFebMarAprMayJunJulAugSepOctNovDec";
        char m[4] = {0};
        int d = 1, y = 2026, hh = 12, mm = 0, ss = 0;
        sscanf(__DATE__, "%3s %d %d", m, &d, &y);
        sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
        const char *f = strstr(mon, m);
        memset(&t, 0, sizeof(t));
        t.tm_year = y - 1900; t.tm_mon = f ? (f - mon) / 3 : 0; t.tm_mday = d;
        t.tm_hour = hh; t.tm_min = mm; t.tm_sec = ss; t.tm_isdst = -1;
        mktime(&t);
        rtc_set(&t);
        return ESP_OK;
    }
    time_t now = mktime(&t);
    struct timeval tv = {.tv_sec = now};
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "RTC %04d-%02d-%02d %02d:%02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, t.tm_sec);
    return ESP_OK;
}

bool rtc_present(void) { return s_rtc_ok; }

esp_err_t rtc_set(const struct tm *in)
{
    struct tm t = *in;
    t.tm_isdst = -1;
    time_t now = mktime(&t); /* normalises the fields and computes the weekday */
    struct timeval tv = {.tv_sec = now};
    settimeofday(&tv, NULL);
    if (!s_rtc_ok) return ESP_ERR_INVALID_STATE;
    uint8_t r[7] = {
        bin2bcd(t.tm_sec), bin2bcd(t.tm_min), bin2bcd(t.tm_hour), bin2bcd(t.tm_mday),
        (uint8_t)t.tm_wday, bin2bcd(t.tm_mon + 1), bin2bcd(t.tm_year % 100),
    };
    return i2c_reg_write(s_rtc, 0x04, r, 7);
}
