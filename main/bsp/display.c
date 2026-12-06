/*
 * CO5300 AMOLED (QSPI) + CST9220 touch + LVGL 9 glue.
 * No full frame buffer (the C6 has no PSRAM): LVGL renders 40-line stripes
 * into two DMA buffers while the previous stripe is being sent.
 */
#include "display.h"
#include <string.h>
#include "board.h"
#include "i2c_bus.h"
#include "pmu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_sh8601.h"
#include "esp_lcd_touch_cst9217.h"
#include "esp_timer.h"
#include "esp_pm.h"
#include "esp_log.h"

static const char *TAG = "display";

#define BUF_LINES 40

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_tp;
static lv_display_t *s_disp;
static lv_indev_t *s_touch;
static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_flush_sem;
static TaskHandle_t s_task;
static esp_pm_lock_handle_t s_pm_lock;
static volatile bool s_flushing;
static volatile bool s_tp_irq;
static volatile bool s_tp_wake_mode;
static display_capture_cb_t s_capture_cb;
static void (*s_pre_hook)(void);
static void (*volatile s_call_fn)(void *);
static void *s_call_arg;
static SemaphoreHandle_t s_call_mutex, s_call_done;

/* CO5300 init sequence from the Waveshare 2.16" LVGL demo (brightness kept at 0) */
static const sh8601_lcd_init_cmd_t s_init_cmds[] = {
    {0x11, (uint8_t[]){0x00}, 0, 120},
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x36, (uint8_t[]){0x30}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0x00}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x29, (uint8_t[]){0x00}, 0, 20},
};

static inline int lcd_cmd(uint8_t c) { return (0x02 << 24) | (c << 8); }

/* ------------------------------------------------------------------ lock */
bool ui_lock(int timeout_ms)
{
    TickType_t t = timeout_ms < 0 ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTakeRecursive(s_lock, t) == pdTRUE;
}
void ui_unlock(void) { xSemaphoreGiveRecursive(s_lock); }
void ui_wake(void) { if (s_task) xTaskNotifyGive(s_task); }
void IRAM_ATTR ui_wake_from_isr(void)
{
    BaseType_t hp = pdFALSE;
    if (s_task) vTaskNotifyGiveFromISR(s_task, &hp);
    portYIELD_FROM_ISR(hp);
}

bool display_running(void) { return s_task != NULL; }
lv_display_t *display_get(void) { return s_disp; }
lv_indev_t *display_touch_indev(void) { return s_touch; }
void display_set_capture_cb(display_capture_cb_t cb) { s_capture_cb = cb; }
void display_set_pre_hook(void (*hook)(void)) { s_pre_hook = hook; }

void display_run_in_ui(void (*fn)(void *), void *arg)
{
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    s_call_arg = arg;
    s_call_fn = fn;
    ui_wake();
    xSemaphoreTake(s_call_done, portMAX_DELAY);
    xSemaphoreGive(s_call_mutex);
}

/* ------------------------------------------------------------------ panel */
void display_set_brightness_raw(uint8_t v)
{
    esp_lcd_panel_io_tx_param(s_io, lcd_cmd(0x51), &v, 1);
}

void display_panel_sleep(bool sleep)
{
    if (sleep) {
        esp_lcd_panel_io_tx_param(s_io, lcd_cmd(0x28), NULL, 0);
        esp_lcd_panel_io_tx_param(s_io, lcd_cmd(0x10), NULL, 0);
    } else {
        esp_lcd_panel_io_tx_param(s_io, lcd_cmd(0x11), NULL, 0);
        vTaskDelay(pdMS_TO_TICKS(120));
        esp_lcd_panel_io_tx_param(s_io, lcd_cmd(0x29), NULL, 0);
    }
}

static bool IRAM_ATTR on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    BaseType_t hp = pdFALSE;
    s_flushing = false;
    xSemaphoreGiveFromISR(s_flush_sem, &hp);
    return hp == pdTRUE;
}

