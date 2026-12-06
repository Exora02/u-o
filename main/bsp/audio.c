/*
 * ES8311 (speaker DAC) + ES7210 (2 mics ADC) through esp_codec_dev.
 * Everything runs in a small audio task; the codecs are only powered while used.
 */
#include "audio.h"
#include <math.h>
#include <string.h>
#include "board.h"
#include "i2c_bus.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "audio";

#define CHUNK 512 /* stereo frames per I/O call (32 ms) */

typedef enum { CMD_REC, CMD_PLAY, CMD_BEEP, CMD_STREAM } cmd_type_t;
typedef struct { cmd_type_t type; int a, b; } cmd_t;

static esp_codec_dev_handle_t s_spk, s_mic;
static QueueHandle_t s_q;
static int16_t *s_rec;
static uint32_t s_rec_cap, s_rec_len;
static volatile bool s_stop;
static volatile audio_status_t s_st;
static int s_volume = 70;
static volatile cmd_type_t s_last = CMD_BEEP;   /* type of the last command queued */

/* live stream: s_stream_on = wanted, s_stream_active = the loop runs (both under s_mux) */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_stream_on, s_stream_active;
static audio_sink_t s_sink;

static const esp_codec_dev_sample_info_t s_fs = {
    .bits_per_sample = 16, .channel = 2, .sample_rate = AUDIO_RATE,
};

void audio_set_volume(int v) { s_volume = v < 0 ? 0 : v > 100 ? 100 : v; if (s_spk) esp_codec_dev_set_out_vol(s_spk, s_volume); }
bool audio_has_recording(void) { return s_rec && s_rec_len > 0; }
uint32_t audio_recording_len(void) { return s_rec_len; }
void audio_stop(void) { s_stop = true; }

void audio_get_status(audio_status_t *st)
{
    memcpy(st, (const void *)&s_st, sizeof(*st));
}

bool audio_take_rec_done(void)
{
    bool d = s_st.rec_done;
    s_st.rec_done = false;
    return d;
}

void audio_free_recording(void)
{
    if (s_st.state != AUDIO_IDLE) return;
    free(s_rec);
    s_rec = NULL;
    s_rec_len = s_rec_cap = 0;
}

static float block_rms(const int16_t *p, int n, int stride)
{
    int64_t acc = 0;
    for (int i = 0; i < n; i++) acc += (int32_t)p[i * stride] * p[i * stride];
    return sqrtf((float)acc / n);
}

static float rms_to_level(float rms)
{
    /* -60 dBFS .. 0 dBFS -> 0..1 */
    float db = 20.0f * log10f(rms / 32768.0f + 1e-6f);
    float l = (db + 60.0f) / 60.0f;
    return l < 0 ? 0 : l > 1 ? 1 : l;
}

static void do_record(uint32_t max_ms)
{
    uint32_t want = max_ms * (AUDIO_RATE / 1000);
    free(s_rec);
    s_rec = NULL;
    size_t avail = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    size_t margin = 40 * 1024;
    if (avail < margin + 16000) { ESP_LOGE(TAG, "no RAM for recording"); return; }
    if (want * 2 > avail - margin) want = (avail - margin) / 2;
    s_rec = malloc(want * 2);
    if (!s_rec) return;
    s_rec_cap = want;
    s_rec_len = 0;

    int16_t *buf = malloc(CHUNK * 4);
    esp_codec_dev_open(s_mic, (esp_codec_dev_sample_info_t *)&s_fs);
    esp_codec_dev_set_in_gain(s_mic, 32.0f);
    s_st.state = AUDIO_RECORDING;
    s_st.heard_voice = false;
    s_st.rec_samples = 0;

    float noise = 0;
    int blocks = 0, silent_blocks = 0;
    while (!s_stop && s_rec_len < s_rec_cap) {
        if (esp_codec_dev_read(s_mic, buf, CHUNK * 4) != ESP_CODEC_DEV_OK) continue;
        int n = CHUNK;
        if (s_rec_len + n > s_rec_cap) n = s_rec_cap - s_rec_len;
        for (int i = 0; i < n; i++) {
            int32_t m = ((int32_t)buf[2 * i] + buf[2 * i + 1]) / 2;
            s_rec[s_rec_len + i] = blocks < 3 ? 0 : (int16_t)m; /* drop the start-up click */
        }
        float rms = block_rms(&s_rec[s_rec_len], n, 1);
        s_rec_len += n;
        s_st.rec_samples = s_rec_len;
        s_st.level = rms_to_level(rms);
        blocks++;

        /* simple voice activity detection */
        if (blocks > 3 && blocks <= 10) noise = noise == 0 ? rms : noise * 0.8f + rms * 0.2f;
        if (blocks > 10) {
            float thr = fmaxf(noise * 3.0f, 500.0f);
            if (rms > thr) { s_st.heard_voice = true; silent_blocks = 0; }
            else if (s_st.heard_voice && ++silent_blocks > 38) break; /* ~1.2 s of silence */
        }
    }
    esp_codec_dev_close(s_mic);
    free(buf);
    s_st.level = 0;
    s_st.state = AUDIO_IDLE;
    s_st.rec_done = true;
    ESP_LOGI(TAG, "recorded %.1f s (voice: %d)", s_rec_len / (float)AUDIO_RATE, s_st.heard_voice);
}

