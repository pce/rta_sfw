#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <stop_token>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace rta::sfw_stems {

enum class StemKind : uint8_t {
    Vocals = 0,
    Drums  = 1,
    Bass   = 2,
    Other  = 3,
    Count  = 4
};

constexpr size_t kStemCount = static_cast<size_t>(StemKind::Count);

[[nodiscard]] constexpr std::string_view stemName(StemKind kind) noexcept {
    switch (kind) {
        case StemKind::Vocals: return "Vocals";
        case StemKind::Drums:  return "Drums";
        case StemKind::Bass:   return "Bass";
        case StemKind::Other:  return "Other";
        default:               return "Unknown";
    }
}

enum class StemError : uint8_t {
    FeatureDisabled,
    InvalidInputFormat,
    EmptyInput,
    ModelLoadFailed,
    InferenceFailed,
    Cancelled
};

// Holds 4 interleaved stereo float buffers (one per UMX-HQ stem).
struct StemBundle {
    float sampleRate = 44100.0f;
    int channels = 2;
    std::array<std::vector<float>, kStemCount> stems{};

    [[nodiscard]] std::span<const float> stemView(StemKind kind) const noexcept {
        const auto idx = static_cast<size_t>(kind);
        if (idx >= kStemCount) return {};
        return stems[idx];
    }
};

// Concept for any UMX-HQ backend implementation (ONNX Runtime, ggml/Eigen, or stub).
template <typename Backend>
concept UmxhqBackend = requires(Backend& b,
                               std::span<const float> stereoMix,
                               float sampleRate,
                               int channels,
                               std::stop_token st) {
    { b.loadWeights(std::string_view{}) } -> std::same_as<std::expected<void, StemError>>;
    { b.separateFourStems(stereoMix, sampleRate, channels, st) }
        -> std::same_as<std::expected<StemBundle, StemError>>;
};

// Default fallback backend when RTA_SFW_HAS_UMXHQ is off or before a real backend is wired.
class NullUmxhqBackend {
public:
    [[nodiscard]] std::expected<void, StemError> loadWeights(std::string_view) noexcept {
#if defined(RTA_SFW_HAS_UMXHQ) && (RTA_SFW_HAS_UMXHQ == 1)
        return std::unexpected(StemError::ModelLoadFailed);
#else
        return std::unexpected(StemError::FeatureDisabled);
#endif
    }

    [[nodiscard]] std::expected<StemBundle, StemError> separateFourStems(
        std::span<const float>, float, int, std::stop_token) const noexcept {
#if defined(RTA_SFW_HAS_UMXHQ) && (RTA_SFW_HAS_UMXHQ == 1)
        return std::unexpected(StemError::InferenceFailed);
#else
        return std::unexpected(StemError::FeatureDisabled);
#endif
    }
};

static_assert(UmxhqBackend<NullUmxhqBackend>);

// Background runner using std::jthread + std::stop_token.
template <UmxhqBackend Backend = NullUmxhqBackend>
class AsyncStemSeparator {
public:
    explicit AsyncStemSeparator(Backend backend = Backend{}) noexcept
        : backend_(std::move(backend)) {}

    ~AsyncStemSeparator() noexcept { cancelAndJoin(); }

    AsyncStemSeparator(const AsyncStemSeparator&) = delete;
    AsyncStemSeparator& operator=(const AsyncStemSeparator&) = delete;

    [[nodiscard]] std::expected<void, StemError> initModel(std::string_view modelDirOrPath) {
        return backend_.loadWeights(modelDirOrPath);
    }

    // Starts async separation on a moved stereo input buffer.
    [[nodiscard]] std::expected<void, StemError> startSeparation(std::vector<float>&& stereoMix,
                                                                 float sampleRate,
                                                                 int channels = 2) {
        if (channels != 2 || sampleRate <= 0.0f) {
            return std::unexpected(StemError::InvalidInputFormat);
        }
        if (stereoMix.empty()) {
            return std::unexpected(StemError::EmptyInput);
        }

        cancelAndJoin();
        hasResult_.store(false, std::memory_order_release);
        busy_.store(true, std::memory_order_release);

        worker_ = std::jthread([this,
                                input = std::move(stereoMix),
                                sampleRate,
                                channels](std::stop_token st) mutable {
            auto res = backend_.separateFourStems(input, sampleRate, channels, st);
            if (res && !st.stop_requested()) {
                pendingBundle_ = std::move(*res);
                hasResult_.store(true, std::memory_order_release);
            }
            busy_.store(false, std::memory_order_release);
        });

        return {};
    }

    void cancelAndJoin() noexcept {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
        busy_.store(false, std::memory_order_release);
    }

    // Poll on the main/UI thread to claim finished stems without touching the worker thread.
    [[nodiscard]] bool pollReadyBundle(StemBundle& outBundle) noexcept {
        if (!hasResult_.load(std::memory_order_acquire)) {
            return false;
        }
        outBundle = std::move(pendingBundle_);
        hasResult_.store(false, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool isBusy() const noexcept {
        return busy_.load(std::memory_order_acquire);
    }

    [[nodiscard]] Backend& backend() noexcept { return backend_; }
    [[nodiscard]] const Backend& backend() const noexcept { return backend_; }

private:
    Backend backend_{};
    std::jthread worker_{};
    StemBundle pendingBundle_{};
    std::atomic<bool> hasResult_{false};
    std::atomic<bool> busy_{false};
};

} // namespace rta::sfw_stems