static volatile uint32_t s_frames;
uint32_t display_frame_count(void) { return s_frames; }

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    if (lv_display_flush_is_last(d)) s_frames++;
    if (s_capture_cb) s_capture_cb(a, px);
    lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));
    s_flushing = true;
    esp_lcd_panel_draw_bitmap(s_panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
    /* completion is reported through flush_wait_cb (DMA done ISR) */
}

static void flush_wait_cb(lv_display_t *d)
{
    while (s_flushing) xSemaphoreTake(s_flush_sem, pdMS_TO_TICKS(20));
}

/* The CO5300 needs even start / odd end coordinates */
static void rounder_cb(lv_event_t *e)
{
    lv_area_t *a = lv_event_get_param(e);
    a->x1 &= ~1;
    a->y1 &= ~1;
    a->x2 |= 1;
    a->y2 |= 1;
}

/* ------------------------------------------------------------------ touch */
static void IRAM_ATTR tp_isr(esp_lcd_touch_handle_t tp)
{
    /* in wake mode the pin is level triggered (needed for light-sleep wakeup):
       mask it until the screen is back on to avoid an interrupt storm */
    if (s_tp_wake_mode) gpio_intr_disable(TP_PIN_INT);
    s_tp_irq = true;
    ui_wake_from_isr();
}

bool display_touch_irq_pending(void) { return s_tp_irq; }

