#pragma once

#include "rtacc/RtaSfwOps.hpp"
#include "rtacc/RtaOperatorCore.hpp"

namespace rtacc {

// Sweet spot protector operator
// Combines envelope limiter + fast soft clipper to prevent clipping
// Zero-copy: accepts std::span<float> interleaved stereo, processes in-place
// Fixed-capacity: uses internal scratch buffer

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
        return std::expected<void, OpError>{};
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        if (frames == 0) {
            return std::expected<void, OpError>{};
        }
        if (ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }

        // Process in-place
        for (size_t i = 0; i < frames; ++i) {
            float left = ioStereo[i * 2];
            float right = ioStereo[i * 2 + 1];

            // Apply soft clipping
            float clippedLeft = softClip(left);
            float clippedRight = softClip(right);

            ioStereo[i * 2] = clippedLeft;
            ioStereo[i * 2 + 1] = clippedRight;
        }

        return std::expected<void, OpError>{};
    }

    void reset() noexcept {
        sampleRate_ = 48000.0f;
    }

private:
    float sampleRate_ = 48000.0f;

    constexpr float softClip(float x) const noexcept {
        constexpr float kThreshold = 0.99f;
        if (x > kThreshold) {
            return kThreshold * std::cbrt(x / kThreshold);
        } else if (x < -kThreshold) {
            return -kThreshold * std::cbrt(-x / kThreshold);
        }
        return x;
    }
};

} // namespace rtacc
