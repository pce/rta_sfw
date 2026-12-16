#include "rta_sndfile_io.h"
#include <math.h>
#include <samplerate.h>
#include <sndfile.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RTA_SF_CHUNK_FRAMES 1024

typedef struct SndfileSourceState {
    SNDFILE *snd;
    SF_INFO info;
    SRC_STATE *src_state;
    double src_ratio;
    int target_sr;
    int target_channels;

    float *in_conv_buf;
    size_t in_cap_frames;
    size_t in_offset_frames;
    size_t in_avail_frames;

    bool file_eof;
    bool drained;
} SndfileSourceState;

typedef struct SndfileSinkState {
    SNDFILE *snd;
    SF_INFO info;
    int bit_depth;
    bool is_float;
    bool apply_dither;
    uint32_t rng;
} SndfileSinkState;

static int map_src_converter_type(RtaSrcQuality quality) {
    switch (quality) {
        case RTA_SRC_QUALITY_FAST:      return SRC_SINC_FASTEST;
        case RTA_SRC_QUALITY_BEST:      return SRC_SINC_BEST_QUALITY;
        case RTA_SRC_QUALITY_RETRO_ZOH: return SRC_ZERO_ORDER_HOLD;
        case RTA_SRC_QUALITY_MEDIUM:
        default:                        return SRC_SINC_MEDIUM_QUALITY;
    }
}

static void map_channels_frame(const float *in, int in_ch,
                               float *out, int out_ch) {
    if (in_ch == out_ch) {
        memcpy(out, in, (size_t)out_ch * sizeof(float));
        return;
    }
    if (in_ch == 1 && out_ch == 2) {
        out[0] = in[0];
        out[1] = in[0];
        return;
    }
    if (in_ch >= 2 && out_ch == 2) {
        out[0] = in[0];
        out[1] = in[1];
        return;
    }
    if (in_ch >= 2 && out_ch == 1) {
        out[0] = 0.5f * (in[0] + in[1]);
        return;
    }
    for (int c = 0; c < out_ch; ++c) {
        out[c] = (c < in_ch) ? in[c] : 0.0f;
    }
}

static bool refill_converted_input(SndfileSourceState *st) {
    if (st->file_eof) return false;

    float raw_tmp[RTA_SF_CHUNK_FRAMES * 8];
    size_t max_raw_frames = (sizeof(raw_tmp) / sizeof(raw_tmp[0])) / (size_t)st->info.channels;
    if (max_raw_frames > st->in_cap_frames) {
        max_raw_frames = st->in_cap_frames;
    }
    if (max_raw_frames == 0) {
        st->file_eof = true;
        return false;
    }

    sf_count_t got = sf_readf_float(st->snd, raw_tmp, (sf_count_t)max_raw_frames);
    if (got <= 0) {
        st->file_eof = true;
        st->in_offset_frames = 0;
        st->in_avail_frames = 0;
        return false;
    }

    size_t n = (size_t)got;
    for (size_t i = 0; i < n; ++i) {
        map_channels_frame(&raw_tmp[i * (size_t)st->info.channels], st->info.channels,
                           &st->in_conv_buf[i * (size_t)st->target_channels], st->target_channels);
    }

    st->in_offset_frames = 0;
    st->in_avail_frames = n;
    return true;
}

static size_t sf_src_read_f32(void *raw_state, float *dst, size_t max_frames) {
    SndfileSourceState *st = (SndfileSourceState *)raw_state;
    if (!st || !st->snd || !dst || max_frames == 0 || st->drained) return 0;

    if (!st->src_state) {
        size_t out_frames = 0;
        while (out_frames < max_frames) {
            if (st->in_offset_frames >= st->in_avail_frames) {
                if (!refill_converted_input(st)) break;
            }
            size_t rem = st->in_avail_frames - st->in_offset_frames;
            size_t take = (max_frames - out_frames < rem) ? (max_frames - out_frames) : rem;
            memcpy(&dst[out_frames * (size_t)st->target_channels],
                   &st->in_conv_buf[st->in_offset_frames * (size_t)st->target_channels],
                   take * (size_t)st->target_channels * sizeof(float));
            st->in_offset_frames += take;
            out_frames += take;
        }
        if (st->file_eof && st->in_offset_frames >= st->in_avail_frames) {
            st->drained = true;
        }
        return out_frames;
    }

    size_t total_out_frames = 0;

    while (total_out_frames < max_frames) {
        if (st->in_offset_frames >= st->in_avail_frames && !st->file_eof) {
            refill_converted_input(st);
        }

        size_t avail_in = (st->in_avail_frames > st->in_offset_frames)
            ? (st->in_avail_frames - st->in_offset_frames)
            : 0;

        SRC_DATA data;
        memset(&data, 0, sizeof(data));
        data.data_in = (avail_in > 0)
            ? &st->in_conv_buf[st->in_offset_frames * (size_t)st->target_channels]
            : NULL;
        data.input_frames = (long)avail_in;
        data.data_out = &dst[total_out_frames * (size_t)st->target_channels];
        data.output_frames = (long)(max_frames - total_out_frames);
        data.src_ratio = st->src_ratio;
        data.end_of_input = st->file_eof ? 1 : 0;

        int err = src_process(st->src_state, &data);
        if (err != 0) {
            st->drained = true;
            break;
        }

        st->in_offset_frames += (size_t)data.input_frames_used;
        total_out_frames += (size_t)data.output_frames_gen;

        if (st->file_eof && data.output_frames_gen == 0 && data.input_frames_used == 0) {
            st->drained = true;
            break;
        }
        if (data.output_frames_gen == 0 && data.input_frames_used == 0 && avail_in == 0 && !st->file_eof) {
            break;
        }
    }

    return total_out_frames;
}

