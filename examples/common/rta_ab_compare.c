#include "rta_ab_compare.h"
#include "rta_sample_io.h"
#include <stdio.h>
#include <string.h>

void rta_ab_job_init(RtaAbJob *job) {
    if (!job) return;
    *job = (RtaAbJob){0};
    job->default_rate = 44100;
    job->default_src_quality = RTA_SRC_QUALITY_MEDIUM;
    job->default_bit_depth = 16;
    job->default_is_float = false;
    job->apply_dither = true;
}

static void build_suffixed_path(const char *base_out, const char *suffix,
                                char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';

    const char *base = (base_out && base_out[0] != '\0') ? base_out : "finalized.wav";
    const char *slash = strrchr(base, '/');
    const char *bslash = strrchr(base, '\\');
    const char *sep = slash;
    if (bslash && (!sep || bslash > sep)) sep = bslash;

    const char *dot = strrchr(base, '.');
    if (dot && (!sep || dot > sep)) {
        size_t stem_len = (size_t)(dot - base);
        snprintf(dst, cap, "%.*s%s%s", (int)stem_len, base, suffix, dot);
    } else {
        snprintf(dst, cap, "%s%s.wav", base, suffix);
    }
}

bool rta_ab_resolve_paths(RtaAbJob *job, char *buf_a, size_t cap_a,
                          char *buf_b, size_t cap_b) {
    if (!job || !buf_a || cap_a == 0 || !buf_b || cap_b == 0) return false;

    if (job->out_a_path && job->out_a_path[0] != '\0') {
        snprintf(buf_a, cap_a, "%s", job->out_a_path);
    } else {
        build_suffixed_path(job->out_path, "_a", buf_a, cap_a);
    }

    if (job->out_b_path && job->out_b_path[0] != '\0') {
        snprintf(buf_b, cap_b, "%s", job->out_b_path);
    } else {
        build_suffixed_path(job->out_path, "_b", buf_b, cap_b);
    }

    return buf_a[0] != '\0' && buf_b[0] != '\0';
}

int rta_ab_effective_rate(const RtaAbJob *job, const RtaAbVariantSpec *spec) {
    if (spec && spec->has_rate && spec->rate > 0) return spec->rate;
    return job ? job->default_rate : 44100;
}

RtaSrcQuality rta_ab_effective_quality(const RtaAbJob *job, const RtaAbVariantSpec *spec) {
    if (spec && spec->has_src_quality) return spec->src_quality;
    return job ? job->default_src_quality : RTA_SRC_QUALITY_MEDIUM;
}

int rta_ab_effective_bit_depth(const RtaAbJob *job, const RtaAbVariantSpec *spec) {
    if (spec && spec->has_bit_depth && spec->bit_depth > 0) return spec->bit_depth;
    return job ? job->default_bit_depth : 16;
}

bool rta_ab_effective_is_float(const RtaAbJob *job, const RtaAbVariantSpec *spec) {
    if (spec && spec->has_bit_depth) return spec->is_float;
    return job ? job->default_is_float : false;
}

bool rta_ab_run(const RtaAbJob *job, RtaAbRenderPassFn pass_fn, void *user_data) {
    if (!job || !pass_fn || !job->in_path || job->in_path[0] == '\0') return false;

    if (!job->enabled) {
        const char *single_out = (job->out_path && job->out_path[0] != '\0')
            ? job->out_path
            : "finalized.wav";
        return pass_fn(job,
                       &job->spec_a,
                       rta_ab_effective_rate(job, &job->spec_a),
                       rta_ab_effective_quality(job, &job->spec_a),
                       rta_ab_effective_bit_depth(job, &job->spec_a),
                       rta_ab_effective_is_float(job, &job->spec_a),
                       single_out,
                       user_data);
    }

    char path_a[1024];
    char path_b[1024];
    if (!rta_ab_resolve_paths((RtaAbJob *)job, path_a, sizeof(path_a),
                              path_b, sizeof(path_b))) {
        return false;
    }

    int rate_a = rta_ab_effective_rate(job, &job->spec_a);
    RtaSrcQuality qual_a = rta_ab_effective_quality(job, &job->spec_a);
    int bits_a = rta_ab_effective_bit_depth(job, &job->spec_a);
    bool flt_a = rta_ab_effective_is_float(job, &job->spec_a);

    if (!pass_fn(job, &job->spec_a, rate_a, qual_a, bits_a, flt_a, path_a, user_data)) {
        return false;
    }

    int rate_b = rta_ab_effective_rate(job, &job->spec_b);
    RtaSrcQuality qual_b = rta_ab_effective_quality(job, &job->spec_b);
    int bits_b = rta_ab_effective_bit_depth(job, &job->spec_b);
    bool flt_b = rta_ab_effective_is_float(job, &job->spec_b);

    if (!pass_fn(job, &job->spec_b, rate_b, qual_b, bits_b, flt_b, path_b, user_data)) {
        return false;
    }

    fprintf(stdout,
            "A/B render complete:\n"
            "  A -> %s (%d Hz, %s)\n"
            "  B -> %s (%d Hz, %s)\n",
            path_a, rate_a, flt_a ? "32f" : "PCM",
            path_b, rate_b, flt_b ? "32f" : "PCM");
    return true;
}
