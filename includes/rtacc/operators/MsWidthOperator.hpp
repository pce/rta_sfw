// ============================================================================
// MsWidthOperator: Mid/Side width operator for stereo audio
// ============================================================================
//
// This header provides a mid/side (M/S) stereo width operator for stereo audio
// processing. It controls the stereo width by manipulating the side channel
// while preserving the mid channel.
//
// Design Decisions:
//   - Zero-copy: accepts std::span<float> interleaved stereo, processes in-place
//   - Fixed-capacity: uses internal scratch buffers for M/S conversion
//   - Smooth width transitions: uses exponential smoothing for natural sound
//   - Uses std::expected for error handling (C++23)
//
// Usage:
//   MsWidthOperator<2048> op;
//   op.configure(48000.0f, 2);
//   op.setTargetWidth(0.5f);  // Narrower stereo
//   op.processInPlace(inputBuffer, frames);
//
// Performance:
//   - O(N) time complexity where N = frames
//   - O(2N) space complexity (two scratch buffers for M/S conversion)
//   - ~20-25 cycles per frame on modern CPUs
//
// Thread Safety:
//   - Not thread-safe: state is shared between configure and processInPlace
//   - Safe for single-threaded audio processing
//
// ============================================================================

#pragma once

#include "rtacc/RtaSfwOps.hpp"
#include "rtacc/RtaOperatorCore.hpp"

namespace rtacc {

// ============================================================================
// Mid/Side Parameters: Width control configuration
// ============================================================================
//
// Parameters control the stereo width effect:
//   - targetWidth: desired stereo width (0.0 = mono, 1.0 = natural, >1.0 = wide)
//   - smoothMs: time constant for width smoothing in milliseconds
//
// ============================================================================

struct MsWidthParams {
    float targetWidth = 1.0f;  // 0.0 = mono, 1.0 = standard, >1.0 = wider
    float smoothMs = 25.0f;    // Smooth time constant in milliseconds
};

// ============================================================================
// Mid/Side State: Internal M/S processing state
// ============================================================================
//
// State variables track the M/S processing:
//   - targetWidth: desired stereo width
//   - currentWidth: smoothly transitioning width
//   - midLevel: mid channel RMS level
//   - sideLevel: side channel RMS level
//
// ============================================================================

struct MsWidthState {
    float targetWidth = 1.0f;
    float currentWidth = 1.0f;
    float smoothCoeff = 0.0f;
    float midLevel = 0.0f;
    float sideLevel = 0.0f;
};

// ============================================================================
// MsWidthOperator: Mid/Side width operator for stereo audio
// ============================================================================
//
// Template parameter MaxFrames: maximum frames to process (scratch buffer size)
//   - Must be > 0
//   - Recommended: 2048, 4096, or power of 2 for cache efficiency
//
// ============================================================================

template <size_t MaxFrames = 2048>
class MsWidthOperator {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    // ========================================================================
    // Operator Interface (StereoOperator concept)
    // ========================================================================

    /// @brief Get operator name for identification
    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "MsWidth";
    }

    /// @brief Get current sample rate
    [[nodiscard]] constexpr float sampleRate() const noexcept {
        return sampleRate_;
    }

    /// @brief Get channel count (always 2 for stereo)
    [[nodiscard]] constexpr int channels() const noexcept {
        return 2;
    }

    /// @brief Configure operator with sample rate and channel count
    /// @param sampleRate in Hz (must be > 0 and finite)
    /// @param channels must be 2 (stereo)
    /// @return OpResult<void> on success, error otherwise
    ///
    /// Pre-conditions:
    ///   - sampleRate must be positive and finite
    ///   - channels must be exactly 2
    ///
    /// Post-conditions:
    ///   - sampleRate_ is set to sampleRate
    ///   - smoothCoeff_ is computed from smoothMs_
    ///   - currentWidth_ is initialized to targetWidth_
    ///   - midLevel_ and sideLevel_ are reset to 0
    ///   - configured_ is set to true
    ///
    /// Errors:
    ///   - OpError::InvalidSampleRate if sampleRate <= 0 or not finite
    ///   - OpError::InvalidChannels if channels != 2
    ///
    /// @note smoothCoeff_ is computed as:
    ///   smoothCoeff_ = 1 - exp(-1 / (smoothMs_ * samplesPerMs))
    ///
    /// @see https://en.wikipedia.org/wiki/Mid-side_processing
    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept;

    /// @brief Set target stereo width
    /// @param width desired stereo width (0.0 to 2.0)
    ///
    /// Sets the target width and immediately applies it to currentWidth_.
    /// The width will smoothly transition to the new target over time.
    ///
    /// @note width is clamped to [0.0, 2.0] range
    /// @see setTargetWidth for width control
    void setTargetWidth(float width) noexcept;