static void sf_src_close(void *raw_state) {
    SndfileSourceState *st = (SndfileSourceState *)raw_state;
    if (!st) return;
    if (st->src_state) {
        src_delete(st->src_state);
        st->src_state = NULL;
    }
    if (st->snd) {
        sf_close(st->snd);
        st->snd = NULL;
    }
    free(st->in_conv_buf);
    free(st);
}

static const RtaSourceOps kSndfileSourceOps = {
    .read_f32 = sf_src_read_f32,
    .close = sf_src_close
};

bool rta_sndfile_source_open_ex(RtaSampleSource *out_src, const char *path,
                                int target_sr, int target_channels,
                                RtaSrcQuality quality) {
    if (!out_src || !path || target_sr <= 0 || target_channels <= 0) return false;
    *out_src = (RtaSampleSource){0};

    SndfileSourceState *st = (SndfileSourceState *)calloc(1, sizeof(*st));
    if (!st) return false;

    st->info.format = 0;
    st->snd = sf_open(path, SFM_READ, &st->info);
    if (!st->snd || st->info.channels <= 0 || st->info.channels > 8 || st->info.samplerate <= 0) {
        if (st->snd) sf_close(st->snd);
        free(st);
        return false;
    }

    st->in_cap_frames = RTA_SF_CHUNK_FRAMES;
    st->in_conv_buf = (float *)malloc(st->in_cap_frames * (size_t)target_channels * sizeof(float));
    if (!st->in_conv_buf) {
        sf_close(st->snd);
        free(st);
        return false;
    }

    st->target_sr = target_sr;
    st->target_channels = target_channels;

    if (st->info.samplerate != target_sr) {
        int src_err = 0;
        int conv_type = map_src_converter_type(quality);
        st->src_state = src_new(conv_type, target_channels, &src_err);
        if (!st->src_state || src_err != 0) {
            sf_src_close(st);
            return false;
        }
        st->src_ratio = (double)target_sr / (double)st->info.samplerate;
    } else {
        st->src_ratio = 1.0;
    }

    out_src->state = st;
    out_src->ops = &kSndfileSourceOps;
    out_src->format = (RtaAudioFormat){
        .sample_rate = target_sr,
        .channels = target_channels
    };
    return true;
}

bool rta_sndfile_source_open(RtaSampleSource *out_src, const char *path,
                             int target_sr, int target_channels) {
    return rta_sndfile_source_open_ex(out_src, path, target_sr, target_channels,
                                    RTA_SRC_QUALITY_MEDIUM);
}

static inline float next_tpdf_lsb(uint32_t *rng, float lsb_unit) {
    *rng = (*rng) * 1664525U + 1013904223U;
    float u1 = (float)((*rng) >> 8) / 16777216.0f;
    *rng = (*rng) * 1664525U + 1013904223U;
    float u2 = (float)((*rng) >> 8) / 16777216.0f;
    return (u1 - u2) * lsb_unit;
}

static inline float quantize_vintage_sample(float x, int bit_depth,
                                            bool apply_dither, uint32_t *rng) {
    if (!isfinite(x)) return 0.0f;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;

    if (bit_depth == 12) {
        /* 12-bit signed range: -2048 .. +2047 */
        const float pos_scale = 2047.0f;
        const float neg_scale = 2048.0f;
        float d = apply_dither ? next_tpdf_lsb(rng, 1.0f / pos_scale) : 0.0f;
        float v = x + d;
        if (v >= 0.0f) {
            float q = floorf(v * pos_scale + 0.5f);
            if (q > pos_scale) q = pos_scale;
            return q / pos_scale;
        } else {
            float q = floorf(v * neg_scale + 0.5f);
            if (q < -neg_scale) q = -neg_scale;
            return q / neg_scale;
        }
    }

    if (bit_depth == 16 && apply_dither) {
        float d = next_tpdf_lsb(rng, 1.0f / 32767.0f);
        float v = x + d;
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        return v;
    }

    return x;
}

