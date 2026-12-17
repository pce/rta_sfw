#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>


#include "rtacc/RtaSfwOps.hpp"
#include "rtacc/RtaOperatorCore.hpp"



namespace rtacc {

struct ResamplerConfig {
    float srcSampleRate = 44100.0f;
    float dstSampleRate = 48000.0f;
};

// Zero-virtual-dispatch, SDL3-agnostic C++23 stereo resampler operator.
// Uses cubic Catmull-Rom / Hermite interpolation across interleaved stereo frames.
template <size_t MaxInFrames = 2048, size_t MaxOutFrames = 4096>
class StereoResamplerOp {
    static_assert(MaxInFrames >= 4, "MaxInFrames must be >= 4 for 4-tap interpolation");
    static_assert(MaxOutFrames > 0, "MaxOutFrames must be > 0");

public:
    explicit StereoResamplerOp(std::string_view label = "StereoResampler",
                             ResamplerConfig cfg = {}) noexcept
        : name_(label), cfg_(cfg) {
        updateRatio();
    }

    [[nodiscard]] constexpr std::string_view name() const noexcept { return name_; }
    [[nodiscard]] constexpr float sampleRate() const noexcept { return dstSampleRate_; }
    [[nodiscard]] constexpr int channels() const noexcept { return 2; }

