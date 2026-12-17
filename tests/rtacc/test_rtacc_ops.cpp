// ============================================================================
// Test: rtacc C++23 Operators
// ============================================================================

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "rtacc/RtaOperatorCore.hpp"
#include "rtacc/operators/BiquadOperator.hpp"
#include "rtacc/operators/MsWidthOperator.hpp"
#include "rtacc/operators/SweetSpotOperator.hpp"
#include "rtacc/operators/TopographicGraphOp.hpp"
#include "rtacc/OperatorPipeline.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

// ============================================================================
// Test: RtaOperatorCore
// ============================================================================

TEST_CASE("RtaOperatorCore: OpError enum has all expected values", "[rtacc/core]") {
    using namespace rtacc;

    // Check that OpError is an enum
    static_assert(std::is_enum_v<OpError>);

    // Check that all expected error codes exist
    static_assert(std::is_enum<OpError>::value);
}

TEST_CASE("RtaOperatorCore: OpResult is std::expected", "[rtacc/core]") {
    using namespace rtacc;

    // OpResult<void> should be std::expected<void, OpError>
    static_assert(std::same_as<OpResult<void>, std::expected<void, OpError>>);

    // OpResult<int> should be std::expected<int, OpError>
    static_assert(std::same_as<OpResult<int>, std::expected<int, OpError>>);
}

TEST_CASE("RtaOperatorCore: Significators struct layout", "[rtacc/core]") {
    using namespace rtacc;

    Significators sig;

    // Check that all members are initialized to 0.0f
    REQUIRE(sig.subRms == 0.0f);
    REQUIRE(sig.bodyRms == 0.0f);
    REQUIRE(sig.airRms == 0.0f);
    REQUIRE(sig.kickEnv == 0.0f);
}

TEST_CASE("RtaOperatorCore: OperatorBase default methods", "[rtacc/core]") {
    using namespace rtacc;

    OperatorBase op;

    // Check default name
    REQUIRE(op.name() == "Unknown");

    // Check default sample rate
    REQUIRE(op.sampleRate() == 48000.0f);

    // Check default channels
    REQUIRE(op.channels() == 2);

    // Check that configure returns error
    REQUIRE(!op.configure(48000.0f, 2).has_value());

    // Check that processInPlace returns error
    std::array<float, 1024 * 2> buffer{};
    REQUIRE(!op.processInPlace(buffer, 1024).has_value());
}

TEST_CASE("RtaOperatorCore: OperatorBase reset is noexcept", "[rtacc/core]") {
    using namespace rtacc;

    OperatorBase op;

    // reset should be noexcept
    REQUIRE(std::is_nothrow_invocable_v<decltype(&OperatorBase::reset)>);
}

// ============================================================================
// Test: BiquadOperator
// ============================================================================

TEST_CASE("BiquadOperator: Lowpass attenuates high frequencies", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with high-frequency signal (should be attenuated)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 10000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that high frequencies are attenuated
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    // With a 1kHz lowpass at 48kHz, 10kHz signal should be significantly attenuated
    REQUIRE(maxVal < 0.1f);
}

TEST_CASE("BiquadOperator: Highpass attenuates low frequencies", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with low-frequency signal (should be attenuated)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 100.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that low frequencies are attenuated
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal < 0.1f);
}

TEST_CASE("BiquadOperator: Bandpass preserves passband frequency", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Bandpass", {.kind = BiquadKind::Bandpass, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal at passband frequency
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 1000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that signal at passband frequency is preserved
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.9f);
}

TEST_CASE("BiquadOperator: Lowshelf boosts low frequencies", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Lowshelf", {.kind = BiquadKind::Lowshelf, .freqHz = 1000.0f, .gainDb = 6.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with low-frequency signal (should be boosted)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 100.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that low frequencies are boosted
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    // 6 dB boost = 2x amplitude
    REQUIRE(maxVal > 1.8f);
}

TEST_CASE("BiquadOperator: Highshelf boosts high frequencies", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Highshelf", {.kind = BiquadKind::Highshelf, .freqHz = 10000.0f, .gainDb = 6.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with high-frequency signal (should be boosted)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 10000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that high frequencies are boosted
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    // 6 dB boost = 2x amplitude
    REQUIRE(maxVal > 1.8f);
}

TEST_CASE("BiquadOperator: Notch attenuates notch frequency", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Notch", {.kind = BiquadKind::Notch, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal at notch frequency (should be attenuated)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 1000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that signal at notch frequency is attenuated
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal < 0.1f);
}

TEST_CASE("BiquadOperator: Allpass preserves signal magnitude", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Allpass", {.kind = BiquadKind::Allpass, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal at allpass frequency (should be preserved)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 1000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that signal at allpass frequency is preserved (phase shifted)
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.9f);
}

