/*
 * retune432 test harness — drives the pitch shifter on a 440 Hz sine
 * and a click train, verifies pitch shift and splice transparency.
 *
 * Build: cc -O2 -I../jni -lm -o test_harness test_harness.c ../jni/pitch_shifter.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "pitch_shifter.h"

#define SR       48000
#define CHANNELS 2
#define BLOCK    960

#define REF_HZ   440.0
#define TARGET_A 432.0

static double cents_from_a(double a) { return 1200.0 * log2(a / REF_HZ); }
static double ratio_from_cents(double c) { return pow(2.0, c / 1200.0); }

static double goertzel_mag(const float *samples, int n, double freq) {
    double k = 0.5 + ((double)n * freq / (double)SR);
    double w = 2.0 * M_PI * k / (double)n;
    double coeff = 2.0 * cos(w);
    double s0 = 0, s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) {
        s0 = (double)samples[i] + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return sqrt(fabs(s1 * s1 + s2 * s2 - coeff * s1 * s2)) * 2.0 / (double)n;
}

static int test_pitch_shift(void) {
    printf("=== Test 1: pitch shift (30s sine) ===\n");
    int duration = 30;
    int total_frames = SR * duration;
    float *in  = calloc((size_t)total_frames * CHANNELS, sizeof(float));
    float *out = calloc((size_t)total_frames * CHANNELS, sizeof(float));
    if (!in || !out) { fprintf(stderr, "alloc\n"); return 1; }

    for (int i = 0; i < total_frames; i++) {
        float v = sinf(2.0f * (float)M_PI * (float)REF_HZ * (float)i / (float)SR);
        in[i * 2] = v;
        in[i * 2 + 1] = v;
    }

    pitch_shifter_t ps;
    double ratio = ratio_from_cents(cents_from_a(TARGET_A));
    ps_init(&ps, SR, CHANNELS, ratio);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    int offset = 0;
    while (offset < total_frames) {
        int chunk = BLOCK;
        if (offset + chunk > total_frames) chunk = total_frames - offset;
        ps_process_float(&ps, in + offset * CHANNELS, out + offset * CHANNELS, chunk);
        offset += chunk;
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("  processed %d s in %.3f s (%.1fx real-time)\n",
           duration, elapsed, (double)duration / elapsed);

    /* analyse the last 2 seconds */
    int ana_frames = SR * 2;
    int ana_start = total_frames - ana_frames;
    float *ana = calloc((size_t)ana_frames, sizeof(float));
    for (int i = 0; i < ana_frames; i++)
        ana[i] = out[(ana_start + i) * 2];
    for (int i = 0; i < ana_frames; i++) {
        double w = 0.5 * (1.0 - cos(2.0 * M_PI * (double)i / (double)(ana_frames - 1)));
        ana[i] *= (float)w;
    }

    double m432 = goertzel_mag(ana, ana_frames, 432.0);
    double m440 = goertzel_mag(ana, ana_frames, 440.0);
    double db432 = 20.0 * log10(m432 + 1e-30);
    double db440 = 20.0 * log10(m440 + 1e-30);
    double bleed = db440 - db432;

    printf("  432 Hz: %.2f dB   440 Hz: %.2f dB   bleed: %.1f dB\n", db432, db440, bleed);

    int pass = 1;
    if (m432 < 0.01) { printf("  FAIL: 432 Hz too low\n"); pass = 0; }
    if (bleed > -20.0) { printf("  FAIL: bleed too high\n"); pass = 0; }
    if (pass) printf("  PASS\n");

    free(in); free(out); free(ana);
    return pass ? 0 : 1;
}

