#include "rta_ab_compare.h"
#include "rta_sample_io.h"
#include "rta_sndfile_io.h"
#include "rta_sfw_abi.h"
#include <sndfile.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AB_BATCH_FRAMES 1024

static float clamp_range(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static bool parse_int_range(const char *s, int lo, int hi, int *out_val) {
    if (!s || *s == '\0' || !out_val) return false;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (!end || *end != '\0' || v < (long)lo || v > (long)hi) return false;
    *out_val = (int)v;
    return true;
}

static bool parse_float_range(const char *s, float lo, float hi, float *out_val) {
    if (!s || *s == '\0' || !out_val) return false;
    char *end = NULL;
    float v = strtof(s, &end);
    if (!end || *end != '\0' || v < lo || v > hi) return false;
    *out_val = v;
    return true;
}

static void apply_variant_params(RtaContext *ctx, const RtaAbVariantSpec *spec) {
    if (!ctx || !spec) return;
    rta_set_preset(ctx, spec->preset == 1 ? RTA_PRESET_TECHNO_PUMPER : RTA_PRESET_STUDIO_54);
    if (spec->has_flight)        rta_set_flight(ctx, spec->flight);
    if (spec->has_air_width)     rta_set_air_width(ctx, spec->air_width);
    if (spec->has_sub_body)      rta_set_matrix_coupling(ctx, RTA_COUPLE_SUB_TO_BODY, spec->sub_body);
    if (spec->has_kick_sub)      rta_set_matrix_coupling(ctx, RTA_COUPLE_KICK_TO_SUB, spec->kick_sub);
    if (spec->has_kick_body)     rta_set_matrix_coupling(ctx, RTA_COUPLE_KICK_TO_BODY, spec->kick_body);
    if (spec->has_body_air)      rta_set_matrix_coupling(ctx, RTA_COUPLE_BODY_TO_AIR, spec->body_air);
    if (spec->has_kick_air)      rta_set_matrix_coupling(ctx, RTA_COUPLE_KICK_TO_AIR, spec->kick_air);
    if (spec->has_ny_dry || spec->has_ny_wet) {
        rta_set_ny_blend(ctx,
                         spec->has_ny_dry ? spec->ny_dry : 0.80f,
                         spec->has_ny_wet ? spec->ny_wet : 0.28f);
    }
    if (spec->has_ambience_mids) rta_set_ambience_mids(ctx, spec->ambience_mids);
}

static bool headless_pass_cb(const RtaAbJob *job,
                             const RtaAbVariantSpec *spec,
                             int resolved_rate,
                             RtaSrcQuality resolved_quality,
                             int resolved_bit_depth,
                             bool resolved_is_float,
                             const char *out_path,
                             void *user_data) {
    (void)user_data;

    RtaSampleSource src = {0};
    if (!rta_sndfile_source_open_ex(&src, job->in_path, resolved_rate, 2, resolved_quality)) {
        fprintf(stderr, "error: failed to open input '%s' at %d Hz\n", job->in_path, resolved_rate);
        return false;
    }

    RtaSinkSpec sink_spec = {
        .sample_rate = resolved_rate,
        .channels = 2,
        .bit_depth = resolved_bit_depth,
        .is_float = resolved_is_float,
        .apply_dither = job->apply_dither && !resolved_is_float,
        .sf_container = SF_FORMAT_WAV
    };

    RtaSampleSink sink = {0};
    if (!rta_sndfile_sink_open_spec(&sink, out_path, &sink_spec)) {
        fprintf(stderr, "error: failed to open output '%s' at %d Hz\n", out_path, resolved_rate);
        rta_source_close(&src);
        return false;
    }

    RtaContext *ctx = rta_create((float)resolved_rate);
    if (!ctx) {
        fprintf(stderr, "error: failed to create RtaContext\n");
        rta_sink_close(&sink);
        rta_source_close(&src);
        return false;
    }
    apply_variant_params(ctx, spec);

    float buf[AB_BATCH_FRAMES * 2];
    bool ok = true;

    for (;;) {
        size_t got = rta_source_read_f32(&src, buf, AB_BATCH_FRAMES);
        if (got == 0) break;
        rta_process_interleaved_stereo(ctx, buf, got);
        if (!rta_sink_write_f32(&sink, buf, got)) {
            fprintf(stderr, "error: write failed for '%s'\n", out_path);
            ok = false;
            break;
        }
    }

    rta_destroy(ctx);
    if (!rta_sink_close(&sink)) ok = false;
    rta_source_close(&src);
    return ok;
}

static void print_usage(void) {
    fprintf(stderr,
        "Usage: rta_ab_batch --in <file.wav|file.aif> [options]\n"
        "  --out <base.wav>          Base output path (default: ab_out.wav -> *_a.wav / *_b.wav)\n"
        "  --out-a <path.wav>        Explicit path for variant A\n"
        "  --out-b <path.wav>        Explicit path for variant B\n"
        "  --rate <hz>               Default sample rate (default: 44100)\n"
        "  --rate-b <hz>             Variant B sample rate override\n"
        "  --flight <0.0..1.0>       Variant A perspective tilt (0..30 deg)\n"
        "  --flight-b <0.0..1.0>     Variant B perspective tilt (0..30 deg)\n"
        "  --ambience-mids <0..1>    Variant A thin/wide mids + cloud air\n"
        "  --ambience-mids-b <0..1>  Variant B thin/wide mids + cloud air\n"
        "  --bit-depth <12|16|24|32f> Default output bit depth (default: 16)\n"
        "  --bit-depth-b <12|16|24|32f> Variant B bit depth override\n"
    );
}

static bool parse_depth_flag(const char *s, int *bits, bool *is_flt) {
    if (strcmp(s, "12") == 0)  { *bits = 12; *is_flt = false; return true; }
    if (strcmp(s, "16") == 0)  { *bits = 16; *is_flt = false; return true; }
    if (strcmp(s, "24") == 0)  { *bits = 24; *is_flt = false; return true; }
    if (strcmp(s, "32f") == 0 || strcmp(s, "f32") == 0) {
        *bits = 32; *is_flt = true; return true;
    }
    return false;
}

int main(int argc, char **argv) {
    RtaAbJob job;
    rta_ab_job_init(&job);
    job.enabled = true;
    job.out_path = "ab_out.wav";

    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "--in") == 0 && i + 1 < argc) {
            job.in_path = argv[++i];
        } else if (strcmp(a, "--out") == 0 && i + 1 < argc) {
            job.out_path = argv[++i];
        } else if (strcmp(a, "--out-a") == 0 && i + 1 < argc) {
            job.out_a_path = argv[++i];
        } else if (strcmp(a, "--out-b") == 0 && i + 1 < argc) {
            job.out_b_path = argv[++i];
        } else if (strcmp(a, "--rate") == 0 && i + 1 < argc) {
            if (!parse_int_range(argv[++i], 8000, 384000, &job.default_rate)) return 1;
        } else if (strcmp(a, "--rate-b") == 0 && i + 1 < argc) {
            if (!parse_int_range(argv[++i], 8000, 384000, &job.spec_b.rate)) return 1;
            job.spec_b.has_rate = true;
        } else if (strcmp(a, "--flight") == 0 && i + 1 < argc) {
            if (!parse_float_range(argv[++i], 0.0f, 1.0f, &job.spec_a.flight)) return 1;
            job.spec_a.has_flight = true;
        } else if (strcmp(a, "--flight-b") == 0 && i + 1 < argc) {
            if (!parse_float_range(argv[++i], 0.0f, 1.0f, &job.spec_b.flight)) return 1;
            job.spec_b.has_flight = true;
        } else if (strcmp(a, "--ambience-mids") == 0 && i + 1 < argc) {
            if (!parse_float_range(argv[++i], 0.0f, 1.0f, &job.spec_a.ambience_mids)) return 1;
            job.spec_a.has_ambience_mids = true;
        } else if (strcmp(a, "--ambience-mids-b") == 0 && i + 1 < argc) {
            if (!parse_float_range(argv[++i], 0.0f, 1.0f, &job.spec_b.ambience_mids)) return 1;
            job.spec_b.has_ambience_mids = true;
        } else if (strcmp(a, "--bit-depth") == 0 && i + 1 < argc) {
            if (!parse_depth_flag(argv[++i], &job.default_bit_depth, &job.default_is_float)) return 1;
        } else if (strcmp(a, "--bit-depth-b") == 0 && i + 1 < argc) {
            if (!parse_depth_flag(argv[++i], &job.spec_b.bit_depth, &job.spec_b.is_float)) return 1;
            job.spec_b.has_bit_depth = true;
        } else if (strcmp(a, "--single") == 0) {
            job.enabled = false;
        } else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_usage();
            return 0;
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", a);
            print_usage();
            return 1;
        }
    }

    if (!job.in_path || job.in_path[0] == '\0') {
        print_usage();
        return 1;
    }

    /* Sane default contrast between A (grounded/dry) and B (lifted/wider mids) when B omits overrides */
    if (!job.spec_b.has_flight && job.spec_a.has_flight) {
        job.spec_b.flight = clamp_range(job.spec_a.flight + 0.35f, 0.0f, 1.0f);
        job.spec_b.has_flight = true;
    }
    if (!job.spec_b.has_ambience_mids && job.spec_a.has_ambience_mids) {
        job.spec_b.ambience_mids = clamp_range(job.spec_a.ambience_mids + 0.30f, 0.0f, 1.0f);
        job.spec_b.has_ambience_mids = true;
    }

    return rta_ab_run(&job, headless_pass_cb, NULL) ? 0 : 1;
}