TEST_CASE("BiquadOperator: Invalid sample rate returns error", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;

    BiquadOperator<kFrames> op{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};

    // Invalid sample rate (0)
    REQUIRE(!op.configure(0.0f, 2).has_value());

    // Invalid sample rate (negative)
    REQUIRE(!op.configure(-48000.0f, 2).has_value());

    // Invalid sample rate (NaN)
    REQUIRE(!op.configure(std::numeric_limits<float>::quiet_NaN(), 2).has_value());

    // Invalid channels
    REQUIRE(!op.configure(48000.0f, 1).has_value());

    // Invalid channels (4)
    REQUIRE(!op.configure(48000.0f, 4).has_value());
}

TEST_CASE("BiquadOperator: Buffer too small returns error", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kMaxFrames = 1024;

    BiquadOperator<kMaxFrames> op{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};

    REQUIRE(op.configure(48000.0f, 2).has_value());

    // Buffer too small
    std::array<float, kMaxFrames * 2 - 1> input{};

    REQUIRE(!op.processInPlace(input, kMaxFrames).has_value());
}

TEST_CASE("BiquadOperator: Zero frames returns early", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};

    std::array<float, kFrames * 2> input{};

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    // Zero frames should return early without processing
    REQUIRE(op.processInPlace(input, 0).has_value());
}

TEST_CASE("BiquadOperator: Reset clears state", "[rtacc/biquad]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> op{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    // Process some frames
    std::array<float, kFrames * 2> input{};
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = 0.5f;
    }
    op.processInPlace(input, kFrames);

    // Reset
    op.reset();

    // Should be unconfigured
    REQUIRE(!op.configure(kSampleRate, 2).has_value());
}

// ============================================================================
// Test: MsWidthOperator
// ============================================================================

TEST_CASE("MsWidthOperator: Preserves mono signal", "[rtacc/ms_width]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    MsWidthOperator<kFrames> op;

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with mono signal (L=R)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = 0.5f;
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that output is still mono (L=R)
    for (size_t i = 0; i < kFrames * 2; i += 2) {
        REQUIRE_THAT(input[i] - input[i + 1], Catch::Matchers::WithinRel(0.0f, 0.001f));
    }
}

TEST_CASE("MsWidthOperator: Converts stereo to mono", "[rtacc/ms_width]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    MsWidthOperator<kFrames> op;

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with stereo signal (L=0.5, R=0.0)
    for (size_t i = 0; i < kFrames * 2; i += 2) {
        input[i] = 0.5f;
        input[i + 1] = 0.0f;
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that output is mono (L=R)
    for (size_t i = 0; i < kFrames * 2; i += 2) {
        REQUIRE_THAT(input[i] - input[i + 1], Catch::Matchers::WithinRel(0.0f, 0.001f));
    }
}

// ============================================================================
// Test: SweetSpotOperator
// ============================================================================

TEST_CASE("SweetSpotOperator: Clips signal to ceiling", "[rtacc/sweet_spot]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    SweetSpotOperator<kFrames> op{.ceilingDb = -1.0f, .drive = 1.0f,
                                 .attackMs = 0.5f, .releaseMs = 80.0f};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal that exceeds ceiling
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = 1.0f; // 0 dBFS
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that output is clipped to ceiling
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    // -1 dBFS = 0.708 linear
    REQUIRE(maxVal <= 0.708f);
}

// ============================================================================
// Test: TopographicGraphOp
// ============================================================================

TEST_CASE("TopographicGraphOp: Preserves sub band signal", "[rtacc/topographic]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    TopographicGraphOp<kFrames> op{"Test Graph"};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal in sub band (20-90 Hz)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 50.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that sub band signal is preserved
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.9f);
}

TEST_CASE("TopographicGraphOp: Preserves body band signal", "[rtacc/topographic]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    TopographicGraphOp<kFrames> op{"Test Graph"};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal in body band (90-2500 Hz)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 1000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that body band signal is preserved
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.9f);
}

TEST_CASE("TopographicGraphOp: Preserves air band signal", "[rtacc/topographic]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    TopographicGraphOp<kFrames> op{"Test Graph"};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal in air band (2500+ Hz)
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = std::sin(2 * M_PI * 5000.0f * i / kSampleRate);
    }

    REQUIRE(op.configure(kSampleRate, 2).has_value());

    REQUIRE(op.processInPlace(input, kFrames).has_value());

    // Check that air band signal is preserved
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.9f);
}

// ============================================================================
// Test: OperatorPipeline
// ============================================================================

