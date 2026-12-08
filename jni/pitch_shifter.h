/*
 * retune432 — real-time pitch shifter for Android AudioEffect
 *
 * WSOLA-style: fractional-rate ring-buffer read with cross-correlation
 * crossfade to handle drift. Designed for small shifts (< 1 semitone).
 *
 * Splice strategy: small frequent hops (~10ms) rather than one large
 * skip. For 432/440 at 48kHz, a splice every ~0.55s skips ~480 samples
 * with a 480-sample raised-cosine crossfade.
 */
#ifndef RETUNE432_PITCH_SHIFTER_H
#define RETUNE432_PITCH_SHIFTER_H

#include <stdint.h>

#define PS_RING_BITS     14
#define PS_RING_SIZE     (1 << PS_RING_BITS)   /* 16384 samples */
#define PS_RING_MASK     (PS_RING_SIZE - 1)

#define PS_MAX_CHANNELS  2
#define PS_XFADE_LEN     480     /* 10ms crossfade at 48kHz */
#define PS_SEARCH_WIN    64      /* cross-corr search range */
#define PS_SPLICE_HOP    480     /* skip this many samples per splice */
#define PS_GAP_NOMINAL   4096    /* steady-state read-write gap */
#define PS_GAP_TRIGGER   (PS_GAP_NOMINAL + PS_SPLICE_HOP)  /* 4576: splice */

typedef struct {
    float ring[PS_MAX_CHANNELS][PS_RING_SIZE];
    int   write_pos;
    double read_pos;
    double ratio;           /* 432/440 = 0.981818... */
    int   channels;
    int   sample_rate;
    int   enabled;
    int   warm;
    int   warmup_remaining;
    /* crossfade state */
    int   xfading;
    int   xfade_pos;
    double xfade_old_read;
    double xfade_new_read;
} pitch_shifter_t;

void ps_init(pitch_shifter_t *ps, int sample_rate, int channels, double ratio);
void ps_reset(pitch_shifter_t *ps);
void ps_set_ratio(pitch_shifter_t *ps, double ratio);
void ps_process_float(pitch_shifter_t *ps, const float *in, float *out, int frames);
void ps_process_s16(pitch_shifter_t *ps, const int16_t *in, int16_t *out, int frames);

#endif
