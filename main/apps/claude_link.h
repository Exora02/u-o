/*
 * Link with the PC bridge (tools/claude_bridge.py) over the USB serial port.
 *
 * PC -> device, lines handled by debug/remote.c ("cc " prefix stripped):
 *   cc hello VERSION              bridge started
 *   cc ping                       heartbeat (every 2 s)
 *   cc st STATE [DETAIL]          idle | think | search | code | wait | done | stop
 *   cc q P5 S5 P7 S7 SRC          % used and seconds to reset (-1 = unknown), SRC L/A/-
 *   cc n SESSIONS                 open Claude Code sessions
 *   cc mic 0|1                    push-to-talk held by the bridge
 *   cc msg TEXT                   short feedback (action results)
 *   cc sv KIND VALUE              subject of the current state, for the lines: f file, p pattern,
 *                                 q search query / site, c shell command, - none
 *   cc m EFFORT FAST SWAP NAME    model of the session in focus: EFFORT 0 unknown, 1 low .. 5 max,
 *                                 FAST 0|1 (/fast), SWAP 1 when that session switched model, NAME
 *                                 "Opus 5.5" ("-" unknown)
 *   cc a I STATE DETAIL           sub-agent in slot I (0..CL_MAX_AGENTS-1): an agent keeps its slot
 *   cc sw N ULTRA                 N sub-agents at work (their "cc a" lines come first), ULTRA 0|1,
 *                                 MASK = the slots in use (bit I = slot I; all of 0..N-1 when absent)
 *
 * device -> PC, lines starting with "@C ":
 *   @C hello | @C launch | @C mic down | @C mic up | @C stop | @C reset
 * and, while the microphone is on, the live sound of the board's microphone (the bridge plays
 * it into a virtual microphone on the PC, for Claude Code's voice dictation):
 *   @A BASE64                     512 samples (32 ms), 16 kHz mono, 16-bit little endian
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    CL_IDLE,
    CL_THINK,
    CL_SEARCH,
    CL_CODE,
    CL_WAIT,
    CL_DONE,
    CL_STOPPED,
} cl_state_t;

#define CL_MAX_AGENTS 6

typedef struct {
    cl_state_t state;
    char detail[48];
} cl_agent_t;

typedef struct {
    bool linked;            /* bridge heard in the last few seconds */
    cl_state_t state;
    uint32_t state_seq;     /* bumps whenever state or detail change */
    char detail[96];
    int sessions;
    int q5, q7;             /* % used, -1 = unknown */
    int64_t reset5_ms, reset7_ms;   /* claude_link_now_ms() of the resets, 0 = unknown */
    char qsrc;              /* 'L' status line, 'A' account, 0 none */
    uint32_t quota_seq;
    char msg[80];
    uint32_t msg_seq;
    bool mic;
    char subj_kind;         /* f p q c, 0 none */
    char subj[48];
    char model[24];         /* "" unknown */
    int effort;             /* 0 unknown, 1 low, 2 medium, 3 high, 4 xhigh, 5 max */
    bool fast;
    bool model_swap;        /* the last model change was a switch inside one session */
    uint32_t model_seq;
    int agents;             /* sub-agents at work */
    bool ultra;             /* "ultracode" asked in the session */
    uint32_t swarm_seq;
    uint8_t agent_mask;     /* slots in use (bit i = agent[i]) */
    cl_agent_t agent[CL_MAX_AGENTS];
} cl_info_t;

void claude_link_rx(const char *args);
void claude_link_get(cl_info_t *out);
void claude_link_send(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* one "@A" line of microphone sound (audio_sink_t, called from the audio task) */
void claude_link_send_pcm(const int16_t *pcm, int n);
int64_t claude_link_now_ms(void);

/* the Claude app tells the link when it is on screen (notifications otherwise) */
void claude_link_set_viewer(bool open);
