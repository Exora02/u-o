#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define SD_MOUNT "/sd"

typedef struct {
    bool mounted;
    char name[8];
    const char *type;     /* "SDHC/SDXC", "SDSC", "MMC" */
    uint64_t total_bytes;
    uint64_t free_bytes;
    uint32_t freq_khz;
} sd_info_t;

esp_err_t sd_mount(void);
void sd_unmount(void);
bool sd_is_mounted(void);
esp_err_t sd_get_info(sd_info_t *info);
/* write then read back `bytes` (verify), speeds in KB/s */
esp_err_t sd_benchmark(uint32_t bytes, uint32_t *write_kbs, uint32_t *read_kbs, bool *verify_ok);
