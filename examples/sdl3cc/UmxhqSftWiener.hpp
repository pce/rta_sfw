#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <span>
#include <stop_token>
#include <string_view>
#include <vector>

namespace rta::sfw_umx {

enum class StemId : uint8_t {
    Vocals = 0,
    Drums  = 1,
    Bass   = 2,
    Other  = 3,
    Count  = 4
};

constexpr size_t kNumStems = static_cast<size_t>(StemId::Count);

[[nodiscard]] constexpr std::string_view stemLabel(StemId id) noexcept {
    switch (id) {
        case StemId::Vocals: return "vocals";
        case StemId::Drums:  return "drums";
        case StemId::Bass:   return "bass";
        case StemId::Other:  return "other";
        default:             return "unknown";
    }
}

enum class UmxError : uint8_t {
    InvalidParams,
    EmptyInput,
    ChannelMismatch,
    Cancelled
};

struct StftConfig {
    size_t nFft = 4096;      // Power of two (UMX-HQ standard: 4096)
    size_t hopSize = 1024;   // UMX-HQ standard: 1024
    int wienerExponent = 1;  // Open-Unmix alpha exponent (typically 1)
    float wienerEps = 1e-10f;
    int wienerIterations = 1;
};

struct SeparatedStems {
    float sampleRate = 44100.0f;
    int channels = 2;
    std::array<std::vector<float>, kNumStems> stems{};
};

// Pluggable spectral mask estimator concept.
// Given `numFrames` STFT frames and `numBins` (= nFft/2 + 1) frequency bins per channel,
// `mixMag[frame * numBins + bin]` holds mixture magnitude (per channel), and
// `outMasks[stem][frame * numBins + bin]` receives target magnitude estimates >= 0.
template <typename Estimator>
concept MaskEstimator = requires(Estimator& est,
                                   std::span<const float> mixMagPerChannel,
                                   size_t numFrames,
                                   size_t numBins,
                                   int channelIndex,
                                   std::array<std::span<float>, kNumStems> outTargetMag,
                                   std::stop_token st) {
    { est.estimateTargetMagnitudes(mixMagPerChannel, numFrames, numBins, channelIndex, outTargetMag, st) }
        -> std::same_as<std::expected<void, UmxError>>;
};

// Example heuristic/baseline mask estimator (can be swapped out for a custom C++ NN/model).
class SpectralBandMaskEstimator {
public:
    explicit SpectralBandMaskEstimator(float sampleRate = 44100.0f, size_t nFft = 4096) noexcept
        : sampleRate_(sampleRate), nFft_(nFft) {}

    [[nodiscard]] std::expected<void, UmxError> estimateTargetMagnitudes(
        std::span<const float> mixMagPerChannel,
        size_t numFrames,
        size_t numBins,
        int /*channelIndex*/,
        std::array<std::span<float>, kNumStems> outTargetMag,
        std::stop_token st) const noexcept {
        if (mixMagPerChannel.size() < numFrames * numBins || numBins == 0) {
            return std::unexpected(UmxError::InvalidParams);
        }

        const float binHz = sampleRate_ / static_cast<float>(nFft_);

        for (size_t t = 0; t < numFrames; ++t) {
            if ((t & 31) == 0 && st.stop_requested()) {
                return std::unexpected(UmxError::Cancelled);
            }

            const size_t rowOffset = t * numBins;
            for (size_t k = 0; k < numBins; ++k) {
                const float hz = static_cast<float>(k) * binHz;
                const float mag = mixMagPerChannel[rowOffset + k];

                // Smooth spectral weighting across low/mid/high bands as a placeholder mask.
                const float bassW = (hz < 250.0f) ? 0.85f : (0.85f / (1.0f + (hz - 250.0f) / 180.0f));
                const float drumsW = 0.25f + 0.55f * std::exp(-std::pow((hz - 120.0f) / 900.0f, 2.0f))
                                   + 0.25f * ((hz > 4000.0f) ? 1.0f : 0.0f);
                const float vocalsW = 0.85f * std::exp(-std::pow((hz - 1400.0f) / 1600.0f, 2.0f));
                const float otherW = 0.45f;

                const size_t idx = rowOffset + k;
                outTargetMag[0][idx] = mag * vocalsW;
                outTargetMag[1][idx] = mag * drumsW;
                outTargetMag[2][idx] = mag * bassW;
                outTargetMag[3][idx] = mag * otherW;
            }
        }
        return {};
    }

private:
    float sampleRate_;
    size_t nFft_;
};

static_assert(MaskEstimator<SpectralBandMaskEstimator>);

// Radix-2 Cooley-Tukey FFT / IFFT helper (reusable plans, no per-frame allocation).
class Radix2Fft {
public:
    explicit Radix2Fft(size_t n) : n_(n), stages_(static_cast<size_t>(std::countr_zero(n))) {
        if (n < 2 || !std::has_single_bit(n)) {
            n_ = 0;
            stages_ = 0;
            return;
        }
        bitRev_.resize(n_);
        for (size_t i = 0; i < n_; ++i) {
            size_t rev = 0;
            size_t x = i;
            for (size_t b = 0; b < stages_; ++b) {
                rev = (rev << 1) | (x & 1u);
                x >>= 1;
            }
            bitRev_[i] = rev;
        }
    }

