#ifndef RTA_AB_COMPARE_H
#define RTA_AB_COMPARE_H

#include "rta_sample_io.h"
#include "rta_sndfile_io.h"
#include <stdbool.h>
#include <stddef.h>

/* Sample I/O function declarations */
bool rta_source_open(RtaSampleSource *out_src, const char *path,
                     int target_sr, int target_channels);
bool rta_source_close(RtaSampleSource *src);
size_t rta_source_read_f32(RtaSampleSource *src, float *buf, size_t nframes);
bool rta_sink_open(RtaSampleSink *out_sink, const char *path,
                   int sample_rate, int channels, int sf_format);
bool rta_sink_close(RtaSampleSink *sink);
bool rta_sink_write_f32(RtaSampleSink *sink, const float *buf, size_t nframes);
bool rta_source_open_ex(RtaSampleSource *out_src, const char *path,
                       int target_sr, int target_channels,
                       RtaSrcQuality quality);
bool rta_sink_open_spec(RtaSampleSink *out_sink, const char *path,
                        const RtaSinkSpec *spec);

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RtaAbVariantSpec {
    int preset;
    bool has_flight;
    float flight;
    bool has_air_width;
    float air_width;
    bool has_sub_body;
    float sub_body;
    bool has_kick_sub;
    float kick_sub;
    bool has_kick_body;
    float kick_body;
    bool has_body_air;
    float body_air;
    bool has_kick_air;
    float kick_air;
    bool has_ny_dry;
    float ny_dry;
    bool has_ny_wet;
    float ny_wet;
    bool has_ambience_mids;
    float ambience_mids;

    bool has_rate;
    int rate;
    bool has_src_quality;
    RtaSrcQuality src_quality;
    bool has_bit_depth;
    int bit_depth;
    bool is_float;
} RtaAbVariantSpec;

typedef struct RtaAbJob {
    const char *in_path;
    const char *out_path;
    const char *out_a_path;
    const char *out_b_path;
    bool enabled;

    int default_rate;
    RtaSrcQuality default_src_quality;
    int default_bit_depth;
    bool default_is_float;
    bool apply_dither;

    RtaAbVariantSpec spec_a;
    RtaAbVariantSpec spec_b;
} RtaAbJob;

typedef bool (*RtaAbRenderPassFn)(const RtaAbJob *job,
                                const RtaAbVariantSpec *spec,
                                int resolved_rate,
                                RtaSrcQuality resolved_quality,
                                int resolved_bit_depth,
                                bool resolved_is_float,
                                const char *out_path,
                                void *user_data);

void rta_ab_job_init(RtaAbJob *job);

/* Derives <stem>_a.wav and <stem>_b.wav when explicit --out-a / --out-b are omitted. */
bool rta_ab_resolve_paths(RtaAbJob *job, char *buf_a, size_t cap_a,
                          char *buf_b, size_t cap_b);

int rta_ab_effective_rate(const RtaAbJob *job, const RtaAbVariantSpec *spec);
RtaSrcQuality rta_ab_effective_quality(const RtaAbJob *job, const RtaAbVariantSpec *spec);
int rta_ab_effective_bit_depth(const RtaAbJob *job, const RtaAbVariantSpec *spec);
bool rta_ab_effective_is_float(const RtaAbJob *job, const RtaAbVariantSpec *spec);

/* Runs A then B (or single pass when job->enabled is false). */
bool rta_ab_run(const RtaAbJob *job, RtaAbRenderPassFn pass_fn, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* RTA_AB_COMPARE_H */
