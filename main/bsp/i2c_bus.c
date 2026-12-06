#include "i2c_bus.h"
#include <string.h>
#include "board.h"
#include "esp_log.h"

static const char *TAG = "i2c";
static i2c_master_bus_handle_t s_bus;

esp_err_t i2c_bus_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = BOARD_I2C_PORT,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        /* XTAL clock: no PM lock needed, keeps working while the CPU frequency scales */
        .clk_source = I2C_CLK_SRC_XTAL,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) ESP_LOGE(TAG, "bus init failed: %s", esp_err_to_name(err));
    return err;
}

i2c_master_bus_handle_t i2c_bus_handle(void) { return s_bus; }

i2c_master_dev_handle_t i2c_bus_add(uint8_t addr7)
{
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr7,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(s_bus, &dc, &dev) != ESP_OK) return NULL;
    return dev;
}

esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, 50);
}

esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len)
{
    uint8_t tmp[17];
    if (len > 16) return ESP_ERR_INVALID_SIZE;
    tmp[0] = reg;
    memcpy(&tmp[1], buf, len);
    return i2c_master_transmit(dev, tmp, len + 1, 50);
}

esp_err_t i2c_reg_write8(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    return i2c_reg_write(dev, reg, &val, 1);
}

int i2c_reg_read8(i2c_master_dev_handle_t dev, uint8_t reg)
{
    uint8_t v;
    if (i2c_reg_read(dev, reg, &v, 1) != ESP_OK) return -1;
    return v;
}
