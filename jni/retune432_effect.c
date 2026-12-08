/*
 * retune432 — Android AudioEffect HAL library
 *
 * System-wide 432 Hz pitch retune via the postprocess chain.
 * Control via system properties:
 *   persist.vendor.retune432.enabled  (1|0, default 1)
 *   persist.vendor.retune432.a_hz     (target A, default 432)
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "include/hardware/audio_effect.h"
#include "pitch_shifter.h"

#ifdef __ANDROID__
#include <android/log.h>
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO,  "retune432", __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, "retune432", __VA_ARGS__)
#else
#include <stdio.h>
#define ALOGI(...) do { fprintf(stderr, "I/retune432: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while(0)
#define ALOGE(...) do { fprintf(stderr, "E/retune432: "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while(0)
#endif

/* UUIDs for retune432 */
__attribute__((unused))
static const effect_uuid_t RETUNE432_TYPE_UUID = {
    0x04320001, 0x0432, 0x4320, 0x0432,
    {0x72, 0x65, 0x74, 0x75, 0x6e, 0x65}
};
static const effect_uuid_t RETUNE432_IMPL_UUID = {
    0x04320002, 0x0432, 0x4320, 0x0432,
    {0x72, 0x65, 0x74, 0x75, 0x6e, 0x65}
};

static const effect_descriptor_t retune432_descriptor = {
    .type        = {0x04320001, 0x0432, 0x4320, 0x0432,
                    {0x72, 0x65, 0x74, 0x75, 0x6e, 0x65}},
    .uuid        = {0x04320002, 0x0432, 0x4320, 0x0432,
                    {0x72, 0x65, 0x74, 0x75, 0x6e, 0x65}},
    .apiVersion  = EFFECT_CONTROL_API_VERSION,
    .flags       = EFFECT_FLAG_TYPE_INSERT | EFFECT_FLAG_INSERT_LAST,
    .cpuLoad     = 10,
    .memoryUsage = 1,
    .name        = "Retune 432",
    .implementor = "retune432"
};

static double cents_from_a(double a_hz) {
    return 1200.0 * log2(a_hz / 440.0);
}

static double ratio_from_cents(double cents) {
    return pow(2.0, cents / 1200.0);
}

#ifdef __ANDROID__
extern int __system_property_get(const char *, char *);
static int prop_get(const char *key, char *value, const char *def) {
    int len = __system_property_get(key, value);
    if (len <= 0 && def) {
        strcpy(value, def);
        len = (int)strlen(def);
    }
    return len;
}
#else
static int prop_get(const char *key, char *value, const char *def) {
    (void)key;
    if (def) { strcpy(value, def); return (int)strlen(def); }
    value[0] = '\0';
    return 0;
}
#endif

typedef struct retune432_context_s {
    const struct effect_interface_s *itfe;
    pitch_shifter_t ps;
    uint32_t sample_rate;
    uint32_t channels;
    uint8_t  format;
    uint8_t  access_mode;
    int state;
    int session_id;
    int io_id;
    uint32_t prop_check_counter;
} retune432_context_t;

#define STATE_IDLE       0
#define STATE_CONFIGURED 1
#define STATE_ACTIVE     2
#define PROP_CHECK_INTERVAL 4800

static void read_properties(retune432_context_t *ctx) {
    char val[92];
    prop_get("persist.vendor.retune432.enabled", val, "1");
    ctx->ps.enabled = atoi(val);

    prop_get("persist.vendor.retune432.a_hz", val, "432");
    double a_hz = atof(val);
    if (a_hz < 400.0 || a_hz > 480.0) a_hz = 432.0;
    ps_set_ratio(&ctx->ps, ratio_from_cents(cents_from_a(a_hz)));
}

static void configure_effect(retune432_context_t *ctx) {
    int ch = 2;
    if (ctx->channels == AUDIO_CHANNEL_OUT_MONO) ch = 1;

    double ratio = ctx->ps.ratio;
    if (ratio < 0.01 || ratio > 2.0)
        ratio = ratio_from_cents(cents_from_a(432.0));

    ps_init(&ctx->ps, (int)ctx->sample_rate, ch, ratio);
    read_properties(ctx);
    ALOGI("configured: sr=%u ch=%d fmt=%u acc=%u ratio=%.6f",
          ctx->sample_rate, ch, ctx->format, ctx->access_mode,
          ctx->ps.ratio);
}

/* vtable functions — signatures match effect_interface_s exactly */