static void do_play(void)
{
    if (!s_rec || !s_rec_len) return;
    int16_t *buf = malloc(CHUNK * 4);
    esp_codec_dev_open(s_spk, (esp_codec_dev_sample_info_t *)&s_fs);
    esp_codec_dev_set_out_vol(s_spk, s_volume);
    s_st.state = AUDIO_PLAYING;
    uint32_t pos = 0;
    while (!s_stop && pos < s_rec_len) {
        int n = s_rec_len - pos > CHUNK ? CHUNK : s_rec_len - pos;
        for (int i = 0; i < n; i++) buf[2 * i] = buf[2 * i + 1] = s_rec[pos + i];
        s_st.level = rms_to_level(block_rms(&s_rec[pos], n, 1));
        esp_codec_dev_write(s_spk, buf, n * 4);
        pos += n;
        s_st.play_pos = pos;
    }
    /* flush with silence so the DMA does not loop the last block */
    memset(buf, 0, CHUNK * 4);
    esp_codec_dev_write(s_spk, buf, CHUNK * 4);
    esp_codec_dev_close(s_spk);
    free(buf);
    s_st.level = 0;
    s_st.state = AUDIO_IDLE;
}

static void do_beep(int freq, int ms)
{
    int16_t *buf = malloc(CHUNK * 4);
    esp_codec_dev_open(s_spk, (esp_codec_dev_sample_info_t *)&s_fs);
    esp_codec_dev_set_out_vol(s_spk, s_volume);
    s_st.state = AUDIO_PLAYING;
    int total = ms * AUDIO_RATE / 1000, fade = AUDIO_RATE / 200;
    float ph = 0, inc = 2 * (float)M_PI * freq / AUDIO_RATE;
    for (int done = 0; done < total && !s_stop;) {
        int n = total - done > CHUNK ? CHUNK : total - done;
        for (int i = 0; i < n; i++, done++) {
            float env = 1.0f;
            if (done < fade) env = done / (float)fade;
            else if (total - done < fade) env = (total - done) / (float)fade;
            int16_t v = (int16_t)(sinf(ph) * 12000 * env);
            ph += inc;
            if (ph > 2 * M_PI) ph -= 2 * (float)M_PI;
            buf[2 * i] = buf[2 * i + 1] = v;
        }
        s_st.level = 0.8f;
        esp_codec_dev_write(s_spk, buf, n * 4);
    }
    memset(buf, 0, CHUNK * 4);
    esp_codec_dev_write(s_spk, buf, CHUNK * 4);
    esp_codec_dev_close(s_spk);
    free(buf);
    s_st.level = 0;
    s_st.state = AUDIO_IDLE;
}

/* the microphone, block after block, to s_sink (the PC dictation path) */
static void do_stream(void)
{
    int16_t *buf = malloc(CHUNK * 4);
    taskENTER_CRITICAL(&s_mux);
    bool go = s_stream_on && buf;
    s_stream_active = go;
    taskEXIT_CRITICAL(&s_mux);
    if (!go) { free(buf); return; }
    esp_codec_dev_open(s_mic, (esp_codec_dev_sample_info_t *)&s_fs);
    esp_codec_dev_set_in_gain(s_mic, 32.0f);
    s_st.state = AUDIO_RECORDING;
    int blocks = 0;
    for (;;) {
        taskENTER_CRITICAL(&s_mux);
        go = s_stream_on && !s_stop;
        if (!go) s_stream_active = false;
        taskEXIT_CRITICAL(&s_mux);
        if (!go) break;
        if (esp_codec_dev_read(s_mic, buf, CHUNK * 4) != ESP_CODEC_DEV_OK) continue;
        for (int i = 0; i < CHUNK; i++) buf[i] = (int16_t)(((int32_t)buf[2 * i] + buf[2 * i + 1]) / 2);
        s_st.level = rms_to_level(block_rms(buf, CHUNK, 1));
        if (++blocks > 3) s_sink(buf, CHUNK);   /* the first blocks hold the start-up click */
    }
    esp_codec_dev_close(s_mic);
    free(buf);
    s_st.level = 0;
}

