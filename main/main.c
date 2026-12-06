/*
 * aiio OS for the Waveshare ESP32-C6-Touch-AMOLED-2.16
 */
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_system.h"
#include "i2c_bus.h"
#include "pmu.h"
#include "display.h"
#include "sensors.h"
#include "audio.h"
#include "os.h"
#include "settings.h"
#include "app_claude.h"
#include "remote.h"

static const char *TAG = "main";

void app_main(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    remote_start();

    ESP_ERROR_CHECK(i2c_bus_init());
    if (axp_init() != ESP_OK) ESP_LOGE(TAG, "AXP2101 not found");
    ESP_ERROR_CHECK(display_init());
    if (rtc_init() != ESP_OK) ESP_LOGW(TAG, "RTC not found");
    if (imu_init() != ESP_OK) ESP_LOGW(TAG, "IMU not found");
    if (audio_init() != ESP_OK) ESP_LOGW(TAG, "audio init failed");

    os_register_app(&app_claude);
    os_register_app(&app_settings);
    os_start();
    display_start();
    ESP_LOGI(TAG, "boot done, free heap %u", (unsigned)esp_get_free_heap_size());
}