static int32_t retune432_process(effect_handle_t self,
                                  audio_buffer_t *inBuffer,
                                  audio_buffer_t *outBuffer) {
    retune432_context_t *ctx = (retune432_context_t *)self;
    if (!ctx || !inBuffer || !outBuffer) return EFFECT_ERROR;
    if (ctx->state != STATE_ACTIVE) return EFFECT_ERROR;
    if (!inBuffer->raw || !outBuffer->raw) return EFFECT_ERROR;

    int frames = (int)inBuffer->frameCount;
    if (frames <= 0) return EFFECT_OK;

    ctx->prop_check_counter += (uint32_t)frames;
    if (ctx->prop_check_counter >= PROP_CHECK_INTERVAL) {
        ctx->prop_check_counter = 0;
        read_properties(ctx);
    }

    int ch = ctx->ps.channels;

    if (ctx->format == AUDIO_FORMAT_PCM_FLOAT) {
        if (ctx->access_mode == EFFECT_BUFFER_ACCESS_ACCUMULATE) {
            /* accumulate: shift into temp, add to output */
            float tmp[1920 * 2];
            int todo = frames;
            int pos = 0;
            while (todo > 0) {
                int chunk = todo > 1920 ? 1920 : todo;
                ps_process_float(&ctx->ps, inBuffer->f32 + pos * ch,
                                 tmp, chunk);
                for (int s = 0; s < chunk * ch; s++)
                    outBuffer->f32[pos * ch + s] += tmp[s];
                pos += chunk;
                todo -= chunk;
            }
        } else {
            ps_process_float(&ctx->ps, inBuffer->f32, outBuffer->f32, frames);
        }
    } else if (ctx->format == AUDIO_FORMAT_PCM_16_BIT) {
        if (ctx->access_mode == EFFECT_BUFFER_ACCESS_ACCUMULATE) {
            int16_t tmp[1920 * 2];
            int todo = frames;
            int pos = 0;
            while (todo > 0) {
                int chunk = todo > 1920 ? 1920 : todo;
                ps_process_s16(&ctx->ps, inBuffer->s16 + pos * ch,
                               tmp, chunk);
                for (int s = 0; s < chunk * ch; s++) {
                    int32_t sum = (int32_t)outBuffer->s16[pos * ch + s] + (int32_t)tmp[s];
                    if (sum > 32767) sum = 32767;
                    if (sum < -32768) sum = -32768;
                    outBuffer->s16[pos * ch + s] = (int16_t)sum;
                }
                pos += chunk;
                todo -= chunk;
            }
        } else {
            ps_process_s16(&ctx->ps, inBuffer->s16, outBuffer->s16, frames);
        }
    } else {
        /* unknown format: passthrough */
        if (inBuffer->raw != outBuffer->raw) {
            size_t bps = (ctx->format == AUDIO_FORMAT_PCM_32_BIT) ? 4 : 2;
            memcpy(outBuffer->raw, inBuffer->raw,
                   (size_t)frames * (size_t)ch * bps);
        }
    }
    return EFFECT_OK;
}

static int32_t retune432_command(effect_handle_t self,
                                  uint32_t cmdCode, uint32_t cmdSize,
                                  void *pCmdData, uint32_t *replySize,
                                  void *pReplyData) {
    retune432_context_t *ctx = (retune432_context_t *)self;
    if (!ctx) return EFFECT_ERROR;

    switch (cmdCode) {
    case EFFECT_CMD_INIT:
        if (!pReplyData || !replySize || *replySize < sizeof(int32_t))
            return EFFECT_ERROR_INVALID_PARAM;
        *(int32_t *)pReplyData = EFFECT_OK;
        ctx->state = STATE_IDLE;
        return EFFECT_OK;

    case EFFECT_CMD_SET_CONFIG: {
        if (!pCmdData || cmdSize < sizeof(effect_config_t))
            return EFFECT_ERROR_INVALID_PARAM;
        effect_config_t *cfg = (effect_config_t *)pCmdData;
        ctx->sample_rate = cfg->inputCfg.samplingRate;
        ctx->channels    = cfg->inputCfg.channels;
        ctx->format      = cfg->inputCfg.format;
        ctx->access_mode = cfg->outputCfg.accessMode;
        configure_effect(ctx);
        ctx->state = STATE_CONFIGURED;
        if (replySize && *replySize >= sizeof(int32_t))
            *(int32_t *)pReplyData = EFFECT_OK;
        return EFFECT_OK;
    }

    case EFFECT_CMD_GET_CONFIG: {
        if (!replySize || *replySize < sizeof(effect_config_t))
            return EFFECT_ERROR_INVALID_PARAM;
        effect_config_t *cfg = (effect_config_t *)pReplyData;
        memset(cfg, 0, sizeof(*cfg));
        cfg->inputCfg.samplingRate  = ctx->sample_rate;
        cfg->inputCfg.channels      = ctx->channels;
        cfg->inputCfg.format        = ctx->format;
        cfg->inputCfg.accessMode    = EFFECT_BUFFER_ACCESS_READ;
        cfg->inputCfg.mask          = EFFECT_CONFIG_ALL;
        cfg->outputCfg.samplingRate = ctx->sample_rate;
        cfg->outputCfg.channels     = ctx->channels;
        cfg->outputCfg.format       = ctx->format;
        cfg->outputCfg.accessMode   = ctx->access_mode;
        cfg->outputCfg.mask         = EFFECT_CONFIG_ALL;
        *replySize = sizeof(effect_config_t);
        return EFFECT_OK;
    }

    case EFFECT_CMD_RESET:
        ps_reset(&ctx->ps);
        return EFFECT_OK;

    case EFFECT_CMD_ENABLE:
        if (ctx->state < STATE_CONFIGURED) return EFFECT_ERROR;
        if (!pReplyData || !replySize || *replySize < sizeof(int32_t))
            return EFFECT_ERROR_INVALID_PARAM;
        ctx->state = STATE_ACTIVE;
        ALOGI("enabled (session %d)", ctx->session_id);
        *(int32_t *)pReplyData = EFFECT_OK;
        return EFFECT_OK;

    case EFFECT_CMD_DISABLE:
        if (!pReplyData || !replySize || *replySize < sizeof(int32_t))
            return EFFECT_ERROR_INVALID_PARAM;
        ctx->state = STATE_CONFIGURED;
        ALOGI("disabled (session %d)", ctx->session_id);
        *(int32_t *)pReplyData = EFFECT_OK;
        return EFFECT_OK;

    case EFFECT_CMD_SET_VOLUME:
    case EFFECT_CMD_SET_DEVICE:
    case EFFECT_CMD_SET_AUDIO_MODE:
    case EFFECT_CMD_SET_INPUT_DEVICE:
    case EFFECT_CMD_SET_AUDIO_SOURCE:
    case EFFECT_CMD_SET_PARAM:
    case EFFECT_CMD_GET_PARAM:
        return EFFECT_OK;

    case EFFECT_CMD_OFFLOAD:
        if (pReplyData && replySize && *replySize >= sizeof(int32_t))
            *(int32_t *)pReplyData = EFFECT_ERROR_NOT_IMPLEMENTED;
        return EFFECT_OK;

    default:
        return EFFECT_OK;
    }
}