static bool sf_sink_write_f32(void *raw_state, const float *src, size_t frames) {
    SndfileSinkState *st = (SndfileSinkState *)raw_state;
    if (!st || !st->snd || !src) return false;
    if (frames == 0) return true;

    if (st->is_float && !st->apply_dither && st->bit_depth != 12) {
        sf_count_t written = sf_writef_float(st->snd, src, (sf_count_t)frames);
        return written == (sf_count_t)frames;
    }

    float tmp[RTA_SF_CHUNK_FRAMES * 2];
    size_t max_frames = (sizeof(tmp) / sizeof(tmp[0])) / (size_t)st->info.channels;
    size_t done = 0;

    while (done < frames) {
        size_t chunk = frames - done;
        if (chunk > max_frames) chunk = max_frames;

        size_t total_samples = chunk * (size_t)st->info.channels;
        const float *in_ptr = &src[done * (size_t)st->info.channels];

        for (size_t i = 0; i < total_samples; ++i) {
            tmp[i] = quantize_vintage_sample(in_ptr[i], st->bit_depth,
                                             st->apply_dither, &st->rng);
        }

        sf_count_t written = sf_writef_float(st->snd, tmp, (sf_count_t)chunk);
        if (written != (sf_count_t)chunk) return false;
        done += chunk;
    }

    return true;
}

static bool sf_sink_close(void *raw_state) {
    SndfileSinkState *st = (SndfileSinkState *)raw_state;
    if (!st) return true;
    bool ok = true;
    if (st->snd) {
        if (sf_close(st->snd) != 0) ok = false;
    }
    free(st);
    return ok;
}

static const RtaSinkOps kSndfileSinkOps = {
    .write_f32 = sf_sink_write_f32,
    .close = sf_sink_close
};

bool rta_sndfile_sink_open_spec(RtaSampleSink *out_sink, const char *path,
                                const RtaSinkSpec *spec) {
    if (!out_sink || !path || !spec || spec->sample_rate <= 0 || spec->channels <= 0) {
        return false;
    }
    *out_sink = (RtaSampleSink){0};

    SndfileSinkState *st = (SndfileSinkState *)calloc(1, sizeof(*st));
    if (!st) return false;

    int container = (spec->sf_container != 0) ? spec->sf_container : SF_FORMAT_WAV;
    int subformat = SF_FORMAT_PCM_16;
    if (spec->is_float) {
        subformat = SF_FORMAT_FLOAT;
    } else if (spec->bit_depth == 24) {
        subformat = SF_FORMAT_PCM_24;
    } else if (spec->bit_depth == 8) {
        subformat = SF_FORMAT_PCM_U8;
    } else {
        /* 12-bit vintage and 16-bit CD retro both encode cleanly into PCM_16 */
        subformat = SF_FORMAT_PCM_16;
    }

    st->info.samplerate = spec->sample_rate;
    st->info.channels = spec->channels;
    st->info.format = container | subformat;
    st->bit_depth = (spec->bit_depth > 0) ? spec->bit_depth : 16;
    st->is_float = spec->is_float;
    st->apply_dither = spec->apply_dither;
    st->rng = 0x12321232U;

    if (!sf_format_check(&st->info)) {
        free(st);
        return false;
    }

    st->snd = sf_open(path, SFM_WRITE, &st->info);
    if (!st->snd) {
        free(st);
        return false;
    }

    out_sink->state = st;
    out_sink->ops = &kSndfileSinkOps;
    out_sink->format = (RtaAudioFormat){
        .sample_rate = spec->sample_rate,
        .channels = spec->channels
    };
    return true;
}

bool rta_sndfile_sink_open(RtaSampleSink *out_sink, const char *path,
                           int sample_rate, int channels, int sf_format) {
    RtaSinkSpec spec = {
        .sample_rate = sample_rate,
        .channels = channels,
        .bit_depth = ((sf_format & SF_FORMAT_SUBMASK) == SF_FORMAT_PCM_24) ? 24 : 16,
        .is_float = ((sf_format & SF_FORMAT_SUBMASK) == SF_FORMAT_FLOAT),
        .apply_dither = true,
        .sf_container = (sf_format != 0) ? (sf_format & SF_FORMAT_TYPEMASK) : SF_FORMAT_WAV
    };
    return rta_sndfile_sink_open_spec(out_sink, path, &spec);
}
