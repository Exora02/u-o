#pragma once
/*
 * Waveshare ESP32-C6-Touch-AMOLED-2.16 pin map
 * (from the official Waveshare demos + schematic)
 */
#include "driver/gpio.h"

/* Shared I2C bus: AXP2101, CST9220 touch, QMI8658, PCF85063, ES8311, ES7210 */
#define BOARD_I2C_PORT      0
#define BOARD_I2C_SCL       GPIO_NUM_7
#define BOARD_I2C_SDA       GPIO_NUM_8

/* CO5300 AMOLED 480x480 on QSPI (SPI2). The SD card shares CLK/D0/D1. */
#define LCD_HOST            SPI2_HOST
#define LCD_W               480
#define LCD_H               480
#define LCD_PIN_SCLK        GPIO_NUM_0
#define LCD_PIN_D0          GPIO_NUM_1
#define LCD_PIN_D1          GPIO_NUM_2
#define LCD_PIN_D2          GPIO_NUM_3
#define LCD_PIN_D3          GPIO_NUM_4
#define LCD_PIN_CS          GPIO_NUM_15

/* Touch */
#define TP_PIN_INT          GPIO_NUM_5
#define TP_PIN_RST          GPIO_NUM_11

/* TF card (SPI mode on the LCD bus) */
#define SD_PIN_CS           GPIO_NUM_6

/* Audio: ES8311 (DAC/speaker) + ES7210 (dual mic ADC) */
#define I2S_PIN_MCLK        GPIO_NUM_19
#define I2S_PIN_BCLK        GPIO_NUM_20
#define I2S_PIN_WS          GPIO_NUM_22
#define I2S_PIN_DOUT        GPIO_NUM_23
#define I2S_PIN_DIN         GPIO_NUM_21

/* Buttons, all on the top edge, left to right: BOOT, PWR, KEY (active low).
   PWR also drives the AXP2101 PWRON pin (long press = power off). */
#define BTN_PIN_BOOT        GPIO_NUM_9
#define BTN_PIN_PWR         GPIO_NUM_18
#define BTN_PIN_KEY         GPIO_NUM_10

/* IMU interrupts */
#define IMU_PIN_INT1        GPIO_NUM_16
#define IMU_PIN_INT2        GPIO_NUM_17

/* I2C 7-bit addresses */
#define AXP2101_ADDR        0x34
#define QMI8658_ADDR        0x6B
#define PCF85063_ADDR       0x51