    [[nodiscard]] bool valid() const noexcept { return n_ >= 2 && std::has_single_bit(n_); }
    [[nodiscard]] size_t size() const noexcept { return n_; }

    // Forward real-to-complex DFT (full `n_` complex bins).
    void forwardReal(std::span<const float> realIn, std::vector<std::complex<float>>& specOut) const {
        if (!valid() || realIn.size() < n_) return;
        specOut.resize(n_);
        for (size_t i = 0; i < n_; ++i) {
            specOut[bitRev_[i]] = std::complex<float>{realIn[i], 0.0f};
        }
        runButterfly(specOut, /*inverse=*/false);
    }

    // Inverse complex-to-real DFT (normalized by 1/n_).
    void inverseToReal(std::span<const std::complex<float>> specIn, std::vector<float>& realOut) const {
        if (!valid() || specIn.size() < n_) return;
        std::vector<std::complex<float>> work(specIn.begin(), specIn.begin() + static_cast<std::ptrdiff_t>(n_));
        runButterfly(work, /*inverse=*/true);
        realOut.resize(n_);
        const float invN = 1.0f / static_cast<float>(n_);
        for (size_t i = 0; i < n_; ++i) {
            realOut[i] = work[i].real() * invN;
        }
    }

private:
    void runButterfly(std::vector<std::complex<float>>& data, bool inverse) const noexcept {
        const float sign = inverse ? 1.0f : -1.0f;
        for (size_t s = 1; s <= stages_; ++s) {
            const size_t m = size_t{1} << s;
            const size_t halfM = m >> 1;
            const float theta = sign * 2.0f * std::numbers::pi_v<float> / static_cast<float>(m);
            const std::complex<float> wStep{std::cos(theta), std::sin(theta)};

            for (size_t k = 0; k < n_; k += m) {
                std::complex<float> w{1.0f, 0.0f};
                for (size_t j = 0; j < halfM; ++j) {
                    const std::complex<float> t = w * data[k + j + halfM];
                    const std::complex<float> u = data[k + j];
                    data[k + j] = u + t;
                    data[k + j + halfM] = u - t;
                    w *= wStep;
                }
            }
        }
    }

    size_t n_ = 0;
    size_t stages_ = 0;
    std::vector<size_t> bitRev_;
};

// Reusable STFT + Wiener Masking + iSTFT processor for stereo audio.
template <MaskEstimator Estimator = SpectralBandMaskEstimator>
class UmxhqStftWienerProcessor {
public:
    UmxhqStftWienerProcessor(StftConfig cfg, Estimator estimator)
        : cfg_(cfg), estimator_(std::move(estimator)), fft_(cfg.nFft) {
        buildHannWindow();
    }

