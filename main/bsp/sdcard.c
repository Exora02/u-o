/* TF card in SPI mode, sharing the SPI2 bus with the AMOLED */
#include "sdcard.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "board.h"
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "sd_protocol_defs.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "sd";
static sdmmc_card_t *s_card;

bool sd_is_mounted(void) { return s_card != NULL; }

esp_err_t sd_mount(void)
{
    if (s_card) return ESP_OK;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = LCD_HOST;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT; /* 20 MHz */
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.gpio_cs = SD_PIN_CS;
    dev.host_id = LCD_HOST;
    esp_vfs_fat_sdmmc_mount_config_t mcfg = {
        .format_if_mount_failed = false,
        .max_files = 3,
        .allocation_unit_size = 16 * 1024,
    };
    esp_err_t e = esp_vfs_fat_sdspi_mount(SD_MOUNT, &host, &dev, &mcfg, &s_card);
    if (e != ESP_OK) {
        s_card = NULL;
        ESP_LOGW(TAG, "mount failed: %s", esp_err_to_name(e));
    } else {
        sdmmc_card_print_info(stdout, s_card);
    }
    return e;
}

void sd_unmount(void)
{
    if (!s_card) return;
    esp_vfs_fat_sdcard_unmount(SD_MOUNT, s_card);
    s_card = NULL;
    /* keep the card deselected while the LCD uses the bus */
    gpio_config_t cs = {.pin_bit_mask = 1ULL << SD_PIN_CS, .mode = GPIO_MODE_OUTPUT, .pull_up_en = 1};
    gpio_config(&cs);
    gpio_set_level(SD_PIN_CS, 1);
}

esp_err_t sd_get_info(sd_info_t *info)
{
    memset(info, 0, sizeof(*info));
    if (!s_card) return ESP_ERR_INVALID_STATE;
    info->mounted = true;
    memcpy(info->name, s_card->cid.name, sizeof(s_card->cid.name));
    info->name[sizeof(s_card->cid.name)] = 0;
    info->type = s_card->is_mmc ? "MMC" : (s_card->ocr & SD_OCR_SDHC_CAP) ? "SDHC/SDXC" : "SDSC";
    info->freq_khz = s_card->real_freq_khz;
    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(SD_MOUNT, &total, &freeb) == ESP_OK) {
        info->total_bytes = total;
        info->free_bytes = freeb;
    } else {
        info->total_bytes = (uint64_t)s_card->csd.capacity * s_card->csd.sector_size;
    }
    return ESP_OK;
}

esp_err_t sd_benchmark(uint32_t bytes, uint32_t *wkbs, uint32_t *rkbs, bool *ok)
{
    if (!s_card) return ESP_ERR_INVALID_STATE;
    const size_t blk = 8192;
    uint8_t *buf = malloc(blk);
    if (!buf) return ESP_ERR_NO_MEM;
    const char *path = SD_MOUNT "/aiio_test.bin";
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return ESP_FAIL; }
    int64_t t0 = esp_timer_get_time();
    for (uint32_t done = 0; done < bytes; done += blk) {
        for (size_t i = 0; i < blk; i++) buf[i] = (uint8_t)((done + i) * 31 + 7);
        if (fwrite(buf, 1, blk, f) != blk) break;
    }
    fclose(f);
    int64_t t1 = esp_timer_get_time();
    *ok = true;
    f = fopen(path, "rb");
    if (!f) { free(buf); return ESP_FAIL; }
    int64_t t2 = esp_timer_get_time();
    for (uint32_t done = 0; done < bytes; done += blk) {
        if (fread(buf, 1, blk, f) != blk) { *ok = false; break; }
        for (size_t i = 0; i < blk; i += 97)
            if (buf[i] != (uint8_t)((done + i) * 31 + 7)) { *ok = false; break; }
    }
    int64_t t3 = esp_timer_get_time();
    fclose(f);
    remove(path);
    free(buf);
    *wkbs = (uint32_t)((uint64_t)bytes * 1000000 / 1024 / (t1 - t0 + 1));
    *rkbs = (uint32_t)((uint64_t)bytes * 1000000 / 1024 / (t3 - t2 + 1));
    return ESP_OK;
}
