/* Minimal AXP2101 driver (only what the OS needs) */
#include "pmu.h"
#include "board.h"
#include "i2c_bus.h"
#include "esp_log.h"

static const char *TAG = "pmu";
static i2c_master_dev_handle_t s_dev;

static void set_bits(uint8_t reg, uint8_t mask, bool on)
{
    int v = i2c_reg_read8(s_dev, reg);
    if (v < 0) return;
    uint8_t nv = on ? (v | mask) : (v & ~mask);
    if (nv != v) i2c_reg_write8(s_dev, reg, nv);
}

esp_err_t axp_init(void)
{
    s_dev = i2c_bus_add(AXP2101_ADDR);
    if (!s_dev) return ESP_FAIL;
    int id = i2c_reg_read8(s_dev, 0x03);
    if (id < 0) {
        ESP_LOGE(TAG, "AXP2101 not responding");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "AXP2101 chip id 0x%02x", id);

    /* DCDC1 3.3V (ESP32 + peripherals) */
    i2c_reg_write8(s_dev, 0x82, (3300 - 1500) / 100);
    /* ALDO1..4 3.3V: mic/codec, touch, LCD, SD */
    for (int r = 0x92; r <= 0x95; r++) i2c_reg_write8(s_dev, r, (3300 - 500) / 100);
    set_bits(0x90, 0x0F, true);

    /* Battery detection, fuel gauge and ADC channels (batt, vbus, vsys, die temp) */
    set_bits(0x68, 0x01, true);
    set_bits(0x18, 0x08, true);
    set_bits(0x30, 0x1D, true);

    /* Power-key IRQs (edges, long, short) so we can poll their status flags */
    set_bits(0x41, 0x0F, true);
    i2c_reg_write8(s_dev, 0x48, 0xFF);
    i2c_reg_write8(s_dev, 0x49, 0xFF);
    i2c_reg_write8(s_dev, 0x4A, 0xFF);
    return ESP_OK;
}

void pmu_set_aldo(int n, bool on)
{
    if (n < 1 || n > 4) return;
    set_bits(0x90, 1 << (n - 1), on);
}

uint8_t pmu_read_pkey(void)
{
    if (!s_dev) return 0;
    int v = i2c_reg_read8(s_dev, 0x49);
    if (v <= 0) return 0;
    uint8_t f = v & 0x0F;
    if (f) i2c_reg_write8(s_dev, 0x49, f);
    return f;
}

void pmu_get_status(pmu_status_t *st)
{
    uint8_t s[2] = {0};
    uint8_t b[2], vb[2], t[2];
    i2c_reg_read(s_dev, 0x00, s, 2);
    st->battery_present = s[0] & 0x08;
    st->vbus_present = (s[0] & 0x20) && !(s[1] & 0x08);
    st->charging = ((s[1] >> 5) & 0x03) == 0x01;
    st->charge_state = s[1] & 0x07;
    st->percent = -1;
    st->battery_mv = 0;
    if (st->battery_present) {
        int p = i2c_reg_read8(s_dev, 0xA4);
        st->percent = (p >= 0 && p <= 100) ? p : -1;
        if (i2c_reg_read(s_dev, 0x34, b, 2) == ESP_OK) st->battery_mv = ((b[0] & 0x1F) << 8) | b[1];
    }
    st->vbus_mv = 0;
    if (st->vbus_present && i2c_reg_read(s_dev, 0x38, vb, 2) == ESP_OK) st->vbus_mv = ((vb[0] & 0x3F) << 8) | vb[1];
    st->die_temp_c = 0;
    if (i2c_reg_read(s_dev, 0x3C, t, 2) == ESP_OK) {
        int raw = ((t[0] & 0x3F) << 8) | t[1];
        st->die_temp_c = 22.0f + (7274 - raw) / 20.0f;
    }
}

void pmu_power_off(void)
{
    set_bits(0x10, 0x01, true);
}
