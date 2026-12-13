#pragma once

#include "BiquadOperator.hpp"
#include "MsWidthOperator.hpp"
#include "RtaOperatorCore.hpp"
#include "SweetSpotOperator.hpp"

namespace rta::sfw::ops {

struct TopographicSignificators {
    float subRms = 0.0f;
    float bodyRms = 0.0f;
    float airRms = 0.0f;
    float kickEnv = 0.0f;
};

struct MatrixWeights {
    float subToBodyDuck = 0.20f;
    float kickToSubDuck = 0.10f;
    float kickToBodyDuck = 0.15f;
    float bodyToAirWidth = 0.0f;
    float kickToAirWidth = 0.0f;
};

enum class PresetId : uint8_t {
    Studio54 = 0,
    TechnoPumper = 1
};

template <size_t MaxFrames = 2048>
class TopographicGraphOp {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "TopographicGraph";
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

        // Configure sub-operator chain
        if (auto r = subLpf_.configure(sampleRate_, 2); !r) return r;
        if (auto r = bodyHpf_.configure(sampleRate_, 2); !r) return r;
        if (auto r = bodyLpf_.configure(sampleRate_, 2); !r) return r;
        if (auto r = airHpf_.configure(sampleRate_, 2); !r) return r;

        // Configure air width operator
        if (auto r = airWidth_.configure(sampleRate_, 2); !r) return r;

        // Configure sweet spot protector
        if (auto r = protector_.configure(sampleRate_, 2); !r) return r;

        // Initialize gains and state
        subGain_ = 1.0f;
        bodyGain_ = 1.0f;
        airGain_ = 1.0f;
        sig_ = {};
        configured_ = true;

        applyPreset(presetId_);
        setFlight(flightTilt_);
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

        // Use scratch buffers for zero-copy band processing
        auto subSpan = subScratch_.spanForFrames(frames);
        auto bodySpan = bodyScratch_.spanForFrames(frames);
        auto airSpan = airScratch_.spanForFrames(frames);

        const size_t nFloats = frames * 2;
        std::copy_n(ioStereo.data(), nFloats, subSpan.data());
        std::copy_n(ioStereo.data(), nFloats, bodySpan.data());
        std::copy_n(ioStereo.data(), nFloats, airSpan.data());

        // 1. Isolate frequency bands
        if (auto r = subLpf_.processInPlace(subSpan, frames); !r) return r;
        if (auto r = bodyHpf_.processInPlace(bodySpan, frames); !r) return r;
        if (auto r = bodyLpf_.processInPlace(bodySpan, frames); !r) return r;
        if (auto r = airHpf_.processInPlace(airSpan, frames); !r) return r;

        // 2. Measure significators (RMS energy per band)
        float subSq = 0.0f, bodySq = 0.0f, airSq = 0.0f;
        for (size_t i = 0; i < frames; ++i) {
            const float sl = subSpan[2 * i], sr = subSpan[2 * i + 1];
            const float bl = bodySpan[2 * i], br = bodySpan[2 * i + 1];
            const float al = airSpan[2 * i], ar = airSpan[2 * i + 1];

            subSq += 0.5f * (sl * sl + sr * sr);
            bodySq += 0.5f * (bl * bl + br * br);
            airSq += 0.5f * (al * al + ar * ar);
        }

        const float invN = 1.0f / static_cast<float>(frames);
        sig_.subRms = std::sqrt(subSq * invN);
        sig_.bodyRms = std::sqrt(bodySq * invN);
        sig_.airRms = std::sqrt(airSq * invN);

        // Kick envelope detection (transient energy)
        float impulse = 0.7f * sig_.subRms + 0.3f * sig_.bodyRms;
        if (impulse > sig_.kickEnv) {
            sig_.kickEnv += 0.4f * (impulse - sig_.kickEnv);
        } else {
            sig_.kickEnv *= 0.85f;
        }

        // 3. Apply cross-modulation matrix
        const float subDuck = sig_.kickEnv * matrix_.kickToSubDuck;
        const float bodyDuck = sig_.subRms * matrix_.subToBodyDuck + sig_.kickEnv * matrix_.kickToBodyDuck;

