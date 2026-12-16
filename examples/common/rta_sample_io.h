#ifndef RTA_SAMPLE_IO_H
#define RTA_SAMPLE_IO_H

#include "rta_sample_types.h"
#include <stdbool.h>
#include <stddef.h>

/* Sample source: represents an audio input stream */
typedef struct RtaSampleSource {
    bool is_open;
    int sample_rate;
    int channels;
    int bit_depth;
    bool is_float;
    RtaSrcQuality src_quality;
    void *user_data;
    void *private_data;
} RtaSampleSource;

/* Sample sink: represents an audio output stream */
typedef struct RtaSampleSink {
    bool is_open;
    int sample_rate;
    int channels;
    int bit_depth;
    bool is_float;
    int sf_container;
    void *user_data;
    void *private_data;
} RtaSampleSink;

/* Opens a sample source from a file path */
bool rta_source_open(RtaSampleSource *out_src, const char *path,
                     int target_sr, int target_channels);

/* Opens a sample source from a file path with resampling quality */
bool rta_source_open_ex(RtaSampleSource *out_src, const char *path,
                       int target_sr, int target_channels,
                       RtaSrcQuality quality);

/* Closes a sample source */
bool rta_source_close(RtaSampleSource *src);

/* Reads up to `nframes` interleaved samples from source into buffer */
size_t rta_source_read_f32(RtaSampleSource *src, float *buf, size_t nframes);

/* Opens a sample sink to a file path */
bool rta_sink_open(RtaSampleSink *out_sink, const char *path,
                   int sample_rate, int channels, int sf_format);

/* Opens a sample sink to a file path with custom spec */
bool rta_sink_open_spec(RtaSampleSink *out_sink, const char *path,
                       const RtaSinkSpec *spec);

/* Closes a sample sink */
bool rta_sink_close(RtaSampleSink *sink);

/* Writes up to `nframes` interleaved samples from buffer to sink */
bool rta_sink_write_f32(RtaSampleSink *sink, const float *buf, size_t nframes);

#endif /* RTA_SAMPLE_IO_H */
