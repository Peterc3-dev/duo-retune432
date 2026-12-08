/*
 * Vendored from AOSP android-12.1.0_r1
 * hardware/libhardware/include/hardware/audio_effect.h
 * + system/media/audio/include/system/audio_effect.h
 *
 * Trimmed to the subset retune432 needs. Layout-critical — these structs
 * must match what the 32-bit audio HAL service passes at runtime.
 */
#ifndef RETUNE432_AUDIO_EFFECT_H
#define RETUNE432_AUDIO_EFFECT_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

__BEGIN_DECLS

/* ---- version macros ---- */
#define EFFECT_MAKE_API_VERSION(M, m) (((M) << 16) | ((m) & 0xFFFF))
#define EFFECT_CONTROL_API_VERSION EFFECT_MAKE_API_VERSION(2, 0)
#define EFFECT_LIBRARY_API_VERSION EFFECT_MAKE_API_VERSION(3, 0)

/* ---- UUID ---- */
typedef struct effect_uuid_s {
    uint32_t timeLow;
    uint16_t timeMid;
    uint16_t timeHiAndVersion;
    uint16_t clockSeq;
    uint8_t  node[6];
} effect_uuid_t;

/* ---- audio_buffer_t ---- */
typedef struct audio_buffer_s {
    size_t  frameCount;
    union {
        void     *raw;
        int32_t  *s32;
        int16_t  *s16;
        uint8_t  *u8;
        float    *f32;
    };
} audio_buffer_t;

/* ---- buffer_provider_t ---- */
typedef struct buffer_provider_s {
    int32_t (*getBuffer)(void *cookie, audio_buffer_t *buffer);
    void    (*releaseBuffer)(void *cookie, audio_buffer_t *buffer);
    void    *cookie;
} buffer_provider_t;

/* ---- buffer_config_t ---- */
typedef struct buffer_config_s {
    audio_buffer_t    buffer;
    uint32_t          samplingRate;
    uint32_t          channels;
    buffer_provider_t bufferProvider;
    uint8_t           format;
    uint8_t           accessMode;
    uint16_t          mask;
} buffer_config_t;

/* ---- effect_config_t (passed with SET_CONFIG / GET_CONFIG) ---- */
typedef struct effect_config_s {
    buffer_config_t inputCfg;
    buffer_config_t outputCfg;
} effect_config_t;

/* ---- effect_descriptor_t ---- */
typedef struct effect_descriptor_s {
    effect_uuid_t type;
    effect_uuid_t uuid;
    uint32_t      apiVersion;
    uint32_t      flags;
    uint16_t      cpuLoad;
    uint16_t      memoryUsage;
    char          name[64];
    char          implementor[64];
} effect_descriptor_t;

/* ---- effect_param_t ---- */
typedef struct effect_param_s {
    int32_t  status;
    uint32_t psize;
    uint32_t vsize;
    char     data[];
} effect_param_t;

/* ---- effect_interface_s / effect_handle_t ---- */
typedef struct effect_interface_s **effect_handle_t;

struct effect_interface_s {
    int32_t (*process)(effect_handle_t self,
                       audio_buffer_t *inBuffer,
                       audio_buffer_t *outBuffer);
    int32_t (*command)(effect_handle_t self,
                       uint32_t cmdCode, uint32_t cmdSize,
                       void *pCmdData, uint32_t *replySize, void *pReplyData);
    int32_t (*get_descriptor)(effect_handle_t self,
                              effect_descriptor_t *pDescriptor);
    int32_t (*process_reverse)(effect_handle_t self,
                               audio_buffer_t *inBuffer,
                               audio_buffer_t *outBuffer);
};

typedef struct effect_interface_s effect_interface_t;

/* ---- Audio formats (uint8_t values in buffer_config_t.format) ---- */
#define AUDIO_FORMAT_PCM_16_BIT          0x01
#define AUDIO_FORMAT_PCM_8_BIT           0x02
#define AUDIO_FORMAT_PCM_32_BIT          0x03
#define AUDIO_FORMAT_PCM_8_24_BIT        0x04
#define AUDIO_FORMAT_PCM_FLOAT           0x05
#define AUDIO_FORMAT_PCM_24_BIT_PACKED   0x06

/* ---- Channels ---- */
#define AUDIO_CHANNEL_OUT_MONO    0x01
#define AUDIO_CHANNEL_OUT_STEREO  0x03

/* ---- Effect flags ----
 * Bits 0-2: type
 * Bits 3-5: insert preference
 * Bits 6-7: volume management
 * Bit 8: device indication
 * Bits 9-10: input mode
 * Bits 11-13: output mode
 * Bit 14: audio mode indication
 * Bit 15: audio source indication
 * Bit 16: offload indication
 * Bit 17: no process
 */
