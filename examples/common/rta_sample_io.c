#include "rta_sample_io.h"
#include "rta_sample_types.h"
#include <sndfile.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "rta_sfw.h"

/* ============================================================================
   RtaSampleSource: File-based audio input
   ============================================================================ */

bool rta_source_open(RtaSampleSource *out_src, const char *path,
                     int target_sr, int target_channels) {
    if (!out_src || !path) return false;

    /* First, open the file to get SF_INFO */
    SNDFILE *sf = sf_open(path, SFM_READ, NULL);
    if (!sf) return false;

    /* Get the file's SF_INFO */
    SF_INFO file_info = {0};
    sf_command(sf, SFC_GET_CURRENT_SF_INFO, &file_info, sizeof(file_info));
    sf_close(sf);

    /* Create a new source with the target parameters */
    out_src->is_open = true;
    out_src->sample_rate = target_sr;
    out_src->channels = target_channels;
    out_src->bit_depth = file_info.samplerate; /* placeholder, will be overridden */
    out_src->is_float = (file_info.format == SF_FORMAT_FLOAT);
    out_src->user_data = NULL;
    out_src->private_data = sf;

    return true;
}

bool rta_source_close(RtaSampleSource *src) {
    if (!src || !src->is_open) return false;

    SNDFILE *sf = (SNDFILE *)src->private_data;
    if (sf) {
        sf_close(sf);
        src->private_data = NULL;
    }

    src->is_open = false;
    return true;
}

size_t rta_source_read_f32(RtaSampleSource *src, float *buf, size_t nframes) {
    if (!src || !src->is_open || !buf) return 0;

    SNDFILE *sf = (SNDFILE *)src->private_data;

    /* Read raw samples from file */
    sf_count_t nframes_read = sf_read_float(sf, buf, nframes);
    if (nframes_read == 0) return 0;

    /* Convert sample rate if needed */
    if (src->sample_rate != src->bit_depth) {
        /* Simple resampling: stretch/shrink buffer */
        float *in_buf = (float *)malloc(nframes_read * sizeof(float));
        float *out_buf = (float *)malloc(nframes * sizeof(float));
        if (!in_buf || !out_buf) {
            free(in_buf);
            free(out_buf);
            return 0;
        }

        /* Copy raw data */
        memcpy(in_buf, buf, nframes_read * sizeof(float));

        /* Resample using libsamplerate */
        int err = src_resample(in_buf, src->bit_depth, src->channels,
                               out_buf, src->sample_rate, src->channels,
                               nframes,
                               SRC_SINC_MEDIUM_QUALITY);

        free(in_buf);
        free(out_buf);

        if (err != 0) {
            /* Fallback: simple ratio stretch */
            float ratio = (float)src->bit_depth / src->sample_rate;
            size_t in_idx = 0;
            size_t out_idx = 0;
            size_t in_stride = src->channels;
            size_t out_stride = src->channels;

            while (out_idx < nframes * src->channels && in_idx < nframes_read * src->channels) {
                out_buf[out_idx++] = in_buf[in_idx];
                in_idx += in_stride;
                out_idx += out_stride;
            }

            /* Trim or pad to match requested frames */
            size_t actual_frames = out_idx / src->channels;
            if (actual_frames < nframes) {
                memset(out_buf + actual_frames * src->channels, 0,
                       (nframes - actual_frames) * src->channels * sizeof(float));
            }
            memcpy(buf, out_buf, actual_frames * src->channels * sizeof(float));
            return actual_frames;
        }

        return nframes;
    }

    return nframes_read;
}

/* ============================================================================
   RtaSampleSink: File-based audio output
   ============================================================================ */

bool rta_sink_open(RtaSampleSink *out_sink, const char *path,
                   int sample_rate, int channels, int sf_format) {
    if (!out_sink || !path) return false;

    out_sink->is_open = true;
    out_sink->sample_rate = sample_rate;
    out_sink->channels = channels;
    out_sink->bit_depth = sf_format;
    out_sink->is_float = (sf_format == SF_FORMAT_FLOAT);
    out_sink->user_data = NULL;
    out_sink->private_data = NULL;

    /* Open SF_INFO structure */
    SF_INFO sfinfo = {0};
    sfinfo.samplerate = sample_rate;
    sfinfo.channels = channels;
    sfinfo.format = sf_format;

    SNDFILE *sf = sf_open(path, SFM_WRITE, &sfinfo);
    if (!sf) {
        out_sink->is_open = false;
        return false;
    }

    out_sink->private_data = sf;
    return true;
}

bool rta_sink_close(RtaSampleSink *sink) {
    if (!sink || !sink->is_open) return false;

    SNDFILE *sf = (SNDFILE *)sink->private_data;
    if (sf) {
        sf_close(sf);
        sink->private_data = NULL;
    }

    sink->is_open = false;
    return true;
}

bool rta_sink_write_f32(RtaSampleSink *sink, const float *buf, size_t nframes) {
    if (!sink || !sink->is_open || !buf) return false;

    SNDFILE *sf = (SNDFILE *)sink->private_data;

    /* Convert float to integer if needed */
    if (!sink->is_float && sink->bit_depth != 32) {
        int *int_buf = (int *)malloc(nframes * sink->channels * sizeof(int));
        if (!int_buf) return false;

        /* Convert float to integer */
        for (size_t i = 0; i < nframes * sink->channels; ++i) {
            int val = (int)(buf[i] * 32767.0f);
            /* Clamp to 16-bit range */
            if (val < -32768) val = -32768;
            if (val > 32767) val = 32767;
            int_buf[i] = val;
        }

        /* Write integer data */
        sf_count_t nframes_int = nframes * sink->channels;
        if (sf_write_int(sf, int_buf, nframes_int) != nframes_int) {
            free(int_buf);
            return false;
        }

        free(int_buf);
    } else {
        /* Write float data */
        sf_count_t nframes_float = nframes * sink->channels;
        if (sf_write_float(sf, buf, nframes_float) != nframes_float) {
            return false;
        }
    }

    return true;
}
