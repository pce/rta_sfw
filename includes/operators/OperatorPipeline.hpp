#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include "RtaOperatorCore.hpp"

namespace rta::sfw::ops {

// Zero-overhead compile-time pipeline of StereoOperator instances.
// Uses std::tuple and fold expressions for static polymorphism (no virtual calls).
// All operators must share the same sample rate and channel count.

template <StereoOperator... Ops>
class OperatorPipeline {
public:
    // Construct pipeline from operator instances (move semantics)
    template <typename... OpTypes>
    explicit OperatorPipeline(OpTypes... ops) noexcept : ops_(std::move(ops)...) {}

    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return "OperatorPipeline";
    }

    [[nodiscard]] constexpr float sampleRate() const noexcept {
        if constexpr (sizeof...(Ops) > 0) {
            return std::get<0>(ops_).sampleRate();
        } else {
            return 48000.0f;
        }
    }

    [[nodiscard]] constexpr int channels() const noexcept {
        if constexpr (sizeof...(Ops) > 0) {
            return std::get<0>(ops_).channels();
        } else {
            return 2;
        }
    }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        OpResult<void> res{};
        std::apply([&](auto&... op) {
            ((res = res.and_then([&]() { return op.configure(sampleRate, channels); })), ...);
        }, ops_);
        return res;
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        OpResult<void> res{};
        std::apply([&](auto&... op) {
            ((res = res.and_then([&]() { return op.processInPlace(ioStereo, frames); })), ...);
        }, ops_);
        return res;
    }

    void reset() noexcept {
        std::apply([](auto&... op) { (op.reset(), ...); }, ops_);
    }

    // Access operator at compile-time index
    template <size_t Index>
        requires (Index < sizeof...(Ops))
    [[nodiscard]] constexpr auto& at() noexcept {
        return std::get<Index>(ops_);
    }

    template <size_t Index>
        requires (Index < sizeof...(Ops))
    [[nodiscard]] constexpr const auto& at() const noexcept {
        return std::get<Index>(ops_);
    }

    // Get number of operators in pipeline
    [[nodiscard]] constexpr size_t operatorSize() const noexcept {
        return sizeof...(Ops);
    }

private:
    std::tuple<Ops...> ops_;
};

// Helper to create a simple pipeline with one operator
template <StereoOperator Op>
class SimplePipeline {
public:
    explicit SimplePipeline(Op op) noexcept : op_(std::move(op)) {}

    [[nodiscard]] constexpr std::string_view name() const noexcept {
        return op_.name();
    }

    [[nodiscard]] constexpr float sampleRate() const noexcept {
        return op_.sampleRate();
    }

    [[nodiscard]] constexpr int channels() const noexcept {
        return op_.channels();
    }

    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
        return op_.configure(sampleRate, channels);
    }

    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
        return op_.processInPlace(ioStereo, frames);
    }

    void reset() noexcept {
        op_.reset();
    }

private:
    Op op_;
};

} // namespace rta::sfw::ops
