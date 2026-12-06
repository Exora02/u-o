#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

esp_err_t i2c_bus_init(void);
i2c_master_bus_handle_t i2c_bus_handle(void);

/* Add a device on the shared bus (400 kHz) */
i2c_master_dev_handle_t i2c_bus_add(uint8_t addr7);

esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len);
esp_err_t i2c_reg_write8(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val);
int i2c_reg_read8(i2c_master_dev_handle_t dev, uint8_t reg); /* <0 on error */
