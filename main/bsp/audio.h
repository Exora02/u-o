#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#define AUDIO_RATE 16000

typedef enum {
    AUDIO_IDLE,
    AUDIO_RECORDING,
    AUDIO_PLAYING,
} audio_state_t;

typedef struct {
    audio_state_t state;
    float level;          /* 0..1 live input / output level */
    uint32_t rec_samples; /* samples recorded so far */
    uint32_t play_pos;    /* playback position (samples) */
    bool heard_voice;     /* voice detected during the last recording */
    bool rec_done;        /* set once when a recording finishes */
} audio_status_t;

esp_err_t audio_init(void);
void audio_set_volume(int vol);        /* 0..100 */

/* Recording into RAM: stops on max length, on stop request, or after ~1.2 s of
   silence once speech has been heard. */
esp_err_t audio_record_start(uint32_t max_ms);
void audio_stop(void);
esp_err_t audio_play_recording(void);
esp_err_t audio_beep(int freq_hz, int ms);
bool audio_has_recording(void);
uint32_t audio_recording_len(void);   /* samples */
void audio_free_recording(void);
void audio_get_status(audio_status_t *st);
bool audio_take_rec_done(void);       /* true once after each finished recording */

/* Live microphone: sink() gets every 32 ms block (mono, 16 kHz, 512 samples) from the audio
   task until audio_stream_stop(). It may start while a short beep plays: it follows it. */
typedef void (*audio_sink_t)(const int16_t *pcm, int n);
esp_err_t audio_stream_start(audio_sink_t sink);
void audio_stream_stop(void);