    // Configures output sample rate (`sampleRate`) and channel count (`channels == 2`).
    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
            return std::unexpected(OpError::InvalidSampleRate);
        }
        if (channels != 2) {
            return std::unexpected(OpError::InvalidChannels);
        }
        dstSampleRate_ = sampleRate;
        cfg_.dstSampleRate = sampleRate;
        updateRatio();
        reset();
        configured_ = true;
        return {};
    }

    void setSourceSampleRate(float srcSampleRate) noexcept {
        if (srcSampleRate > 0.0f && std::isfinite(srcSampleRate)) {
            cfg_.srcSampleRate = srcSampleRate;
            updateRatio();
        }
    }

    [[nodiscard]] constexpr float ratio() const noexcept { return ratio_; }
    [[nodiscard]] constexpr size_t lastOutputFrames() const noexcept { return lastOutFrames_; }

    void reset() noexcept {
        phase_ = 0.0;
        histL_.fill(0.0f);
        histR_.fill(0.0f);
        histCount_ = 0;
        lastOutFrames_ = 0;
    }

    // Resamples from `inStereo` (`inFrames` stereo pairs) into `outStereo` (`maxOutFrames` max).
    // Returns number of stereo frames written to `outStereo`.
    [[nodiscard]] OpResult<size_t> resample(std::span<const float> inStereo,
                                            size_t inFrames,
                                            std::span<float> outStereo,
                                            size_t maxOutFrames) noexcept {
        if (!configured_) {
            return std::unexpected(OpError::NotConfigured);
        }
        if (inFrames > MaxInFrames || inStereo.size() < inFrames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        const size_t capOut = std::min(maxOutFrames, MaxOutFrames);
        if (outStereo.size() < capOut * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        if (inFrames == 0 || capOut == 0) {
            lastOutFrames_ = 0;
            return size_t{0};
        }

        // Build contiguous window: [3 previous tail frames][inFrames current frames]
        // Indices in `ring`:
        //   0, 1, 2 -> previous tail
        //   3 .. 3 + inFrames - 1 -> current input
        const size_t totalAvail = 3 + inFrames;
        for (size_t k = 0; k < 3; ++k) {
            winL_[k] = histL_[k];
            winR_[k] = histR_[k];
        }
        for (size_t i = 0; i < inFrames; ++i) {
            winL_[3 + i] = inStereo[2 * i];
            winR_[3 + i] = inStereo[2 * i + 1];
        }

        // We sample at `pos = 1.0 + phase_`, so we need `pos + 2 < totalAvail`
        // (i.e. `phase_ + 3.0 < static_cast<double>(totalAvail)`).
        const double maxPhase = static_cast<double>(totalAvail) - 3.0;
        if (maxPhase < 0.0) {
            // Fewer than 4 total samples available; save tail and produce 0 frames this block.
            saveTail(winL_, winR_, totalAvail);
            lastOutFrames_ = 0;
            return size_t{0};
        }

        const double step = static_cast<double>(ratio_);
        size_t outIdx = 0;

        while (outIdx < capOut && phase_ <= maxPhase) {
            // Center index `idx` inside `win` (`idx >= 1` and `idx + 2 < totalAvail`)
            const double samplePos = 1.0 + phase_;
            const size_t idx = static_cast<size_t>(samplePos);
            const float frac = static_cast<float>(samplePos - static_cast<double>(idx));

            outStereo[2 * outIdx] = hermite4(
                winL_[idx - 1], winL_[idx], winL_[idx + 1], winL_[idx + 2], frac);
            outStereo[2 * outIdx + 1] = hermite4(
                winR_[idx - 1], winR_[idx], winR_[idx + 1], winR_[idx + 2], frac);

            ++outIdx;
            phase_ += step;
        }

        // Advance phase relative to the `inFrames` consumed, keeping fractional remainder
        const double consumedFrames = static_cast<double>(inFrames);
        if (phase_ >= consumedFrames) {
            phase_ -= consumedFrames;
            if (phase_ < 0.0) phase_ = 0.0;
        } else {
            // Keep sub-frame alignment across block boundary
            phase_ = std::max(0.0, phase_);
        }

        saveTail(winL_, winR_, totalAvail);
        lastOutFrames_ = outIdx;
        return outIdx;
    }

    // `StereoOperator` interface: resamples `frames` in-place into `ioStereo` (up to `MaxOutFrames`).
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        if (!configured_) {
            return std::unexpected(OpError::NotConfigured);
        }
        if (frames > MaxInFrames || frames > MaxOutFrames || ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        if (frames == 0) {
            lastOutFrames_ = 0;
            return {};
        }

        const size_t nFloats = frames * 2;
        std::span<float> inCopy{inScratch_.data(), nFloats};
        std::copy_n(ioStereo.data(), nFloats, inCopy.data());

        std::span<float> outWork{outScratch_.data(), MaxOutFrames * 2};
        auto res = resample(inCopy, frames, outWork, frames);
        if (!res) {
            return std::unexpected(res.error());
        }

        const size_t produced = *res;
        std::copy_n(outWork.data(), produced * 2, ioStereo.data());
        if (produced < frames) {
            std::ranges::fill(ioStereo.subspan(produced * 2, (frames - produced) * 2), 0.0f);
        }
        return {};
    }

private:
    void updateRatio() noexcept {
        if (cfg_.srcSampleRate > 0.0f && cfg_.dstSampleRate > 0.0f) {
            ratio_ = cfg_.srcSampleRate / cfg_.dstSampleRate;
        } else {
            ratio_ = 1.0f;
        }
    }

    void saveTail(const std::array<float, MaxInFrames + 3>& l,
                  const std::array<float, MaxInFrames + 3>& r,
                  size_t totalAvail) noexcept {
        if (totalAvail >= 3) {
            for (size_t k = 0; k < 3; ++k) {
                histL_[k] = l[totalAvail - 3 + k];
                histR_[k] = r[totalAvail - 3 + k];
            }
            histCount_ = 3;
        }
    }

    // 4-point, 3rd-order Hermite interpolator (`t` in [0, 1] between `y1` and `y2`)
    [[nodiscard]] static constexpr float hermite4(float y0, float y1, float y2, float y3,
                                                  float t) noexcept {
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    std::string_view name_;
    ResamplerConfig cfg_{};
    float dstSampleRate_ = 48000.0f;
    float ratio_ = 1.0f;
    double phase_ = 0.0;
    size_t lastOutFrames_ = 0;
    size_t histCount_ = 0;
    bool configured_ = false;

    std::array<float, 3> histL_{};
    std::array<float, 3> histR_{};
    std::array<float, MaxInFrames + 3> winL_{};
    std::array<float, MaxInFrames + 3> winR_{};

    alignas(32) std::array<float, MaxInFrames * 2> inScratch_{};
    alignas(32) std::array<float, MaxOutFrames * 2> outScratch_{};
};

static_assert(StereoOperator<StereoResamplerOp<2048, 4096>>);

} // namespace rtacc