void display_touch_wake_mode(bool en)
{
    if (!s_tp) return;
    s_tp_irq = false;
    s_tp_wake_mode = en;
    if (en) {
        gpio_wakeup_enable(TP_PIN_INT, GPIO_INTR_LOW_LEVEL);
        gpio_intr_enable(TP_PIN_INT);
    } else {
        gpio_wakeup_disable(TP_PIN_INT);
        gpio_set_intr_type(TP_PIN_INT, GPIO_INTR_NEGEDGE);
        gpio_intr_enable(TP_PIN_INT);
    }
}

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    static bool pressed;
    static int16_t lx, ly;
    static uint8_t poll_div, err_cnt;

    /* read the controller only when it signalled something, or while a finger is down,
       plus a slow safety poll */
    if (s_tp_irq || pressed || (++poll_div & 7) == 0) {
        s_tp_irq = false;
        esp_err_t r = esp_lcd_touch_read_data(s_tp);
        if (r == ESP_OK) {
            esp_lcd_touch_point_data_t pt[1];
            uint8_t cnt = 0;
            esp_lcd_touch_get_data(s_tp, pt, &cnt, 1);
            err_cnt = 0;
            if (cnt) {
                lx = pt[0].x;
                ly = pt[0].y;
                pressed = true;
            } else {
                pressed = false;
            }
        } else if (++err_cnt >= 3) {
            pressed = false;
        }
    }
    data->point.x = lx;
    data->point.y = ly;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static uint32_t tick_cb(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

/* ------------------------------------------------------------------ task */
static void ui_task(void *arg)
{
    for (;;) {
        uint32_t wait;
        xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
        esp_pm_lock_acquire(s_pm_lock);
        if (s_pre_hook) s_pre_hook();
        if (s_call_fn) {
            void (*fn)(void *) = s_call_fn;
            s_call_fn = NULL;
            fn(s_call_arg);
            xSemaphoreGive(s_call_done);
        }
        wait = lv_timer_handler();
        esp_pm_lock_release(s_pm_lock);
        xSemaphoreGiveRecursive(s_lock);
        if (wait == LV_NO_TIMER_READY || wait > 1000) wait = 1000;
        if (wait < 2) wait = 2;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
    }
}

void display_start(void)
{
    xTaskCreate(ui_task, "ui", 8192, NULL, 5, &s_task);
}

/* ------------------------------------------------------------------ init */
esp_err_t display_init(void)
{
    s_lock = xSemaphoreCreateRecursiveMutex();
    s_flush_sem = xSemaphoreCreateBinary();
    s_call_mutex = xSemaphoreCreateMutex();
    s_call_done = xSemaphoreCreateBinary();
    esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "ui", &s_pm_lock);

    /* Keep the SD card deselected so it ignores the LCD traffic on the shared lines */
    gpio_config_t sdcs = {.pin_bit_mask = 1ULL << SD_PIN_CS, .mode = GPIO_MODE_OUTPUT, .pull_up_en = 1};
    gpio_config(&sdcs);
    gpio_set_level(SD_PIN_CS, 1);

    /* Panel power-cycle through ALDO3 acts as the reset line */
    pmu_set_aldo(3, true);
    vTaskDelay(pdMS_TO_TICKS(20));
    pmu_set_aldo(3, false);
    vTaskDelay(pdMS_TO_TICKS(60));
    pmu_set_aldo(3, true);
    vTaskDelay(pdMS_TO_TICKS(100));

    spi_bus_config_t bus = {
        .sclk_io_num = LCD_PIN_SCLK,
        .data0_io_num = LCD_PIN_D0,
        .data1_io_num = LCD_PIN_D1,
        .data2_io_num = LCD_PIN_D2,
        .data3_io_num = LCD_PIN_D3,
        .max_transfer_sz = LCD_W * BUF_LINES * 2 + 64,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = SH8601_PANEL_IO_QSPI_CONFIG(LCD_PIN_CS, NULL, NULL);
    io_cfg.trans_queue_depth = 4;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_cfg, &s_io));

    sh8601_vendor_config_t vendor = {
        .init_cmds = s_init_cmds,
        .init_cmds_size = sizeof(s_init_cmds) / sizeof(s_init_cmds[0]),
        .flags.use_qspi_interface = 1,
    };
    esp_lcd_panel_dev_config_t pcfg = {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(s_io, &pcfg, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));

    /* Touch */
    esp_lcd_panel_io_handle_t tp_io;
    esp_lcd_panel_io_i2c_config_t tp_io_cfg = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    tp_io_cfg.scl_speed_hz = 400000;
    esp_err_t err = esp_lcd_new_panel_io_i2c(i2c_bus_handle(), &tp_io_cfg, &tp_io);
    if (err == ESP_OK) {
        esp_lcd_touch_config_t tcfg = {
            .x_max = LCD_W - 1,
            .y_max = LCD_H - 1,
            .rst_gpio_num = TP_PIN_RST,
            .int_gpio_num = TP_PIN_INT,
            .levels = {.reset = 0, .interrupt = 0},
            .flags = {.swap_xy = 1, .mirror_x = 0, .mirror_y = 1},
            .interrupt_callback = tp_isr,
        };
        err = esp_lcd_touch_new_i2c_cst9217(tp_io, &tcfg, &s_tp);
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "touch init failed: %s", esp_err_to_name(err));

    /* LVGL */
    lv_init();
    lv_tick_set_cb(tick_cb);
    s_disp = lv_display_create(LCD_W, LCD_H);
    size_t bsz = LCD_W * BUF_LINES * 2;
    void *b1 = heap_caps_malloc(bsz, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void *b2 = heap_caps_malloc(bsz, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(b1 && b2);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_disp, b1, b2, bsz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_disp, flush_cb);
    lv_display_set_flush_wait_cb(s_disp, flush_wait_cb);
    lv_display_add_event_cb(s_disp, rounder_cb, LV_EVENT_INVALIDATE_AREA, NULL);

    const esp_lcd_panel_io_callbacks_t cbs = {.on_color_trans_done = on_trans_done};
    esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, NULL);

    if (s_tp) {
        s_touch = lv_indev_create();
        lv_indev_set_type(s_touch, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(s_touch, touch_read_cb);
        lv_indev_set_display(s_touch, s_disp);
    }
    ESP_LOGI(TAG, "display ready, free heap %u", (unsigned)esp_get_free_heap_size());
    return ESP_OK;
}
