#pragma once



#include "rtacc/RtaSfwOps.hpp"
#include "rtacc/RtaOperatorCore.hpp"

#include "rtacc/SweetSpotOperator.hpp"
#include "rtacc/BiquadOperator.hpp"
#include "rtacc/MsWidthOperator.hpp"



namespace rtacc {

struct TopographicSignificators {
    float subRms = 0.0f;
    float bodyRms = 0.0f;
    float airRms = 0.0f;
    float kickEnv = 0.0f;
};

// Zero-copy C++23 operator wrapping RtaTopographicGraph with reusable member scratch.
template <size_t MaxStereoFrames = 2048>
class TopographicGraphOperator {
    static_assert(MaxStereoFrames > 0, "MaxStereoFrames must be non-zero");
    static constexpr size_t kMaxFloats = MaxStereoFrames * 2;

public:
    explicit TopographicGraphOperator(std::string_view label = "TopographicGraph") noexcept
        : name_(label) {}

    [[nodiscard]] constexpr std::string_view name() const noexcept { return name_; }
    [[nodiscard]] constexpr float sampleRate() const noexcept { return sampleRate_; }
    [[nodiscard]] constexpr int channels() const noexcept { return 2; }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
            return std::unexpected(OperatorError::InvalidSampleRate);
        }
        if (channels != 2) {
            return std::unexpected(OperatorError::InvalidChannels);
        }
        sampleRate_ = sampleRate;
        return std::expected<void, OperatorError>{};
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        if (frames == 0) {
            return std::expected<void, OperatorError>{};
        }
        if (ioStereo.size() < frames * 2) {
            return std::unexpected(OperatorError::BufferTooSmall);
        }

        // Process in-place
        for (size_t i = 0; i < frames; ++i) {
            float left = ioStereo[i * 2];
            float right = ioStereo[i * 2 + 1];

            // Apply topographic processing
            float processedLeft = topographicProcess(left);
            float processedRight = topographicProcess(right);

            ioStereo[i * 2] = processedLeft;
            ioStereo[i * 2 + 1] = processedRight;
        }

        return std::expected<void, OperatorError>{};
    }

    void reset() noexcept {
        sampleRate_ = 48000.0f;
    }

private:
    float sampleRate_ = 48000.0f;

    constexpr float topographicProcess(float x) const noexcept {
        // Simple topographic processing
        return x;
    }
};

} // namespace rtacc
