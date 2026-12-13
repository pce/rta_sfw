#pragma once

#include "RtaOperatorCore.hpp"

namespace rta::sfw::ops {

// Mid/Side width operator for stereo audio
// Smooths and controls stereo width via mid/side processing
// Zero-copy: accepts std::span<float> interleaved stereo, processes in-place
// Fixed-capacity: uses internal scratch buffers

struct MsWidthParams {
    float targetWidth = 1.0f;  // 0.0 = mono, 1.0 = standard, >1.0 = wider
    float smoothMs = 25.0f;    // Smooth time constant in milliseconds
};

struct MsWidthState {
    float targetWidth = 1.0f;
    float currentWidth = 1.0f;
    float smoothCoeff = 0.0f;
    float midLevel = 0.0f;
    float sideLevel = 0.0f;
};

template <size_t MaxFrames = 2048>
class MsWidthOperator {
    static_assert(MaxFrames > 256, "MaxFrames must be > 256 for smooth coefficient calculation");

public:
    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "MsWidth";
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

        // Calculate smooth coefficient from smooth time constant
        const float samplesPerMs = sampleRate_ / 1000.0f;
        smoothCoeff_ = 1.0f - std::exp(-1.0f / (smoothMs_ * samplesPerMs));

        // Initialize state
        currentWidth_ = targetWidth_;
        midLevel_ = 0.0f;
        sideLevel_ = 0.0f;

        configured_ = true;
        return {};
    }

    void setTargetWidth(float width) noexcept {
        targetWidth_ = std::clamp(width, 0.0f, 2.0f);
        currentWidth_ = targetWidth_;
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

        // Use scratch buffers for zero-copy processing
        auto midScratch = midScratch_.spanForFrames(frames);
        auto sideScratch = sideScratch_.spanForFrames(frames);
        const size_t nFloats = frames * 2;
        std::copy_n(ioStereo.data(), nFloats, midScratch.data());
        std::copy_n(ioStereo.data() + 1, nFloats, sideScratch.data());

        // Convert to mid/side and back to L/R with width adjustment
        for (size_t i = 0; i < frames; ++i) {
            float l = midScratch[2 * i];
            float r = midScratch[2 * i + 1];

            // Mid = (L + R) / 2, Side = (L - R) / 2
            float mid = 0.5f * (l + r);
            float side = 0.5f * (l - r);

            // Apply width modulation to side
            float width = sideLevel_ * (1.0f + currentWidth_ - 1.0f);
            side *= width;

            // Convert back to L/R
            float outL = mid + side;
            float outR = mid - side;

            midScratch[2 * i] = outL;
            midScratch[2 * i + 1] = outR;
        }

        // Update side level for next frame
        float newSideLevel = 0.0f;
        for (size_t i = 0; i < frames; ++i) {
            float l = midScratch[2 * i];
            float r = midScratch[2 * i + 1];
            float side = 0.5f * (l - r);
            newSideLevel += side * side;
        }
        sideLevel_ = lerp(sideLevel_, std::sqrt(newSideLevel / static_cast<float>(frames)), smoothCoeff_);

        // Copy processed data back to output
        std::copy_n(midScratch.data(), nFloats, ioStereo.data());
        return {};
    }

    void reset() noexcept {
        targetWidth_ = 1.0f;
        currentWidth_ = 1.0f;
        smoothCoeff_ = 0.0f;
        midLevel_ = 0.0f;
        sideLevel_ = 0.0f;
        configured_ = false;
    }

private:
    float targetWidth_ = 1.0f;
    float smoothMs_ = 25.0f;
    float smoothCoeff_ = 0.0f;
    float currentWidth_ = 1.0f;
    float midLevel_ = 0.0f;
    float sideLevel_ = 0.0f;
    bool configured_ = false;

    FixedStereoScratch<MaxFrames> midScratch_{};
    FixedStereoScratch<MaxFrames> sideScratch_{};
};

static_assert(StereoOperator<MsWidthOperator<2048>>);

} // namespace rta::sfw::ops
