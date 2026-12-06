/*
 * BOOT / PWR / KEY buttons. Interrupt driven (also light-sleep wake sources):
 * the task sleeps until a press, then polls every 10 ms until everything is released.
 */
#include "buttons.h"
#include "board.h"
#include "display.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LONG_MS 600

static const gpio_num_t s_pins[BTN_COUNT] = {BTN_PIN_BOOT, BTN_PIN_PWR, BTN_PIN_KEY};
static const char *s_names[BTN_COUNT] = {"BOOT", "PWR", "KEY"};
/* BOOT and KEY pull the pin low; PWR goes through an inverting transistor (T1) to
   GPIO18, which is low at rest and high while pressed */
static const uint8_t s_active[BTN_COUNT] = {0, 1, 0};
static btn_cb_t s_cb;
static TaskHandle_t s_task;
static volatile bool s_down[BTN_COUNT];
static volatile int8_t s_inject[BTN_COUNT] = {-1, -1, -1};
static int64_t s_t_down[BTN_COUNT];
static bool s_long_sent[BTN_COUNT];

const char *buttons_name(btn_id_t id) { return s_names[id]; }
bool buttons_is_down(btn_id_t id) { return s_down[id]; }
uint32_t buttons_held_ms(btn_id_t id)
{
    return s_down[id] ? (uint32_t)((esp_timer_get_time() - s_t_down[id]) / 1000) : 0;
}

void buttons_inject(btn_id_t id, bool down)
{
    s_inject[id] = down;
    if (s_task) xTaskNotifyGive(s_task);
}

static void IRAM_ATTR btn_isr(void *arg)
{
    gpio_intr_disable((gpio_num_t)(intptr_t)arg);
    if (!s_task) return;
    BaseType_t hp = pdFALSE;
    vTaskNotifyGiveFromISR(s_task, &hp);
    portYIELD_FROM_ISR(hp);
}

static void emit(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    if (s_cb) s_cb(id, ev, held);
}

static void btn_task(void *arg)
{
    uint8_t stable[BTN_COUNT] = {0};
    for (;;) {
        bool any_down = false;
        for (int i = 0; i < BTN_COUNT; i++) {
            bool raw = s_inject[i] >= 0 ? s_inject[i] : gpio_get_level(s_pins[i]) == s_active[i];
            /* 2-sample debounce */
            if (raw != s_down[i]) {
                if (++stable[i] >= 2) {
                    stable[i] = 0;
                    int64_t now = esp_timer_get_time();
                    s_down[i] = raw;
                    if (raw) {
                        s_t_down[i] = now;
                        s_long_sent[i] = false;
                        emit(i, BTN_EV_DOWN, 0);
                    } else {
                        uint32_t held = (now - s_t_down[i]) / 1000;
                        if (s_inject[i] == 0) s_inject[i] = -1;
                        emit(i, BTN_EV_UP, held);
                        if (!s_long_sent[i]) emit(i, BTN_EV_CLICK, held);
                    }
                }
            } else {
                stable[i] = 0;
            }
            if (s_down[i] && !s_long_sent[i] && buttons_held_ms(i) >= LONG_MS) {
                s_long_sent[i] = true;
                emit(i, BTN_EV_LONG, LONG_MS);
            }
            any_down |= s_down[i] || raw;
        }
        if (any_down) {
            vTaskDelay(pdMS_TO_TICKS(10));
        } else {
            for (int i = 0; i < BTN_COUNT; i++) gpio_intr_enable(s_pins[i]);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
    }
}

void buttons_init(btn_cb_t cb)
{
    s_cb = cb;
    gpio_install_isr_service(0);   /* may already be installed by the touch driver */
    for (int i = 0; i < BTN_COUNT; i++) {
        gpio_config_t c = {
            .pin_bit_mask = 1ULL << s_pins[i],
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = s_active[i] ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE,
            .intr_type = GPIO_INTR_DISABLE,   /* enabled by the task */
        };
        gpio_config(&c);
        gpio_int_type_t lvl = s_active[i] ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL;
        gpio_set_intr_type(s_pins[i], lvl);
        gpio_intr_disable(s_pins[i]);
        gpio_isr_handler_add(s_pins[i], btn_isr, (void *)(intptr_t)s_pins[i]);
        gpio_wakeup_enable(s_pins[i], lvl);
    }
    esp_sleep_enable_gpio_wakeup();
    /* start the task only once every pin is configured: it enables the interrupts */
    xTaskCreate(btn_task, "btn", 3072, NULL, 6, &s_task);
}
