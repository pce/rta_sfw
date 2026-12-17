#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>


#include "rtacc/RtaSfwOps.hpp"
#include "rtacc/RtaOperatorCore.hpp"


namespace rtacc {

enum class SidechainSource : uint8_t {
    SelfKey,      // Keyed from the input signal itself
    ExternalSpan, // Keyed from an explicitly supplied sidechain stereo span
    LowBandKey    // Keyed from low-frequency energy (< ~140 Hz) for kick/sub pumping
};

struct NewYorkCompConfig {
    float thresholdDb = -24.0f;   // Heavy NY-style threshold
    float ratio = 8.0f;           // High compression ratio (e.g., 6:1 to 20:1)
    float kneeDb = 6.0f;          // Soft knee for smooth transient pumping
    float attackMs = 3.0f;
    float releaseMs = 90.0f;
    float makeupDb = 6.0f;        // Compensate gain reduction on the wet parallel branch
    float parallelMix = 0.35f;    // 0.0 = dry only, 1.0 = full compressed wet
    float drive = 1.15f;          // Subtle saturation on the crushed parallel branch

    // Optional sidechain ducking applied to the parallel (wet) branch or dry branch
    SidechainSource scSource = SidechainSource::SelfKey;
    float scThresholdDb = -18.0f;
    float scDuckDepth = 0.0f;     // 0.0 = off, 0.0..1.0 = how much sidechain ducks wet branch
    float scAttackMs = 1.5f;
    float scReleaseMs = 110.0f;
    float scLowpassHz = 140.0f;
};

template <size_t MaxFrames = 2048>
class NewYorkCompressionOp {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    explicit NewYorkCompressionOp(std::string_view label = "NewYorkComp",
                                  NewYorkCompConfig cfg = {}) noexcept
        : name_(label), cfg_(cfg) {}

    [[nodiscard]] constexpr std::string_view name() const noexcept { return name_; }
    [[nodiscard]] constexpr float sampleRate() const noexcept { return sampleRate_; }
    [[nodiscard]] constexpr int channels() const noexcept { return 2; }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
            return std::unexpected(OpError::InvalidSampleRate);
        }
        if (channels != 2) {
            return std::unexpected(OpError::InvalidChannels);
        }