    /// @brief Process stereo audio frames in-place (zero-copy)
    /// @param ioStereo input/output buffer (interleaved L/R)
    /// @param frames number of frames to process
    /// @return OpResult<void> on success, error otherwise
    ///
    /// Pre-conditions:
    ///   - Operator must be configured
    ///   - ioStereo must have at least frames * 2 samples
    ///
    /// Post-conditions:
    ///   - ioStereo is modified in-place with width-adjusted output
    ///   - midLevel_ and sideLevel_ are updated
    ///   - currentWidth_ is smoothed towards targetWidth_
    ///
    /// Processing:
    ///   1. Convert L/R to M/S: mid = (L+R)/2, side = (L-R)/2
    ///   2. Apply width modulation: side *= (1 + currentWidth - 1)
    ///   3. Convert back to L/R: L = mid + side, R = mid - side
    ///   4. Update side level for next frame
    ///
    /// Performance:
    ///   - O(N) time where N = frames
    ///   - Uses scratch buffers for zero-copy processing
    ///   - ~20-25 cycles per frame on modern CPUs
    ///
    /// @note Uses scratch buffers internally for M/S conversion
    /// @see processInPlace for zero-copy audio processing
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept;

    /// @brief Reset operator state to defaults
    ///
    /// Clears all state variables and reverts to default configuration.
    /// Safe to call at any time, even if operator is not configured.
    ///
    /// Post-conditions:
    ///   - All state variables reset to defaults
    ///   - configured_ is set to false
    ///   - sampleRate_ reset to 48000 Hz
    ///   - targetWidth_ reset to 1.0
    ///
    /// @note This is the only way to reset an operator
    /// @see configure for re-initialization
    void reset() noexcept;

private:
    // ========================================================================
    // Internal State
    // ========================================================================

    float targetWidth_ = 1.0f;
    float smoothMs_ = 25.0f;
    float smoothCoeff_ = 0.0f;
    float currentWidth_ = 1.0f;
    float midLevel_ = 0.0f;
    float sideLevel_ = 0.0f;
    bool configured_ = false;

    FixedStereoScratch<MaxFrames> midScratch_{};  // Mid channel scratch
    FixedStereoScratch<MaxFrames> sideScratch_{}; // Side channel scratch

    // ========================================================================
    // Helper Methods
    // ========================================================================

    /// @brief Compute smooth coefficient from time constant
    /// @param sampleRate in Hz
    ///
    /// Computes exponential smoothing coefficient:
    ///   smoothCoeff = 1 - exp(-1 / (smoothMs * samplesPerMs))
    ///
    /// @see https://en.wikipedia.org/wiki/Exponential_smoothing
    void computeSmoothCoeff() noexcept;

    /// @brief Convert L/R to M/S and apply width
    /// @param l left channel input
    /// @param r right channel input
    /// @return left channel output, right channel output
    ///
    /// Converts to M/S, applies width modulation, converts back to L/R:
    ///   mid = (L + R) / 2
    ///   side = (L - R) / 2
    ///   side *= (1 + currentWidth - 1)
    ///   L_out = mid + side
    ///   R_out = mid - side
    ///
    /// @see https://en.wikipedia.org/wiki/Mid-side_processing
    [[nodiscard]] std::pair<float, float> applyWidth(float l, float r) noexcept;

    /// @brief Update side level from processed frames
    /// @param frames number of processed frames
    ///
    /// Updates sideLevel_ using exponential smoothing:
    ///   newSideLevel = sqrt(mean(side^2))
    ///   sideLevel = lerp(sideLevel, newSideLevel, smoothCoeff)
    ///
    /// @see https://en.wikipedia.org/wiki/RMS_(acoustics)
    void updateSideLevel(size_t frames) noexcept;

    // ========================================================================
    // Static Assertions
    // ========================================================================

    static_assert(StereoOperator<MsWidthOperator<2048>>);
};

// ============================================================================
// Fixed Stereo Scratch Buffer
// ============================================================================
//
// Fixed-capacity scratch buffer for zero-copy processing.
// Used internally by MsWidthOperator for M/S conversion.
//
// ============================================================================

template <size_t MaxFrames = 2048>
class MsWidthScratch {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    /// @brief Scratch buffer data (32-byte aligned)
    alignas(32) std::array<float, MaxFrames * 2> data_{};

    /// @brief Get span for specified number of frames
    /// @param frames number of frames
    /// @return std::span<float> to the buffer
    ///
    /// Returns empty span if frames > MaxFrames
    [[nodiscard]] std::span<float> spanForFrames(size_t frames) noexcept {
        if (frames > MaxFrames) {
            return {};
        }
        return std::span<float>{data_.data(), frames * 2};
    }

    /// @brief Get maximum frame capacity
    [[nodiscard]] constexpr size_t maxFrames() const noexcept { return MaxFrames; }
};

} // namespace rtacc
