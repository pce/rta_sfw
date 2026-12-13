#pragma once

#include "RtaOperatorCore.hpp"

namespace rta::sfw::ops {

// Biquad filter operator for stereo audio
// Supports: Lowpass, Highpass, Bandpass, Lowshelf, Highshelf, Notch, Allpass
// Zero-copy: accepts std::span<float> interleaved stereo, processes in-place
// Fixed-capacity: uses internal scratch buffer of size MaxFrames

template <size_t MaxFrames = 2048>
class BiquadOperator {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "Biquad";
    }

    [[nodiscard]] constexpr float sampleRate() const noexcept {
        return sampleRate_;
    }

    [[nodiscard]] constexpr int channels() const noexcept {
        return 2;
    }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
            return std::unexpected(OpError::InvalidSampleRate);
        }
        if (channels != 2) {
            return std::unexpected(OpError::InvalidChannels);
        }

        sampleRate_ = sampleRate;

        // Precompute biquad coefficients using bilinear transform
        // Normalizes frequencies to 0..pi range based on sampleRate
        const float w = 2.0f * std::numbers::pi_v<float> * sampleRate_ / static_cast<float>(44100.0f);
        const float w0 = 2.0f * std::numbers::pi_v<float> * params.freqHz / static_cast<float>(sampleRate_);
        const float gain = params.gainDb / 20.0f;
        const float ag = std::pow(10.0f, gain);
        const float gainLinear = (ag + 1.0f) / 2.0f;
        const float k = std::tan(w0 / 2.0f);
        const float alpha = std::sqrt(k * k + 1.0f) / params.q;

        switch (params.kind) {
            case BiquadKind::Lowpass:
                b0_ =  gainLinear * (1.0f - k) / (1.0f + alpha * k + k * k);
                b1_ = (gainLinear - ag * gainLinear - 1.0f) / (1.0f + alpha * k + k * k);
                b2_ =  b0_;
                a1_ = -(1.0f + alpha * k) / (1.0f + alpha * k + k * k);
                a2_ =  k * k / (1.0f + alpha * k + k * k);
                break;
            case BiquadKind::Highpass:
                b0_ =  gainLinear * (-1.0f + k) / (1.0f + alpha * k + k * k);
                b1_ = (gainLinear - ag * gainLinear - 1.0f) / (1.0f + alpha * k + k * k);
                b2_ =  b0_;
                a1_ = -(1.0f + alpha * k) / (1.0f + alpha * k + k * k);
                a2_ =  k * k / (1.0f + alpha * k + k * k);
                break;
            case BiquadKind::Bandpass:
                b0_ =  ag * gainLinear * (1.0f - k * k) / (1.0f + alpha * k + k * k);
                b1_ = -2.0f * gainLinear * ag / (1.0f + alpha * k + k * k);
                b2_ =  b0_;
                a1_ = -(1.0f + alpha * k) / (1.0f + alpha * k + k * k);
                a2_ =  k * k / (1.0f + alpha * k + k * k);
                break;
            case BiquadKind::Lowshelf:
                const float cosW0 = std::cos(w0);
                const float A = 1.0f + alpha * k;
                b0_ =  gainLinear * ((ag + 1.0f) * (ag + 1.0f) + (ag - 1.0f) * (ag - 1.0f) * cosW0 + (ag - 1.0f) * (ag + 1.0f)) / (2.0f * A * A);
                b1_ =  -2.0f * gainLinear * (ag * (ag - 1.0f) * (1.0f + cosW0)) / (2.0f * A * A);
                b2_ =  b0_ * (ag - 1.0f) * (ag + 1.0f) / (2.0f * A);
                a1_ =  -(1.0f + ((ag + 1.0f) * (ag - 1.0f) * 2.0f * cosW0 + (ag + 1.0f) * (ag + 1.0f) - (ag - 1.0f) * (ag - 1.0f))) / (2.0f * A);
                a2_ =  a1_;
                break;
            case BiquadKind::Highshelf:
                const float cosW0 = std::cos(w0);
                const float A = 1.0f + alpha * k;
                b0_ =  gainLinear * ((ag + 1.0f) * (ag + 1.0f) + (ag - 1.0f) * (ag - 1.0f) * cosW0 + (ag - 1.0f) * (ag + 1.0f)) / (2.0f * A * A);
                b1_ =  -2.0f * gainLinear * (ag * (ag + 1.0f) * (1.0f + cosW0)) / (2.0f * A * A);
                b2_ =  b0_ * (ag + 1.0f) * (ag + 1.0f) / (2.0f * A);
                a1_ =  -(1.0f + ((ag + 1.0f) * (ag - 1.0f) * 2.0f * cosW0 + (ag + 1.0f) * (ag + 1.0f) - (ag - 1.0f) * (ag - 1.0f))) / (2.0f * A);
                a2_ =  a1_;
                break;
            case BiquadKind::Notch:
                b0_ =  1.0f;
                b1_ =  -2.0f * std::cos(w0);
                b2_ =  1.0f;
                a1_ =  -(1.0f + 2.0f * std::cos(w0) + k * k) / (1.0f + alpha * k + k * k);
                a2_ =  k * k / (1.0f + alpha * k + k * k);
                break;
            case BiquadKind::Allpass:
                b0_ =  (ag - 1.0f) * k * k / (ag + 1.0f - 2.0f * std::cos(w0));
                b1_ =  (ag - 1.0f) * k * k / (ag + 1.0f - 2.0f * std::cos(w0));
                b2_ =  -(ag + 1.0f - 2.0f * std::cos(w0)) / (ag + 1.0f - 2.0f * std::cos(w0));
                a1_ =  (ag - 1.0f) * k * k / (ag + 1.0f - 2.0f * std::cos(w0));
                a2_ =  1.0f;
                break;
            default:
                return std::unexpected(OpError::InvalidParams);
        }

        configured_ = true;
        return {};
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        if (!configured_) {
            return std::unexpected(OpError::NotConfigured);
        }
        if (frames > MaxFrames || ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        if (frames == 0) {
            return {};
        }

        // Use scratch buffer for zero-copy processing
        auto scratch = scratch_.spanForFrames(frames);
        const size_t nFloats = frames * 2;
        std::copy_n(ioStereo.data(), nFloats, scratch.data());

        // Process left and right channels through biquad
        for (size_t i = 0; i < frames; ++i) {
            float l = scratch[2 * i];
            float r = scratch[2 * i + 1];

            // Direct Form II transposed biquad processing
            // Left channel
            float l1 = l * a1_ + l;
            float l2 = l1 * a2_ + b0_ * l;
            l = l2;

            // Right channel
            float r1 = r * a1_ + r;
            float r2 = r1 * a2_ + b0_ * r;
            r = r2;

            scratch[2 * i] = l;
            scratch[2 * i + 1] = r;

            // Update state variables
            z1_l = l1;
            z2_l = l2;
            z1_r = r1;
            z2_r = r2;
        }

        // Copy processed data back to output
        std::copy_n(scratch.data(), nFloats, ioStereo.data());
        return {};
    }

    void reset() noexcept {
        z1_l = z2_l = z1_r = z2_r = 0.0f;
        configured_ = false;
    }

private:
    float b0_ = 0.0f, b1_ = 0.0f, b2_ = 0.0f;
    float a1_ = 0.0f, a2_ = 0.0f;
    float sampleRate_ = 48000.0f;
    bool configured_ = false;

    BiquadState state_l{};
    BiquadState state_r{};

    FixedStereoScratch<MaxFrames> scratch_{};
};

static_assert(StereoOperator<BiquadOperator<2048>>);

} // namespace rta::sfw::ops