        sampleRate_ = sampleRate;
        recomputeCoeffs();
        reset();
        configured_ = true;
        return {};
    }

    void reset() noexcept {
        compEnvDb_ = 0.0f;
        scEnvDb_ = 0.0f;
        scLpZ1L_ = scLpZ1R_ = 0.0f;
    }

    void setConfig(NewYorkCompConfig cfg) noexcept {
        cfg_ = cfg;
        if (configured_) {
            recomputeCoeffs();
        }
    }

    void setParallelMix(float mix01) noexcept {
        cfg_.parallelMix = std::clamp(mix01, 0.0f, 1.0f);
    }

    // Standard StereoOperator entry point (self-keyed or low-band keyed).
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        return processWithSidechain(ioStereo, frames, std::span<const float>{});
    }

    // Zero-copy entry point with an explicit external stereo sidechain buffer.
    [[nodiscard]] OpResult<void> processWithSidechain(std::span<float> ioStereo,
                                                      size_t frames,
                                                      std::span<const float> sidechainStereo) noexcept {
        if (!configured_) {
            return std::unexpected(OpError::NotConfigured);
        }
        if (frames > MaxFrames || ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        if (frames == 0) {
            return {};
        }

        const bool hasExtSc = (cfg_.scSource == SidechainSource::ExternalSpan) &&
                              (sidechainStereo.size() >= frames * 2);

        auto wet = wetScratch_.spanForFrames(frames);
        const size_t nFloats = frames * 2;
        std::copy_n(ioStereo.data(), nFloats, wet.data());

        const float threshDb = cfg_.thresholdDb;
        const float ratio = std::max(1.0f, cfg_.ratio);
        const float kneeDb = std::max(0.0f, cfg_.kneeDb);
        const float halfKnee = 0.5f * kneeDb;
        const float makeupLin = std::pow(10.0f, cfg_.makeupDb / 20.0f);
        const float wetMix = std::clamp(cfg_.parallelMix, 0.0f, 1.0f);
        const float dryMix = 1.0f - wetMix;
        const float drive = std::max(0.1f, cfg_.drive);

        const float scThreshDb = cfg_.scThresholdDb;
        const float scDepth = std::clamp(cfg_.scDuckDepth, 0.0f, 1.0f);

        float envDb = compEnvDb_;
        float scEnv = scEnvDb_;
        float lpL = scLpZ1L_;
        float lpR = scLpZ1R_;

        for (size_t i = 0; i < frames; ++i) {
            const float dryL = ioStereo[2 * i];
            const float dryR = ioStereo[2 * i + 1];

            // 1. Detector level for NY compression (from dry signal)
            const float peakLin = std::max({std::abs(dryL), std::abs(dryR), 1e-9f});
            const float inDb = 20.0f * std::log10(peakLin);

            float overDb = 0.0f;
            if (kneeDb > 0.0f && inDb > (threshDb - halfKnee) && inDb < (threshDb + halfKnee)) {
                const float x = inDb - threshDb + halfKnee;
                overDb = (x * x) / (2.0f * kneeDb);
            } else if (inDb > threshDb) {
                overDb = inDb - threshDb;
            }

            // Target gain reduction in dB (negative when compressing)
            const float targetGrDb = -overDb * (1.0f - 1.0f / ratio);
            const float coeff = (targetGrDb < envDb) ? atkCoeff_ : relCoeff_;
            envDb += coeff * (targetGrDb - envDb);

            const float compGainLin = std::pow(10.0f, envDb / 20.0f) * makeupLin;

            // 2. Optional sidechain detector (external bus, low-band key, or self)
            float scDuckGain = 1.0f;
            if (scDepth > 0.0f) {
                float scL = dryL;
                float scR = dryR;

                if (hasExtSc) {
                    scL = sidechainStereo[2 * i];
                    scR = sidechainStereo[2 * i + 1];
                } else if (cfg_.scSource == SidechainSource::LowBandKey) {
                    lpL += scLpCoeff_ * (dryL - lpL);
                    lpR += scLpCoeff_ * (dryR - lpR);
                    scL = lpL;
                    scR = lpR;
                }

                const float scPeak = std::max({std::abs(scL), std::abs(scR), 1e-9f});
                const float scDb = 20.0f * std::log10(scPeak);
                const float scOver = std::max(0.0f, scDb - scThreshDb);
                const float scCoeff = (scOver > scEnv) ? scAtkCoeff_ : scRelCoeff_;
                scEnv += scCoeff * (scOver - scEnv);

                // Map envelope overshoot smoothly into a ducking factor on the wet branch
                const float duckAmt = std::clamp(scEnv / 18.0f, 0.0f, 1.0f) * scDepth;
                scDuckGain = 1.0f - duckAmt;
            }

            // 3. Crush + soft-clip wet signal, then blend with untouched dry signal
            const float crushedL = fastSoftClipTanh(wet[2 * i] * compGainLin, drive) * scDuckGain;
            const float crushedR = fastSoftClipTanh(wet[2 * i + 1] * compGainLin, drive) * scDuckGain;

            ioStereo[2 * i] = dryL * dryMix + crushedL * wetMix;
            ioStereo[2 * i + 1] = dryR * dryMix + crushedR * wetMix;
        }

        compEnvDb_ = envDb;
        scEnvDb_ = scEnv;
        scLpZ1L_ = lpL;
        scLpZ1R_ = lpR;
        return {};
    }

private:
    void recomputeCoeffs() noexcept {
        atkCoeff_ = smoothCoeffFromMs(cfg_.attackMs, sampleRate_);
        relCoeff_ = smoothCoeffFromMs(cfg_.releaseMs, sampleRate_);
        scAtkCoeff_ = smoothCoeffFromMs(cfg_.scAttackMs, sampleRate_);
        scRelCoeff_ = smoothCoeffFromMs(cfg_.scReleaseMs, sampleRate_);

        // 1-pole lowpass coefficient for low-band sidechain keying
        const float clampedFc = std::clamp(cfg_.scLowpassHz, 20.0f, 0.45f * sampleRate_);
        const float rc = 1.0f / (2.0f * 3.14159265358979323846f * clampedFc);
        const float dt = 1.0f / sampleRate_;
        scLpCoeff_ = dt / (rc + dt);
    }

    std::string_view name_;
    NewYorkCompConfig cfg_{};
    float sampleRate_ = 48000.0f;
    bool configured_ = false;

    float atkCoeff_ = 1.0f;
    float relCoeff_ = 1.0f;
    float scAtkCoeff_ = 1.0f;
    float scRelCoeff_ = 1.0f;
    float scLpCoeff_ = 1.0f;

    float compEnvDb_ = 0.0f;
    float scEnvDb_ = 0.0f;
    float scLpZ1L_ = 0.0f;
    float scLpZ1R_ = 0.0f;

    FixedStereoScratch<MaxFrames> wetScratch_{};
};

static_assert(StereoOperator<NewYorkCompressionOp<2048>>);

} // namespace rtacc