static int32_t retune432_get_descriptor(effect_handle_t self,
                                         effect_descriptor_t *pDescriptor) {
    (void)self;
    if (!pDescriptor) return EFFECT_ERROR_INVALID_PARAM;
    *pDescriptor = retune432_descriptor;
    return EFFECT_OK;
}

static const struct effect_interface_s retune432_interface = {
    .process         = retune432_process,
    .command         = retune432_command,
    .get_descriptor  = retune432_get_descriptor,
    .process_reverse = NULL
};

/* Library entry points */

static int lib_create(const effect_uuid_t *uuid, int32_t sessionId,
                      int32_t ioId, effect_handle_t *pHandle) {
    if (!uuid || !pHandle) return EFFECT_ERROR_INVALID_PARAM;
    if (memcmp(uuid, &RETUNE432_IMPL_UUID, sizeof(effect_uuid_t)) != 0)
        return EFFECT_ERROR_INVALID_PARAM;

    retune432_context_t *ctx = (retune432_context_t *)calloc(1, sizeof(*ctx));
    if (!ctx) return EFFECT_ERROR_NO_MEMORY;

    ctx->itfe = &retune432_interface;
    ctx->session_id = sessionId;
    ctx->io_id = ioId;
    ctx->state = STATE_IDLE;
    ctx->sample_rate = 48000;
    ctx->channels = AUDIO_CHANNEL_OUT_STEREO;
    ctx->format = AUDIO_FORMAT_PCM_FLOAT;
    ctx->access_mode = EFFECT_BUFFER_ACCESS_WRITE;

    ps_init(&ctx->ps, 48000, 2, ratio_from_cents(cents_from_a(432.0)));
    read_properties(ctx);

    *pHandle = (effect_handle_t)ctx;
    ALOGI("create: session=%d io=%d", sessionId, ioId);
    return EFFECT_OK;
}

static int lib_release(effect_handle_t handle) {
    retune432_context_t *ctx = (retune432_context_t *)handle;
    if (!ctx) return EFFECT_ERROR_INVALID_PARAM;
    ALOGI("release: session=%d", ctx->session_id);
    free(ctx);
    return EFFECT_OK;
}

static int lib_get_descriptor(const effect_uuid_t *uuid,
                               effect_descriptor_t *pDescriptor) {
    if (!uuid || !pDescriptor) return EFFECT_ERROR_INVALID_PARAM;
    if (memcmp(uuid, &RETUNE432_IMPL_UUID, sizeof(effect_uuid_t)) != 0)
        return EFFECT_ERROR_INVALID_PARAM;
    *pDescriptor = retune432_descriptor;
    return EFFECT_OK;
}

__attribute__((visibility("default")))
audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM = {
    .tag            = AUDIO_EFFECT_LIBRARY_TAG,
    .version        = EFFECT_LIBRARY_API_VERSION,
    .name           = "Retune 432",
    .implementor    = "retune432",
    .create_effect  = lib_create,
    .release_effect = lib_release,
    .get_descriptor = lib_get_descriptor
};