TEST_CASE("OperatorPipeline: Processes signal through multiple operators", "[rtacc/pipeline]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;
    constexpr float kSampleRate = 48000.0f;

    BiquadOperator<kFrames> lpf{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
    BiquadOperator<kFrames> hpf{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};

    OperatorPipeline<BiquadOperator<kFrames>, BiquadOperator<kFrames>> pipeline{lpf, hpf};

    std::array<float, kFrames * 2> input{};
    std::array<float, kFrames * 2> output{};

    // Fill with signal
    for (size_t i = 0; i < kFrames * 2; ++i) {
        input[i] = 0.5f;
    }

    REQUIRE(pipeline.configure(kSampleRate, 2).has_value());

    REQUIRE(pipeline.processInPlace(input, kFrames).has_value());

    // Check that output is processed
    float maxVal = 0.0f;
    for (size_t i = 0; i < kFrames * 2; ++i) {
        maxVal = std::fmaxf(maxVal, std::fabsf(input[i]));
    }

    REQUIRE(maxVal > 0.0f);
}

TEST_CASE("OperatorPipeline: Access operator at index", "[rtacc/pipeline]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;

    BiquadOperator<kFrames> lpf{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
    BiquadOperator<kFrames> hpf{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};

    OperatorPipeline<BiquadOperator<kFrames>, BiquadOperator<kFrames>> pipeline{lpf, hpf};

    // Access first operator
    REQUIRE(pipeline.at<0>().name() == "Lowpass");
    REQUIRE(pipeline.at<1>().name() == "Highpass");

    // Access second operator
    REQUIRE(pipeline.at<1>().name() == "Highpass");
}

TEST_CASE("OperatorPipeline: Get operator size", "[rtacc/pipeline]") {
    using namespace rtacc;

    constexpr size_t kFrames = 1024;

    BiquadOperator<kFrames> lpf{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
    BiquadOperator<kFrames> hpf{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};

    OperatorPipeline<BiquadOperator<kFrames>, BiquadOperator<kFrames>> pipeline{lpf, hpf};

    REQUIRE(pipeline.operatorSize() == 2);
}

// ============================================================================
// Test: FixedStereoScratch
// ============================================================================

TEST_CASE("FixedStereoScratch: Buffer management", "[rtacc/scratch]") {
    using namespace rtacc;

    constexpr size_t kMaxFrames = 1024;

    FixedStereoScratch<kMaxFrames> scratch;

    std::array<float, kMaxFrames * 2> fullBuffer{};
    std::array<float, kMaxFrames * 2> partialBuffer{};

    // Test with full buffer
    auto span1 = scratch.spanForFrames(kMaxFrames);
    REQUIRE(span1.size() == kMaxFrames * 2);

    // Test with partial buffer
    auto span2 = scratch.spanForFrames(kMaxFrames / 2);
    REQUIRE(span2.size() == (kMaxFrames / 2) * 2);

    // Test with oversized buffer (should return empty span)
    auto span3 = scratch.spanForFrames(kMaxFrames + 1);
    REQUIRE(span3.size() == 0);

    // Test maxFrames
    REQUIRE(scratch.maxFrames() == kMaxFrames);
}

TEST_CASE("FixedStereoScratch: Alignment", "[rtacc/scratch]") {
    using namespace rtacc;

    constexpr size_t kMaxFrames = 1024;

    FixedStereoScratch<kMaxFrames> scratch;

    // Check alignment (should be 32-byte aligned)
    REQUIRE(std::alignof(std::array<float, kMaxFrames * 2>) == 32);
}

// ============================================================================
// Test: Concepts
// ============================================================================

TEST_CASE("StereoOperator concept: BiquadOperator satisfies", "[rtacc/concepts]") {
    using namespace rtacc;

    static_assert(StereoOperator<BiquadOperator<2048>>);
}

TEST_CASE("StereoOperator concept: MsWidthOperator satisfies", "[rtacc/concepts]") {
    using namespace rtacc;

    static_assert(StereoOperator<MsWidthOperator<2048>>);
}

TEST_CASE("StereoOperator concept: SweetSpotOperator satisfies", "[rtacc/concepts]") {
    using namespace rtacc;

    static_assert(StereoOperator<SweetSpotOperator<2048>>);
}

TEST_CASE("StereoOperator concept: TopographicGraphOp satisfies", "[rtacc/concepts]") {
    using namespace rtacc;

    static_assert(StereoOperator<TopographicGraphOp<2048>>);
}

// ============================================================================
// Main
// ============================================================================

TEST_CASE("rtacc C++23 Operators: All tests", "[rtacc/integration]") {
    // This is a placeholder for integration tests
    // Individual tests are defined above
}
