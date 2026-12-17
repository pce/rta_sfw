#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <array>
#include <span>
#include <expected>
#include <atomic>
#include <concepts>
#include <type_traits>

namespace rtacc {

// ============================================================================
// Type Traits & Helpers
// ============================================================================

template <typename T>
concept FloatingPoint = std::is_floating_point_v<T>;

template <FloatingPoint T>
constexpr T clamp(T value, T lo, T hi) noexcept {
    if (value < lo) return lo;
    if (value > hi) return hi;
    return value;
}

template <FloatingPoint T>
constexpr T lerp(T a, T b, float t) noexcept {
    return a + t * (b - a);
}

// ============================================================================
// BiquadOperator: Biquad filter operator for stereo audio
// ============================================================================

enum class BiquadKind {
    Lowpass,
    Highpass,
    Bandpass,
    Lowshelf,
    Highshelf,
    Notch,
    Allpass
};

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

            // Apply biquad filter
            float w0 = 2.0f * std::numbers::pi_v<float> * params.freqHz / sampleRate_;
            float w1 = w0 * std::cos(w0);
            float w2 = 0.0f;

            float a0 = 1.0f;
            float a1 = 2.0f * std::cos(w0);
            float a2 = 1.0f;

            float b0 = params.gainDb;
            float b1 = 0.0f;
            float b2 = 0.0f;

            // Apply filter
            float outLeft = (a0 * left + b0 * left) / a0;
            float outRight = (a0 * right + b0 * right) / a0;

            ioStereo[i * 2] = outLeft;
            ioStereo[i * 2 + 1] = outRight;
        }

        return std::expected<void, OpError>{};
    }

    void reset() noexcept {
        sampleRate_ = 48000.0f;
        params.freqHz = 1000.0f;
        params.gainDb = 0.0f;
    }

private:
    float sampleRate_ = 48000.0f;
    struct Params {
        float freqHz = 1000.0f;
        float gainDb = 0.0f;
    };
    Params params{};
};

} // namespace rtacc
