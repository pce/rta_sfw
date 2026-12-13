#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include "rta_sfw.h"

namespace rta::sfw::c23 {

enum class OperatorError : uint8_t {
    InvalidSampleRate,
    InvalidChannels,
    BufferTooSmall,
    NotConfigured
};

template <typename T = void>
using OpResult = std::expected<T, OperatorError>;

// Concept for any zero-copy in-place stereo DSP operator (SDL3-agnostic).
template <typename Op>
concept StereoOperator = requires(Op& op, const Op& cop, std::span<float> ioStereo,
                                  size_t frames, float sampleRate, int channels) {
    { cop.name() } -> std::convertible_to<std::string_view>;
    { cop.sampleRate() } -> std::convertible_to<float>;
    { cop.channels() } -> std::convertible_to<int>;
    { op.configure(sampleRate, channels) } -> std::same_as<OpResult<void>>;
    { op.processInPlace(ioStereo, frames) } -> std::same_as<OpResult<void>>;
    { op.reset() } -> std::noexcept;
};

// Bit-level inspection/conversion helper using C++23 std::bit_cast.
[[nodiscard]] constexpr uint32_t floatBits(float x) noexcept {
    return std::bit_cast<uint32_t>(x);
}

[[nodiscard]] constexpr float bitsFloat(uint32_t bits) noexcept {
    return std::bit_cast<float>(bits);
}

struct SignificatorSnapshot {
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
        rta_graph_init(&graph_, sampleRate_);
        rta_graph_apply_preset(&graph_, presetId_);
        rta_graph_set_flight(&graph_, flight_);
        configured_ = true;
        publishSignificators(graph_.sig);
        return {};
    }

    void reset() noexcept {
        if (!configured_) {
            return;
        }
        rta_graph_init(&graph_, sampleRate_);
        rta_graph_apply_preset(&graph_, presetId_);
        rta_graph_set_flight(&graph_, flight_);
        publishSignificators(graph_.sig);
    }

    // Mutates `ioStereo` in-place with zero heap allocations.
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        if (!configured_) {
            return std::unexpected(OperatorError::NotConfigured);
        }
        if (frames > MaxStereoFrames || ioStereo.size() < frames * 2) {
            return std::unexpected(OperatorError::BufferTooSmall);
        }
        if (frames == 0) {
            return {};
        }

        const size_t nFloats = frames * 2;
        std::span<float> work{scratch_.data(), nFloats};
        std::copy_n(ioStereo.data(), nFloats, work.data());

        rta_graph_process_block(&graph_, work.data(), frames);

        std::copy_n(work.data(), nFloats, ioStereo.data());
        publishSignificators(graph_.sig);
        return {};
    }

    void setPreset(int presetId) noexcept {
        presetId_ = presetId;
        if (configured_) {
            rta_graph_apply_preset(&graph_, presetId_);
        }
    }

    void setFlight(float flight01) noexcept {
        flight_ = std::clamp(flight01, 0.0f, 1.0f);
        if (configured_) {
            rta_graph_set_flight(&graph_, flight_);
        }
    }

    void setAirWidth(float width, float smoothMs = 25.0f) noexcept {
        if (!configured_) {
            return;
        }
        const float clamped = std::clamp(width, 0.0f, 2.0f);
        rta_ms_width_init(&graph_.air_width, graph_.air_width.cur_width, smoothMs, sampleRate_);
        rta_ms_width_set_target(&graph_.air_width, clamped);
    }

    // Lock-free atomic read safe from UI/control threads.
    [[nodiscard]] SignificatorSnapshot significators() const noexcept {
        return SignificatorSnapshot{
            .subRms = subRms_.load(std::memory_order_relaxed),
            .bodyRms = bodyRms_.load(std::memory_order_relaxed),
            .airRms = airRms_.load(std::memory_order_relaxed),
            .kickEnv = kickEnv_.load(std::memory_order_relaxed)
        };
    }

private:
    void publishSignificators(const RtaSignificators& sig) noexcept {
        subRms_.store(sig.sub_rms, std::memory_order_relaxed);
        bodyRms_.store(sig.body_rms, std::memory_order_relaxed);
        airRms_.store(sig.air_rms, std::memory_order_relaxed);
        kickEnv_.store(sig.kick_env, std::memory_order_relaxed);
    }

    std::string_view name_;
    float sampleRate_ = 48000.0f;
    int presetId_ = 0;
    float flight_ = 0.0f;
    bool configured_ = false;

    RtaTopographicGraph graph_{};
    alignas(32) std::array<float, kMaxFloats> scratch_{};

    std::atomic<float> subRms_{0.0f};
    std::atomic<float> bodyRms_{0.0f};
    std::atomic<float> airRms_{0.0f};
    std::atomic<float> kickEnv_{0.0f};
};

// Compile-time operator chain with zero virtual calls and short-circuiting `std::expected`.
template <StereoOperator... Ops>
class OperatorPipeline {
public:
    explicit OperatorPipeline(Ops... ops) noexcept : ops_(std::move(ops)...) {}

    [[nodiscard]] constexpr std::string_view name() const noexcept { return "OperatorPipeline"; }

    [[nodiscard]] float sampleRate() const noexcept {
        if constexpr (sizeof...(Ops) > 0) {
            return std::get<0>(ops_).sampleRate();
        } else {
            return 48000.0f;
        }
    }

    [[nodiscard]] int channels() const noexcept {
        if constexpr (sizeof...(Ops) > 0) {
            return std::get<0>(ops_).channels();
        } else {
            return 2;
        }
    }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        OpResult<void> status{};
        std::apply([&](auto&... op) {
            ((status = status.and_then([&]() { return op.configure(sampleRate, channels); })), ...);
        }, ops_);
        return status;
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        OpResult<void> status{};
        std::apply([&](auto&... op) {
            ((status = status.and_then([&]() { return op.processInPlace(ioStereo, frames); })), ...);
        }, ops_);
        return status;
    }

    void reset() noexcept {
        std::apply([](auto&... op) { (op.reset(), ...); }, ops_);
    }

    template <size_t Index>
        requires (Index < sizeof...(Ops))
    [[nodiscard]] constexpr auto& at() noexcept {
        return std::get<Index>(ops_);
    }

private:
    std::tuple<Ops...> ops_;
};

static_assert(StereoOperator<TopographicGraphOperator<2048>>);
static_assert(StereoOperator<OperatorPipeline<TopographicGraphOperator<2048>>>);

} // namespace rta::sfw::c23