    [[nodiscard]] bool valid() const noexcept {
        return fft_.valid() && cfg_.hopSize > 0 && cfg_.hopSize <= cfg_.nFft;
    }

    // Separates an interleaved stereo buffer (`stereoInterleaved.size() == frames * 2`)
    // into 4 interleaved stereo stem buffers (`Vocals`, `Drums`, `Bass`, `Other`).
    [[nodiscard]] std::expected<SeparatedStems, UmxError> separateStereo(
        std::span<const float> stereoInterleaved,
        size_t totalFrames,
        float sampleRate,
        std::stop_token st = {}) {
        if (!valid() || sampleRate <= 0.0f) {
            return std::unexpected(UmxError::InvalidParams);
        }
        if (totalFrames == 0 || stereoInterleaved.size() < totalFrames * 2) {
            return std::unexpected(UmxError::EmptyInput);
        }

        const size_t nFft = cfg_.nFft;
        const size_t hop = cfg_.hopSize;
        const size_t numBins = nFft / 2 + 1;
        const size_t numFrames = 1 + (totalFrames + nFft) / hop;

        // De-interleave L/R channels
        std::array<std::vector<float>, 2> chInput{
            std::vector<float>(totalFrames, 0.0f),
            std::vector<float>(totalFrames, 0.0f)
        };
        for (size_t f = 0; f < totalFrames; ++f) {
            chInput[0][f] = stereoInterleaved[f * 2];
            chInput[1][f] = stereoInterleaved[f * 2 + 1];
        }

        SeparatedStems result{
            .sampleRate = sampleRate,
            .channels = 2
        };
        for (auto& stemBuf : result.stems) {
            stemBuf.assign(totalFrames * 2, 0.0f);
        }

        // Process each channel through STFT -> Estimator -> Wiener Filter -> iSTFT
        for (int ch = 0; ch < 2; ++ch) {
            if (st.stop_requested()) {
                return std::unexpected(UmxError::Cancelled);
            }

            std::vector<std::vector<std::complex<float>>> stftFrames(
                numFrames, std::vector<std::complex<float>>(nFft, {0.0f, 0.0f}));
            std::vector<float> mixMag(numFrames * numBins, 0.0f);

            std::vector<float> windowed(nFft, 0.0f);
            std::vector<std::complex<float>> spec(nFft);

            for (size_t t = 0; t < numFrames; ++t) {
                if ((t & 15) == 0 && st.stop_requested()) {
                    return std::unexpected(UmxError::Cancelled);
                }

                const std::ptrdiff_t startSample =
                    static_cast<std::ptrdiff_t>(t * hop) - static_cast<std::ptrdiff_t>(nFft / 2);

                for (size_t i = 0; i < nFft; ++i) {
                    const std::ptrdiff_t idx = startSample + static_cast<std::ptrdiff_t>(i);
                    const float s = (idx >= 0 && static_cast<size_t>(idx) < totalFrames)
                                        ? chInput[static_cast<size_t>(ch)][static_cast<size_t>(idx)]
                                        : 0.0f;
                    windowed[i] = s * hann_[i];
                }

                fft_.forwardReal(windowed, spec);
                stftFrames[t] = spec;

                for (size_t k = 0; k < numBins; ++k) {
                    mixMag[t * numBins + k] = std::abs(spec[k]);
                }
            }

            // Target magnitude estimates per stem
            std::array<std::vector<float>, kNumStems> targetMagStorage{};
            std::array<std::span<float>, kNumStems> targetMagSpans{};
            for (size_t s = 0; s < kNumStems; ++s) {
                targetMagStorage[s].assign(numFrames * numBins, 0.0f);
                targetMagSpans[s] = targetMagStorage[s];
            }

            if (auto estRes = estimator_.estimateTargetMagnitudes(
                    mixMag, numFrames, numBins, ch, targetMagSpans, st);
                !estRes) {
                return std::unexpected(estRes.error());
            }

            // Wiener masking + iSTFT overlap-add per stem
            std::array<std::vector<float>, kNumStems> olaAccum{};
            std::array<std::vector<float>, kNumStems> normAccum{};
            const size_t padLen = totalFrames + 2 * nFft;
            for (size_t s = 0; s < kNumStems; ++s) {
                olaAccum[s].assign(padLen, 0.0f);
                normAccum[s].assign(padLen, 0.0f);
            }

            std::vector<std::complex<float>> maskedSpec(nFft, {0.0f, 0.0f});
            std::vector<float> timeFrame(nFft, 0.0f);

            for (size_t t = 0; t < numFrames; ++t) {
                if ((t & 15) == 0 && st.stop_requested()) {
                    return std::unexpected(UmxError::Cancelled);
                }

                const size_t row = t * numBins;
                for (size_t s = 0; s < kNumStems; ++s) {
                    std::ranges::fill(maskedSpec, std::complex<float>{0.0f, 0.0f});

                    for (size_t k = 0; k < numBins; ++k) {
                        const float yMag = std::max(mixMag[row + k], cfg_.wienerEps);
                        const float vEst = std::pow(std::max(targetMagStorage[s][row + k], 0.0f),
                                                    static_cast<float>(cfg_.wienerExponent));

                        // Sum of estimated sources in this bin (Wiener denominator)
                        float denom = cfg_.wienerEps;
                        for (size_t j = 0; j < kNumStems; ++j) {
                            denom += std::pow(std::max(targetMagStorage[j][row + k], 0.0f),
                                              static_cast<float>(cfg_.wienerExponent));
                        }

                        // Soft Wiener ratio mask * mixture magnitude
                        const float mask = std::clamp(vEst / denom, 0.0f, 1.0f);
                        const float scale = (mask * yMag) / yMag; // = mask; kept explicit for clarity
                        maskedSpec[k] = stftFrames[t][k] * scale;

                        // Mirror conjugate bins for real iSTFT
                        if (k > 0 && k + 1 < nFft && (nFft - k) != k) {
                            maskedSpec[nFft - k] = std::conj(maskedSpec[k]);
                        }
                    }

                    fft_.inverseToReal(maskedSpec, timeFrame);

                    const size_t center = t * hop;
                    for (size_t i = 0; i < nFft; ++i) {
                        const size_t outIdx = center + i;
                        if (outIdx < padLen) {
                            const float w = hann_[i];
                            olaAccum[s][outIdx] += timeFrame[i] * w;
                            normAccum[s][outIdx] += w * w;
                        }
                    }
                }
            }

            // Trim center offset (`nFft / 2`) and write back into interleaved stereo stem buffers
            const size_t trimOffset = nFft / 2;
            for (size_t s = 0; s < kNumStems; ++s) {
                for (size_t f = 0; f < totalFrames; ++f) {
                    const size_t pIdx = trimOffset + f;
                    const float wSum = (pIdx < normAccum[s].size()) ? normAccum[s][pIdx] : 0.0f;
                    const float sample = (wSum > 1e-6f) ? (olaAccum[s][pIdx] / wSum) : 0.0f;
                    result.stems[s][f * 2 + static_cast<size_t>(ch)] = sample;
                }
            }
        }

        return result;
    }

private:
    void buildHannWindow() {
        hann_.resize(cfg_.nFft, 0.0f);
        if (cfg_.nFft <= 1) return;
        for (size_t i = 0; i < cfg_.nFft; ++i) {
            hann_[i] = 0.5f * (1.0f - std::cos(2.0f * std::numbers::pi_v<float> *
                                              static_cast<float>(i) /
                                              static_cast<float>(cfg_.nFft)));
        }
    }

    StftConfig cfg_{};
    Estimator estimator_{};
    Radix2Fft fft_;
    std::vector<float> hann_;
};

} // namespace rta::sfw_umx