static int test_click_train(void) {
    printf("\n=== Test 2: click train splice check (30s) ===\n");
    int duration = 30;
    int total_frames = SR * duration;
    float *in  = calloc((size_t)total_frames * CHANNELS, sizeof(float));
    float *out = calloc((size_t)total_frames * CHANNELS, sizeof(float));
    if (!in || !out) { fprintf(stderr, "alloc\n"); return 1; }

    /* click every 4800 samples (100ms), width 10 samples */
    int click_period = 4800;
    int click_width = 10;
    for (int i = 0; i < total_frames; i++) {
        float v = 0.0f;
        if ((i % click_period) < click_width)
            v = 0.9f * sinf((float)M_PI * (float)(i % click_period) / (float)click_width);
        in[i * 2] = v;
        in[i * 2 + 1] = v;
    }

    pitch_shifter_t ps;
    double ratio = ratio_from_cents(cents_from_a(TARGET_A));
    ps_init(&ps, SR, CHANNELS, ratio);

    int offset = 0;
    while (offset < total_frames) {
        int chunk = BLOCK;
        if (offset + chunk > total_frames) chunk = total_frames - offset;
        ps_process_float(&ps, in + offset * CHANNELS, out + offset * CHANNELS, chunk);
        offset += chunk;
    }

    /* find clicks in output (left channel) by peak detection */
    int skip_start = SR * 2; /* skip warmup */
    float threshold = 0.3f;
    int min_gap = 2000; /* minimum samples between detected clicks */
    int prev_click = -min_gap;
    int click_count = 0;
    double gap_sum = 0;
    double gap_min = 1e9;
    double gap_max = 0;
    int gap_count = 0;

    for (int i = skip_start; i < total_frames; i++) {
        float v = fabsf(out[i * 2]);
        if (v > threshold && (i - prev_click) > min_gap) {
            if (click_count > 0) {
                double gap = (double)(i - prev_click);
                gap_sum += gap;
                gap_count++;
                if (gap < gap_min) gap_min = gap;
                if (gap > gap_max) gap_max = gap;
            }
            prev_click = i;
            click_count++;
        }
    }

    double expected_gap = (double)click_period / ratio;
    double avg_gap = gap_count > 0 ? gap_sum / gap_count : 0;
    double jitter = gap_max - gap_min;

    printf("  clicks found: %d (expected ~%d)\n", click_count,
           (int)((total_frames - skip_start) / expected_gap));
    printf("  expected gap: %.1f samples (%.2f ms)\n", expected_gap, expected_gap / SR * 1000);
    printf("  average gap:  %.1f samples (%.2f ms)\n", avg_gap, avg_gap / SR * 1000);
    printf("  gap range:    %.0f - %.0f (jitter: %.0f samples = %.2f ms)\n",
           gap_min, gap_max, jitter, jitter / SR * 1000);

    int pass = 1;
    /* allow up to 2ms jitter (96 samples at 48kHz) */
    if (jitter > 96.0) {
        printf("  WARN: jitter > 2ms (may indicate audible splice artifact)\n");
    }
    /* allow 20% click count tolerance (some may be lost at splices) */
    int expected_clicks = (int)((total_frames - skip_start) / expected_gap);
    int lost = expected_clicks - click_count;
    printf("  lost clicks: %d (%.1f%%)\n", lost, 100.0 * lost / expected_clicks);
    if (lost > expected_clicks / 5) {
        printf("  FAIL: too many lost clicks\n");
        pass = 0;
    }
    if (pass) printf("  PASS\n");

    free(in); free(out);
    return pass ? 0 : 1;
}

static int test_process_time(void) {
    printf("\n=== Test 3: worst-case process() time ===\n");
    float in_buf[BLOCK * 2];
    float out_buf[BLOCK * 2];
    pitch_shifter_t ps;
    double ratio = ratio_from_cents(cents_from_a(TARGET_A));
    ps_init(&ps, SR, CHANNELS, ratio);

    /* warm up */
    memset(in_buf, 0, sizeof(in_buf));
    for (int i = 0; i < 100; i++)
        ps_process_float(&ps, in_buf, out_buf, BLOCK);

    /* measure 1000 blocks with a 440 Hz sine */
    double worst_us = 0;
    double total_us = 0;
    for (int iter = 0; iter < 1000; iter++) {
        for (int i = 0; i < BLOCK; i++) {
            float v = sinf(2.0f * (float)M_PI * 440.0f * (float)(iter * BLOCK + i) / (float)SR);
            in_buf[i * 2] = v;
            in_buf[i * 2 + 1] = v;
        }
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        ps_process_float(&ps, in_buf, out_buf, BLOCK);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double us = (double)(t1.tv_sec - t0.tv_sec) * 1e6
                   + (double)(t1.tv_nsec - t0.tv_nsec) / 1e3;
        if (us > worst_us) worst_us = us;
        total_us += us;
    }

    double buffer_period_us = (double)BLOCK / (double)SR * 1e6;
    printf("  buffer period: %.0f us (%d frames @ %d Hz)\n", buffer_period_us, BLOCK, SR);
    printf("  avg process:   %.1f us (%.1f%% of period)\n",
           total_us / 1000.0, total_us / 1000.0 / buffer_period_us * 100.0);
    printf("  worst process: %.1f us (%.1f%% of period)\n",
           worst_us, worst_us / buffer_period_us * 100.0);

    int pass = worst_us < buffer_period_us;
    if (!pass) printf("  FAIL: worst case exceeds buffer period\n");
    else printf("  PASS\n");
    return pass ? 0 : 1;
}

int main(void) {
    int r = 0;
    r |= test_pitch_shift();
    r |= test_click_train();
    r |= test_process_time();
    printf("\n%s\n", r ? "SOME TESTS FAILED" : "ALL TESTS PASSED");
    return r;
}
