/*
 * On-device test — dlopens libretune432.so and drives the effect HAL
 * through INIT → SET_CONFIG → ENABLE → process → verify.
 *
 * Uses the REAL AOSP struct layouts.
 * Push to /data/local/tmp/ alongside the .so, then run as root.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dlfcn.h>
#include <stdint.h>
#include <time.h>

/* Match the vendored AOSP structs exactly */
typedef struct { uint32_t timeLow; uint16_t timeMid; uint16_t timeHiAndVersion;
                 uint16_t clockSeq; uint8_t node[6]; } effect_uuid_t;
typedef struct { effect_uuid_t type; effect_uuid_t uuid; uint32_t apiVersion;
                 uint32_t flags; uint16_t cpuLoad; uint16_t memoryUsage;
                 char name[64]; char implementor[64]; } effect_descriptor_t;

typedef struct {
    size_t  frameCount;
    union { void *raw; int32_t *s32; int16_t *s16; uint8_t *u8; float *f32; };
} audio_buffer_t;

typedef struct {
    int32_t (*getBuffer)(void*, audio_buffer_t*);
    void    (*releaseBuffer)(void*, audio_buffer_t*);
    void    *cookie;
} buffer_provider_t;

typedef struct {
    audio_buffer_t    buffer;
    uint32_t          samplingRate;
    uint32_t          channels;
    buffer_provider_t bufferProvider;
    uint8_t           format;
    uint8_t           accessMode;
    uint16_t          mask;
} buffer_config_t;

typedef struct {
    buffer_config_t inputCfg;
    buffer_config_t outputCfg;
} effect_config_t;

typedef struct effect_interface_s **effect_handle_t;
struct effect_interface_s {
    int32_t (*process)(effect_handle_t, audio_buffer_t*, audio_buffer_t*);
    int32_t (*command)(effect_handle_t, uint32_t, uint32_t, void*, uint32_t*, void*);
    int32_t (*get_descriptor)(effect_handle_t, effect_descriptor_t*);
    int32_t (*process_reverse)(effect_handle_t, audio_buffer_t*, audio_buffer_t*);
};

typedef struct {
    uint32_t tag; uint32_t version; const char *name; const char *implementor;
    int (*create_effect)(const effect_uuid_t*, int32_t, int32_t, effect_handle_t*);
    int (*release_effect)(effect_handle_t);
    int (*get_descriptor)(const effect_uuid_t*, effect_descriptor_t*);
} audio_effect_library_t;

#define SR 48000
#define FRAMES 960
#define ITERATIONS 1500  /* 30 seconds */
#define EFFECT_CONFIG_ALL 0x001F

static double goertzel_mag(const float *s, int n, double freq) {
    double k = 0.5 + ((double)n * freq / (double)SR);
    double w = 2.0 * M_PI * k / (double)n;
    double coeff = 2.0 * cos(w);
    double s0 = 0, s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) {
        s0 = (double)s[i] + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return sqrt(fabs(s1*s1 + s2*s2 - coeff*s1*s2)) * 2.0 / (double)n;
}

