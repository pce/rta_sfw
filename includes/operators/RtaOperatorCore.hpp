#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace rta::sfw::ops {

// ============================================================================
// Error Handling
// ============================================================================

enum class OpError : uint8_t {
    InvalidSampleRate,
    InvalidChannels,
    BufferTooSmall,
    NotConfigured,
    InvalidParams,
    InvalidState,
    InvalidType
};

template <typename T = void>
using OpResult = std::expected<T, OpError>;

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

// Bit_cast helpers for float <-> uint32_t conversion
template <FloatingPoint T>
constexpr T bitcast(uint32_t bits) noexcept {
    return *reinterpret_cast<T*>(&bits);
}

template <FloatingPoint T>
constexpr uint32_t bitcast(T value) noexcept {
    return *reinterpret_cast<uint32_t*>(&value);
}

// ============================================================================
// Biquad Filter Types
// ============================================================================

enum class BiquadKind : uint8_t {
    Lowpass,
    Highpass,
    Bandpass,
    Lowshelf,
    Highshelf,
    Notch,
    Allpass
};

// ============================================================================
// Biquad Operator (Stereo, Zero-Copy)
// ============================================================================

struct BiquadParams {
    BiquadKind kind = BiquadKind::Lowpass;
    float freqHz = 1000.0f;
    float q = 0.7071f;
    float gainDb = 0.0f;
};

struct BiquadState {
    float z1_l = 0.0f, z2_l = 0.0f;  // Left channel (Direct Form II)
    float z1_r = 0.0f, z2_r = 0.0f;  // Right channel
    BiquadParams params;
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

        // Precompute biquad coefficients
        const float w = 2.0f * std::numbers::pi_v<float> * sampleRate_ / static_cast<float>(44100.0f);
        const float w0 = 2.0f * std::numbers::pi_v<float> * sampleRate_ * params.freqHz / (44100.0f * static_cast<float>(sampleRate_));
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

        auto scratch = scratch_.spanForFrames(frames);
        const size_t nFloats = frames * 2;
        std::copy_n(ioStereo.data(), nFloats, scratch.data());

        // Process left and right channels
        for (size_t i = 0; i < frames; ++i) {
            float l = scratch[2 * i];
            float r = scratch[2 * i + 1];

            // Direct Form II transposed biquad
            float l1 = l * a1_ + l;
            float l2 = l1 * a2_ + b0_ * l;
            l = l2;

            float r1 = r * a1_ + r;
            float r2 = r1 * a2_ + b0_ * r;
            r = r2;

            scratch[2 * i] = l;
            scratch[2 * i + 1] = r;

            // Update state
            z1_l = l1;
            z2_l = l2;
            z1_r = r1;
            z2_r = r2;
        }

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

// ============================================================================
// Fixed Stereo Scratch Buffer
// ============================================================================

template <size_t MaxFrames = 2048>
class FixedStereoScratch {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    [[nodiscard]] constexpr size_t maxFrames() const noexcept { return MaxFrames; }

    [[nodiscard]] std::span<float> spanForFrames(size_t frames) noexcept {
        if (frames > MaxFrames) {
            return {};
        }
        return std::span<float>{data_.data(), frames * 2};
    }

private:
    alignas(32) std::array<float, MaxFrames * 2> data_{};
};

// ============================================================================
// Stereo Operator Concept
// ============================================================================

template <typename T = void>
concept StereoOperator = requires(StereoOperator op, const StereoOperator& cop, std::span<float> ioStereo,
                                  size_t frames, float sampleRate, int channels) {
    { op.name() } -> std::convertible_to<std::string_view>;
    { op.sampleRate() } -> std::convertible_to<float>;
    { op.channels() } -> std::convertible_to<int>;
    { op.configure(sampleRate, channels) } -> std::same_as<OpResult<void>>;
    { op.processInPlace(ioStereo, frames) } -> std::same_as<OpResult<void>>;
    { op.reset() } -> std::noexcept;
};

} // namespace rta::sfw::ops
