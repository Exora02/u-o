#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    bool  battery_present;
    bool  vbus_present;
    bool  charging;
    uint8_t charge_state;   /* 0 tri,1 pre,2 CC,3 CV,4 done,5 stop */
    int   percent;          /* -1 if no battery */
    int   battery_mv;
    int   vbus_mv;
    float die_temp_c;
} pmu_status_t;

/* Power-key edge flags returned by pmu_read_pkey() */
#define PMU_PKEY_RELEASE  0x01  /* positive edge */
#define PMU_PKEY_PRESS    0x02  /* negative edge */
#define PMU_PKEY_LONG     0x04
#define PMU_PKEY_SHORT    0x08

esp_err_t axp_init(void);
void pmu_set_aldo(int n, bool on);     /* n = 1..4 */
uint8_t pmu_read_pkey(void);           /* read + clear the power key IRQ flags */
void pmu_get_status(pmu_status_t *st);
void pmu_power_off(void);