static void audio_task(void *arg)
{
    cmd_t c;
    for (;;) {
        if (xQueueReceive(s_q, &c, portMAX_DELAY) != pdTRUE) continue;
        s_stop = false;
        switch (c.type) {
        case CMD_REC: do_record(c.a); break;
        case CMD_PLAY: do_play(); break;
        case CMD_BEEP: do_beep(c.a, c.b); break;
        case CMD_STREAM: do_stream(); break;
        }
        /* early exits (no RAM...) must not leave the state stuck */
        s_st.level = 0;
        s_st.state = AUDIO_IDLE;
    }
}

static esp_err_t audio_send(cmd_type_t t, int a, int b)
{
    if (!s_q) return ESP_ERR_INVALID_STATE;
    bool idle = s_st.state == AUDIO_IDLE;
    /* the microphone may follow a beep, a beep may follow the end of the microphone */
    bool after = (t == CMD_STREAM && (s_last == CMD_BEEP || s_last == CMD_STREAM)) ||
                 (t == CMD_BEEP && s_last == CMD_STREAM && !s_stream_on);
    if (!idle && !after) return ESP_ERR_INVALID_STATE;
    cmd_t c = {t, a, b};
    if (xQueueSend(s_q, &c, 0) != pdTRUE) return ESP_FAIL;
    s_last = t;
    if (idle) {
        s_st.play_pos = 0;
        s_st.state = t == CMD_REC || t == CMD_STREAM ? AUDIO_RECORDING : AUDIO_PLAYING; /* visible immediately */
    }
    return ESP_OK;
}

esp_err_t audio_record_start(uint32_t max_ms) { return audio_send(CMD_REC, max_ms, 0); }
esp_err_t audio_play_recording(void) { return audio_has_recording() ? audio_send(CMD_PLAY, 0, 0) : ESP_ERR_INVALID_STATE; }
esp_err_t audio_beep(int freq, int ms) { return audio_send(CMD_BEEP, freq, ms); }

esp_err_t audio_stream_start(audio_sink_t sink)
{
    if (!sink) return ESP_ERR_INVALID_ARG;
    s_sink = sink;
    taskENTER_CRITICAL(&s_mux);
    s_stream_on = true;
    bool running = s_stream_active;   /* still ending: it just goes on */
    taskEXIT_CRITICAL(&s_mux);
    if (running) return ESP_OK;
    esp_err_t e = audio_send(CMD_STREAM, 0, 0);
    if (e != ESP_OK) s_stream_on = false;
    return e;
}

void audio_stream_stop(void) { s_stream_on = false; }

esp_err_t audio_init(void)
{
    i2s_chan_handle_t tx = NULL, rx = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&cc, &tx, &rx), TAG, "i2s");
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_PIN_MCLK, .bclk = I2S_PIN_BCLK, .ws = I2S_PIN_WS,
            .dout = I2S_PIN_DOUT, .din = I2S_PIN_DIN,
        },
    };
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    i2s_channel_init_std_mode(tx, &std);
    i2s_channel_init_std_mode(rx, &std);

    audio_codec_i2s_cfg_t i2s_cfg = {.port = I2S_NUM_0, .rx_handle = rx, .tx_handle = tx};
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();

    audio_codec_i2c_cfg_t i2c_cfg = {.port = BOARD_I2C_PORT, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = i2c_bus_handle()};
    const audio_codec_ctrl_if_t *out_ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    es8311_codec_cfg_t es8311 = {
        .ctrl_if = out_ctrl, .gpio_if = gpio_if, .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = -1, .use_mclk = true, .hw_gain = {.pa_voltage = 5.0, .codec_dac_voltage = 3.3},
    };
    const audio_codec_if_t *out_if = es8311_codec_new(&es8311);

    i2c_cfg.addr = ES7210_CODEC_DEFAULT_ADDR;
    const audio_codec_ctrl_if_t *in_ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    es7210_codec_cfg_t es7210 = {.ctrl_if = in_ctrl, .mic_selected = ES7120_SEL_MIC1 | ES7120_SEL_MIC2};
    const audio_codec_if_t *in_if = es7210_codec_new(&es7210);

    if (!out_if || !in_if) {
        ESP_LOGE(TAG, "codec init failed (es8311 %p, es7210 %p)", out_if, in_if);
        return ESP_FAIL;
    }
    esp_codec_dev_cfg_t dc = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = out_if, .data_if = data_if};
    s_spk = esp_codec_dev_new(&dc);
    dc.dev_type = ESP_CODEC_DEV_TYPE_IN;
    dc.codec_if = in_if;
    s_mic = esp_codec_dev_new(&dc);

    s_q = xQueueCreate(2, sizeof(cmd_t));
    xTaskCreate(audio_task, "audio", 4096, NULL, 7, NULL);
    ESP_LOGI(TAG, "audio ready");
    return ESP_OK;
}
