#ifndef RTA_SNDFILE_IO_H
#define RTA_SNDFILE_IO_H

#include "rta_sample_io.h"
#include "rta_sample_types.h"
#include <stdbool.h>

/* Opens a sound file via libsndfile with selectable sample-rate converter quality. */
bool rta_sndfile_source_open_ex(RtaSampleSource *out_src, const char *path,
                                int target_sr, int target_channels,
                                RtaSrcQuality quality);

/* Convenience wrapper defaulting to RTA_SRC_QUALITY_MEDIUM. */
bool rta_sndfile_source_open(RtaSampleSource *out_src, const char *path,
                             int target_sr, int target_channels);

/* Opens a sink supporting vintage sampler specs (e.g. 32kHz / 12-bit), CD (44.1k / 16-bit), or float. */
bool rta_sndfile_sink_open_spec(RtaSampleSink *out_sink, const char *path,
                                const RtaSinkSpec *spec);

/* Backwards-compatible wrapper for libsndfile format flags. */
bool rta_sndfile_sink_open(RtaSampleSink *out_sink, const char *path,
                           int sample_rate, int channels, int sf_format);

#endif /* RTA_SNDFILE_IO_H */