int main(int argc, char **argv) {
    const char *so_path = argc > 1 ? argv[1] : "/data/local/tmp/libretune432.so";
    printf("struct sizes: effect_config_t=%zu buffer_config_t=%zu audio_buffer_t=%zu\n",
           sizeof(effect_config_t), sizeof(buffer_config_t), sizeof(audio_buffer_t));

    void *lib = dlopen(so_path, RTLD_NOW);
    if (!lib) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }

    audio_effect_library_t *ael = dlsym(lib, "AELI");
    if (!ael) { fprintf(stderr, "no AELI\n"); return 1; }
    printf("lib: %s by %s\n", ael->name, ael->implementor);

    effect_uuid_t uuid = {0x04320002, 0x0432, 0x4320, 0x0432,
                          {0x72,0x65,0x74,0x75,0x6e,0x65}};
    effect_handle_t handle = NULL;
    int rc = ael->create_effect(&uuid, 0, 0, &handle);
    if (rc || !handle) { fprintf(stderr, "create: %d\n", rc); return 1; }

    struct effect_interface_s *itf = *handle;
    int32_t reply = 0; uint32_t rsize = sizeof(reply);

    /* INIT */
    itf->command(handle, 0, 0, NULL, &rsize, &reply);
    printf("init: %d\n", reply);

    /* SET_CONFIG with REAL AOSP struct layout */
    effect_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.inputCfg.samplingRate  = SR;
    cfg.inputCfg.channels      = 0x03;  /* stereo */
    cfg.inputCfg.format        = 0x05;  /* PCM_FLOAT */
    cfg.inputCfg.accessMode    = 1;     /* READ */
    cfg.inputCfg.mask          = EFFECT_CONFIG_ALL;
    cfg.outputCfg.samplingRate = SR;
    cfg.outputCfg.channels     = 0x03;
    cfg.outputCfg.format       = 0x05;
    cfg.outputCfg.accessMode   = 0;     /* WRITE */
    cfg.outputCfg.mask         = EFFECT_CONFIG_ALL;

    rsize = sizeof(reply);
    itf->command(handle, 1, sizeof(cfg), &cfg, &rsize, &reply);
    printf("set_config: %d\n", reply);

    /* ENABLE */
    rsize = sizeof(reply);
    itf->command(handle, 3, 0, NULL, &rsize, &reply);
    printf("enable: %d\n", reply);

    /* generate 440 Hz stereo and process */
    int total = FRAMES * ITERATIONS;
    float *in_buf  = calloc((size_t)FRAMES * 2, sizeof(float));
    float *out_buf = calloc((size_t)FRAMES * 2, sizeof(float));
    float *collect_l = calloc((size_t)total, sizeof(float));

    audio_buffer_t ab_in  = { .frameCount = FRAMES, .f32 = in_buf };
    audio_buffer_t ab_out = { .frameCount = FRAMES, .f32 = out_buf };

    struct timespec t0, t1;
    double worst_us = 0;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    for (int iter = 0; iter < ITERATIONS; iter++) {
        for (int i = 0; i < FRAMES; i++) {
            int idx = iter * FRAMES + i;
            float v = sinf(2.0f * (float)M_PI * 440.0f * (float)idx / (float)SR);
            in_buf[i * 2] = v;
            in_buf[i * 2 + 1] = v;
        }
        struct timespec pt0, pt1;
        clock_gettime(CLOCK_MONOTONIC, &pt0);
        itf->process(handle, &ab_in, &ab_out);
        clock_gettime(CLOCK_MONOTONIC, &pt1);
        double us = (double)(pt1.tv_sec - pt0.tv_sec) * 1e6
                   + (double)(pt1.tv_nsec - pt0.tv_nsec) / 1e3;
        if (us > worst_us) worst_us = us;
        for (int i = 0; i < FRAMES; i++)
            collect_l[iter * FRAMES + i] = out_buf[i * 2];
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed = (double)(t1.tv_sec - t0.tv_sec)
                   + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
    double duration = (double)total / (double)SR;
    printf("\nprocessed %.1f s in %.3f s (%.1fx RT)\n", duration, elapsed, duration / elapsed);
    printf("worst process(): %.1f us (buffer=%.0f us)\n",
           worst_us, (double)FRAMES / (double)SR * 1e6);

    /* analyse last 2 seconds */
    int ana_n = SR * 2;
    int ana_start = total - ana_n;
    float *ana = collect_l + ana_start;
    for (int i = 0; i < ana_n; i++) {
        double w = 0.5 * (1.0 - cos(2.0 * M_PI * (double)i / (double)(ana_n - 1)));
        ana[i] *= (float)w;
    }

    double m432 = goertzel_mag(ana, ana_n, 432.0);
    double m440 = goertzel_mag(ana, ana_n, 440.0);
    double db432 = 20.0 * log10(m432 + 1e-30);
    double db440 = 20.0 * log10(m440 + 1e-30);

    printf("\n432 Hz: %.2f dB\n440 Hz: %.2f dB\ndry bleed: %.1f dB\n",
           db432, db440, db440 - db432);
    printf("%s\n", (db440 - db432 < -20.0) ? "PASS" : "FAIL");

    ael->release_effect(handle);
    dlclose(lib);
    free(in_buf); free(out_buf); free(collect_l);
    return 0;
}