        // 4. Calculate target gains based on flight perspective
        const float targetSubGain = std::max(0.25f, 1.0f - subDuck);
        const float targetBodyGain = std::max(0.25f, (1.0f - bodyDuck) * (1.0f - 0.15f * flightTilt_));
        const float targetAirGain = 1.0f + 0.25f * flightTilt_;

        // Smooth gain transitions
        subGain_ += 0.2f * (targetSubGain - subGain_);
        bodyGain_ += 0.2f * (targetBodyGain - bodyGain_);
        airGain_ += 0.2f * (targetAirGain - airGain_);

        // 5. Update air width based on body energy and kick transients
        const float dynWidth = std::clamp(
            (1.0f + 0.6f * flightTilt_) +
                sig_.bodyRms * matrix_.bodyToAirWidth +
                sig_.kickEnv * matrix_.kickToAirWidth,
            0.0f, 2.0f);
        airWidth_.setTargetWidth(dynWidth);

        // 6. Apply mid/side width to air band
        if (auto r = airWidth_.processInPlace(airSpan, frames); !r) return r;

        // 7. Sum bands back into zero-copy target span
        for (size_t i = 0; i < frames; ++i) {
            ioStereo[2 * i] =
                subSpan[2 * i] * subGain_ +
                bodySpan[2 * i] * bodyGain_ +
                airSpan[2 * i] * airGain_;
            ioStereo[2 * i + 1] =
                subSpan[2 * i + 1] * subGain_ +
                bodySpan[2 * i + 1] * bodyGain_ +
                airSpan[2 * i + 1] * airGain_;
        }

        // 8. Apply sweet spot protector (limiter + soft clipper)
        return protector_.processInPlace(ioStereo, frames);
    }

    void reset() noexcept {
        if (!configured_) return;
        subLpf_.reset();
        bodyHpf_.reset();
        bodyLpf_.reset();
        airHpf_.reset();
        airWidth_.reset();
        protector_.reset();
        subGain_ = 1.0f;
        bodyGain_ = 1.0f;
        airGain_ = 1.0f;
        sig_ = {};
    }

    void applyPreset(PresetId presetId) noexcept {
        presetId_ = presetId;
        if (presetId == PresetId::TechnoPumper) {
            matrix_.subToBodyDuck = 0.25f;
            matrix_.kickToSubDuck = 0.35f;
            matrix_.kickToBodyDuck = 0.45f;
            airWidth_.setTargetWidth(1.25f);
        } else {
            matrix_.subToBodyDuck = 0.20f;
            matrix_.kickToSubDuck = 0.10f;
            matrix_.kickToBodyDuck = 0.15f;
            airWidth_.setTargetWidth(1.10f);
        }
    }

    void setFlight(float flight01) noexcept {
        flightTilt_ = std::clamp(flight01, 0.0f, 1.0f);
        airWidth_.setTargetWidth(1.0f + 0.6f * flightTilt_);
    }

    void setAirWidth(float width) noexcept {
        airWidth_.setTargetWidth(std::clamp(width, 0.0f, 2.0f));
    }

    void setMatrixWeights(MatrixWeights weights) noexcept {
        matrix_ = weights;
    }

    [[nodiscard]] const TopographicSignificators& significators() const noexcept {
        return sig_;
    }

private:
    std::string_view name_ = "TopographicGraph";
    float sampleRate_ = 48000.0f;
    PresetId presetId_ = PresetId::Studio54;
    float flightTilt_ = 0.0f;
    bool configured_ = false;

    BiquadOperator<MaxFrames> subLpf_;
    BiquadOperator<MaxFrames> bodyHpf_;
    BiquadOperator<MaxFrames> bodyLpf_;
    BiquadOperator<MaxFrames> airHpf_;
    MsWidthOperator<MaxFrames> airWidth_;
    SweetSpotOperator<MaxFrames> protector_;

    MatrixWeights matrix_{};
    TopographicSignificators sig_{};
    float subGain_ = 1.0f;
    float bodyGain_ = 1.0f;
    float airGain_ = 1.0f;

    FixedStereoScratch<MaxFrames> subScratch_{};
    FixedStereoScratch<MaxFrames> bodyScratch_{};
    FixedStereoScratch<MaxFrames> airScratch_{};
};

static_assert(StereoOperator<TopographicGraphOp<2048>>);

} // namespace rta::sfw::ops
