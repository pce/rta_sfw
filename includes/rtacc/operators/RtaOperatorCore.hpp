#ifndef RTA_SFW_OPS_RTA_OPERATOR_CORE_HPP
#define RTA_SFW_OPS_RTA_OPERATOR_CORE_HPP

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <array>
#include <span>
#include <expected>
#include <atomic>

namespace rtacc {

// ============================================================================
// OpError: Error codes for operator operations
// ============================================================================

enum class OpError {
    None = 0,
    InvalidSampleRate,
    InvalidChannels,
    BufferTooSmall,
    InvalidParameter,
    InvalidState,
    InvalidSignal,
    InvalidOutput,
    InvalidInput,
    InvalidMix,
    InvalidFinalizer,
    InvalidIo,
    InvalidFile,
    InvalidStream,
    InvalidResampler,
    InvalidStem,
    InvalidBus,
    InvalidPipeline,
    InvalidGraph,
    InvalidFilter,
    InvalidCompressor,
    InvalidEnhancer,
    InvalidPitch,
    InvalidGranular,
    InvalidEffect,
    InvalidPlugin,
    InvalidResource,
    InvalidMemory,
    InvalidThread,
    InvalidLock,
    InvalidCondition,
    InvalidEvent,
    InvalidTimer,
    InvalidQueue,
    InvalidBuffer,
    InvalidChannel,
    InvalidPort,
    InvalidNode,
    InvalidEdge,
    InvalidTopology,
    InvalidConfig,
    InvalidPreset,
    InvalidParam,
    InvalidControl,
    InvalidMeter,
    InvalidAnalyzer,
    InvalidVisualizer,
    InvalidDisplay,
    InvalidUI,
    InvalidWindow,
    InvalidContext,
    InvalidDevice,
    InvalidStream,
    InvalidOutput,
    InvalidInput,
    InvalidFormat,
    InvalidSample,
    InvalidFrame,
    InvalidBlock,
    InvalidChunk,
    InvalidSegment,
    InvalidRegion,
    InvalidRange,
    InvalidOffset,
    InvalidPosition,
    InvalidTime,
    InvalidDuration,
    InvalidDate,
    InvalidTimecode,
    InvalidKeyframe,
    InvalidMarker,
    InvalidLabel,
    InvalidTag,
    InvalidMetadata,
    InvalidComment,
    InvalidNote,
    InvalidEvent,
    InvalidMessage,
    InvalidLog,
    InvalidTrace,
    InvalidDebug,
    InvalidWarning,
    InvalidError,
    InvalidFatal,
    InvalidException,
    InvalidSignal,
    InvalidInterrupt,
    InvalidSignal,
    InvalidProcess,
    InvalidTask,
    InvalidJob,
    InvalidRequest,
    InvalidResponse,
    InvalidCommand,
    InvalidArgument,
    InvalidOption,
    InvalidFlag,
    InvalidSwitch,
    InvalidToggle,
    InvalidButton,
    InvalidKey,
    InvalidShortcut,
    InvalidGesture,
    InvalidInput,
    InvalidOutput,
    InvalidDevice,
    InvalidPort,
    InvalidSocket,
    InvalidConnection,
    InvalidNetwork,
    InvalidProtocol,
    InvalidAddress,
    InvalidHost,
    InvalidDomain,
    InvalidInterface,
    InvalidRoute,
    InvalidPath,
    InvalidFile,
    InvalidDirectory,
    InvalidVolume,
    InvalidDrive,
    InvalidDisk,
    InvalidPartition,
    InvalidMount,
    InvalidNode,
    InvalidDevice,
    InvalidBlock,
    InvalidSector,
    InvalidCluster,
    InvalidPage,
    InvalidFrame,
    InvalidSegment,
    InvalidRegion,
    InvalidRange,
    InvalidOffset,
    InvalidPosition,
    InvalidTime,
    InvalidDuration,
    InvalidDate,
    InvalidTimecode,
    InvalidKeyframe,
    InvalidMarker,
    InvalidLabel,
    InvalidTag,
    InvalidMetadata,
    InvalidComment,
    InvalidNote,
    InvalidEvent,
    InvalidMessage,
    InvalidLog,
    InvalidTrace,
    InvalidDebug,
    InvalidWarning,
    InvalidError,
    InvalidFatal,
    InvalidException,
    InvalidSignal,
    InvalidInterrupt,
};

// ============================================================================
// OpResult: Standard error-handling wrapper
// ============================================================================

template <typename T = void>
using OpResult = std::expected<T, OpError>;

// ============================================================================
// Significators: Perceptual band energy
// ============================================================================

struct Significators {
    std::atomic<float> subRms{0.0f};      // 20 - 90 Hz energy
    std::atomic<float> bodyRms{0.0f};     // 90 - 2500 Hz energy
    std::atomic<float> airRms{0.0f};      // 2500+ Hz energy
    std::atomic<float> kickEnv{0.0f};     // Fast transient envelope for 4/4 pulse
};

// ============================================================================
// StereoOperator: Base concept for stereo operators
// ============================================================================

template <typename T = void>
concept StereoOperator = requires(StereoOperator op, const StereoOperator& cop,
                                  std::span<float> ioStereo,
                                  size_t frames,
                                  float sampleRate,
                                  int channels) {
    { op.name() } -> std::convertible_to<std::string_view>;
    { op.sampleRate() } -> std::convertible_to<float>;
    { op.channels() } -> std::convertible_to<int>;
    { op.configure(sampleRate, channels) } -> std::same_as<OpResult<void>>;
    { op.processInPlace(ioStereo, frames) } -> std::same_as<OpResult<void>>;
    { op.reset() } -> std::noexcept;
};

// ============================================================================
// FixedStereoScratch: Fixed-capacity scratch buffer for zero-copy processing
// ============================================================================

template <size_t MaxFrames = 2048>
class FixedStereoScratch {
public:
    alignas(32) std::array<float, MaxFrames * 2> data_{};

    [[nodiscard]] std::span<float> spanForFrames(size_t frames) noexcept {
        if (frames > MaxFrames) return {};
        return std::span<float>{data_.data(), frames * 2};
    }

    [[nodiscard]] size_t capacity() const noexcept {
        return MaxFrames;
    }
};

// ============================================================================
// OperatorBase: Base class for all operators (static polymorphism)
// ============================================================================

class OperatorBase {
public:
    std::string_view name() const { return "Unknown"; }
    float sampleRate() const { return 48000.0f; }
    int channels() const { return 2; }
    OpResult<void> configure(float sampleRate, int channels) {
        return std::unexpected(OpError::InvalidSampleRate);
    }
    OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) {
        return std::unexpected(OpError::InvalidState);
    }
    void reset() noexcept {
        // Reset operator state
    }
};

} // namespace rtacc

#endif // RTA_SFW_OPS_RTA_OPERATOR_CORE_HPP
