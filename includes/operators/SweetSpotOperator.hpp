#pragma once

#include "RtaOperatorCore.hpp"

namespace rta::sfw::ops {

// Sweet spot protector operator
// Combines envelope limiter + fast soft clipper to prevent clipping
// Zero-copy: accepts std::span<float> interleaved stereo, processes in-place
// Fixed-capacity: uses internal scratch buffer

struct SweetSpotParams {
    float ceilingDb = -1.0f;   // Ceiling in dB (e.g., -1.0 dBFS)
    float drive = 1.0f;        // Soft clip drive amount (1.0 = gentle)
    float attackMs = 0.5f;     // Attack time in milliseconds
    float releaseMs = 80.0f;   // Release time in milliseconds
};

struct SweetSpotState {
    float ceilingLin = 0.891f;  // Linear ceiling (e.g., 0.891 = -1.0 dBFS)
    float drive = 1.0f;
    float envelope = 1.0f;      // Envelope value (1.0 = no reduction)
    float attackCoeff = 0.0f;
    float releaseCoeff = 0.0f;
};

template <size_t MaxFrames = 2048>
class SweetSpotOperator {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "SweetSpot";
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

        // Convert ceiling from dB to linear
        const float ceilingDb = params_.ceilingDb;
        const float ceilingLin = std::pow(10.0f, ceilingDb / 20.0f);

        // Calculate attack and release coefficients
        const float samplesPerMs = sampleRate_ / 1000.0f;
        const float attackSamples = params_.attackMs * samplesPerMs;
        const float releaseSamples = params_.releaseMs * samplesPerMs;

        // Exponential envelope coefficients
        attackCoeff_ = 1.0f / (1.0f + attackSamples);
        releaseCoeff_ = 1.0f / (1.0f + releaseSamples);

        // Initialize state
        envelope_ = 1.0f;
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

        // Process each channel
        for (size_t ch = 0; ch < 2; ++ch) {
            for (size_t i = 0; i < frames; ++i) {
                float& s = scratch[ch * frames + i];

                // Apply soft clipper
                float clipped = fastSoftClipTanh(s, params_.drive);

                // Apply envelope limiter
                if (std::abs(clipped) > envelope_ * params_.ceilingLin) {
                    clipped *= envelope_;
                }

                s = clipped;
            }

            // Update envelope based on peak
            float peak = 0.0f;
            for (size_t i = 0; i < frames; ++i) {
                float s = scratch[ch * frames + i];
                if (std::abs(s) > peak) {
                    peak = std::abs(s);
                }
            }

            if (peak > params_.ceilingLin) {
                envelope_ = lerp(envelope_, peak / params_.ceilingLin, releaseCoeff_);
            } else {
                envelope_ = lerp(envelope_, 1.0f, attackCoeff_);
            }
        }

        // Copy processed data back to output
        std::copy_n(scratch.data(), nFloats, ioStereo.data());
        return {};
    }

    void reset() noexcept {
        envelope_ = 1.0f;
        configured_ = false;
    }

private:
    [[nodiscard]] constexpr float fastSoftClipTanh(float x, float drive) noexcept {
        const float u = x * drive;
        const float u2 = u * u;
        return (u * (27.0f + u2)) / (27.0f + 9.0f * u2);
    }

    [[nodiscard]] constexpr float lerp(float a, float b, float t) noexcept {
        return a + t * (b - a);
    }

    SweetSpotParams params_{};
    SweetSpotState state_{};

    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float envelope_ = 1.0f;
    bool configured_ = false;

    FixedStereoScratch<MaxFrames> scratch_{};
};

static_assert(StereoOperator<SweetSpotOperator<2048>>);

} // namespace rta::sfw::ops
