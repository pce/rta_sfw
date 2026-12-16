#ifndef RTA_SAMPLE_TYPES_H
#define RTA_SAMPLE_TYPES_H

#include <stdbool.h>

/* Sample source quality for resampling */
typedef enum RtaSrcQuality {
    RTA_SRC_QUALITY_FAST = 0,     /* SRC_SINC_FASTEST */
    RTA_SRC_QUALITY_MEDIUM = 1,   /* SRC_SINC_MEDIUM_QUALITY (default) */
    RTA_SRC_QUALITY_BEST = 2,     /* SRC_SINC_BEST_QUALITY */
    RTA_SRC_QUALITY_RETRO_ZOH = 3 /* SRC_ZERO_ORDER_HOLD (gritty/vintage step) */
} RtaSrcQuality;

/* Sample sink specification */
typedef struct RtaSinkSpec {
    int sample_rate;       /* e.g. 32000, 44100, 48000 */
    int channels;          /* e.g. 2 */
    int bit_depth;         /* 12 (quantized into 16-bit container), 16, 24, or 32 (float if is_float) */
    bool is_float;         /* true -> 32-bit IEEE float WAV/AIFF */
    bool apply_dither;     /* TPDF dither before 12-bit / 16-bit / 24-bit quantization */
    int sf_container;      /* 0 -> SF_FORMAT_WAV, or e.g. SF_FORMAT_AIFF */
} RtaSinkSpec;

#endif /* RTA_SAMPLE_TYPES_H */