#define EFFECT_FLAG_TYPE_SHIFT     0
#define EFFECT_FLAG_TYPE_MASK      0x00000007
#define EFFECT_FLAG_TYPE_INSERT    (0 << EFFECT_FLAG_TYPE_SHIFT)

#define EFFECT_FLAG_INSERT_SHIFT   3
#define EFFECT_FLAG_INSERT_MASK    0x00000038
#define EFFECT_FLAG_INSERT_ANY     (0 << EFFECT_FLAG_INSERT_SHIFT)
#define EFFECT_FLAG_INSERT_FIRST   (1 << EFFECT_FLAG_INSERT_SHIFT)
#define EFFECT_FLAG_INSERT_LAST    (2 << EFFECT_FLAG_INSERT_SHIFT)

#define EFFECT_FLAG_VOLUME_SHIFT   6
#define EFFECT_FLAG_VOLUME_NONE    (0 << EFFECT_FLAG_VOLUME_SHIFT)

#define EFFECT_FLAG_NO_PROCESS_SHIFT 17
#define EFFECT_FLAG_NO_PROCESS     (1 << EFFECT_FLAG_NO_PROCESS_SHIFT)

/* ---- Effect commands ---- */
#define EFFECT_CMD_INIT                    0
#define EFFECT_CMD_SET_CONFIG              1
#define EFFECT_CMD_RESET                   2
#define EFFECT_CMD_ENABLE                  3
#define EFFECT_CMD_DISABLE                 4
#define EFFECT_CMD_SET_PARAM               5
#define EFFECT_CMD_SET_PARAM_DEFERRED      6
#define EFFECT_CMD_SET_PARAM_COMMIT        7
#define EFFECT_CMD_GET_PARAM               8
#define EFFECT_CMD_SET_DEVICE              9
#define EFFECT_CMD_SET_VOLUME              10
#define EFFECT_CMD_SET_AUDIO_MODE          11
#define EFFECT_CMD_SET_CONFIG_REVERSE      12
#define EFFECT_CMD_SET_INPUT_DEVICE        13
#define EFFECT_CMD_GET_CONFIG              14
#define EFFECT_CMD_GET_CONFIG_REVERSE      15
#define EFFECT_CMD_GET_FEATURE_SUPPORTED_CONFIGS 16
#define EFFECT_CMD_GET_FEATURE_CONFIG      17
#define EFFECT_CMD_SET_FEATURE_CONFIG      18
#define EFFECT_CMD_SET_AUDIO_SOURCE        19
#define EFFECT_CMD_OFFLOAD                 20

/* ---- Access modes ---- */
#define EFFECT_BUFFER_ACCESS_WRITE       0
#define EFFECT_BUFFER_ACCESS_READ        1
#define EFFECT_BUFFER_ACCESS_ACCUMULATE  2

/* ---- Config masks ---- */
#define EFFECT_CONFIG_BUFFER     0x0001
#define EFFECT_CONFIG_SMP_RATE   0x0002
#define EFFECT_CONFIG_CHANNELS   0x0004
#define EFFECT_CONFIG_FORMAT     0x0008
#define EFFECT_CONFIG_ACC_MODE   0x0010
#define EFFECT_CONFIG_PROVIDER   0x0020
#define EFFECT_CONFIG_ALL (EFFECT_CONFIG_BUFFER | EFFECT_CONFIG_SMP_RATE | \
                           EFFECT_CONFIG_CHANNELS | EFFECT_CONFIG_FORMAT | \
                           EFFECT_CONFIG_ACC_MODE)

/* ---- Library entry point ---- */
#define AUDIO_EFFECT_LIBRARY_TAG          ((('A') << 24) | (('E') << 16) | (('L') << 8) | ('T'))
#define AUDIO_EFFECT_LIBRARY_INFO_SYM     AELI
#define AUDIO_EFFECT_LIBRARY_INFO_SYM_AS_STR "AELI"

typedef struct audio_effect_library_s {
    uint32_t    tag;
    uint32_t    version;
    const char *name;
    const char *implementor;
    int32_t (*create_effect)(const effect_uuid_t *uuid, int32_t sessionId,
                             int32_t ioId, effect_handle_t *pHandle);
    int32_t (*release_effect)(effect_handle_t handle);
    int32_t (*get_descriptor)(const effect_uuid_t *uuid, effect_descriptor_t *pDescriptor);
} audio_effect_library_t;

/* ---- Return codes ---- */
#define EFFECT_OK                    0
#define EFFECT_ERROR                -1
#define EFFECT_ERROR_INVALID_PARAM  -2
#define EFFECT_ERROR_NO_MEMORY      -3
#define EFFECT_ERROR_NOT_IMPLEMENTED -4
#define EFFECT_ERROR_NULL_MEMBER    -5
#define EFFECT_ERROR_DEAD_OBJECT    -6

__END_DECLS

#endif /* RETUNE432_AUDIO_EFFECT_H */
