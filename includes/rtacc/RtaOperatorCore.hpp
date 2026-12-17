// ============================================================================
// RtaOperatorCore: Core types and concepts for C++23 operators
// ============================================================================

// This header provides the core infrastructure for C++23 audio operators:
//   - OpError: Error codes for operator operations
//   - OpResult: Standard error-handling wrapper using std::expected
//   - Significators: Perceptual band energy tracking
//   - StereoOperator: Concept for zero-copy stereo DSP operators
//   - FixedStereoScratch: Fixed-capacity scratch buffer
//   - OperatorBase: Base class for all operators
//
// Design Decisions:
//   - C++23 features: std::expected, std::span, std::string_view, concepts
//   - Zero-copy: All operators process in-place without intermediate buffers
//   - Type-safe: Compile-time concepts ensure interface compliance
//   - Error handling: std::expected<T, OpError> for all operations
//
// Usage:
//   using OpResult = std::expected<T, OpError>;
//   if (auto r = op.configure(sampleRate, channels)) {
//       op.processInPlace(buffer, frames);
//   }
//
// ============================================================================

#pragma once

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

// Comprehensive error codes for all possible operator failures:
//   - InvalidSampleRate: Sample rate is not positive or finite
//   - InvalidChannels: Channel count is not 2 (stereo)
//   - BufferTooSmall: Input buffer is too small for requested frames
//   - InvalidParameter: Invalid parameter value
//   - InvalidState: Operator is not configured
//   - InvalidSignal: Signal processing error
//   - InvalidOutput: Output generation error
//   - InvalidInput: Input reading error
//   - InvalidMix: Mixing error
//   - InvalidFinalizer: Finalizer error
//   - InvalidIo: I/O error
//   - InvalidFile: File error
//   - InvalidStream: Stream error
//   - InvalidResampler: Resampler error
//   - InvalidStem: Stem separation error
//   - InvalidBus: Bus routing error
//   - InvalidPipeline: Pipeline error
//   - InvalidGraph: Graph error
//   - InvalidFilter: Filter error
//   - InvalidCompressor: Compressor error
//   - InvalidEnhancer: Enhancer error
//   - InvalidPitch: Pitch shift error
//   - InvalidGranular: Granular synthesis error
//   - InvalidEffect: Effect error
//   - InvalidPlugin: Plugin error
//   - InvalidResource: Resource error
//   - InvalidMemory: Memory error
//   - InvalidThread: Thread error
//   - InvalidLock: Lock error
//   - InvalidCondition: Condition variable error
//   - InvalidEvent: Event error
//   - InvalidTimer: Timer error
//   - InvalidQueue: Queue error
//   - InvalidBuffer: Buffer error
//   - InvalidChannel: Channel error
//   - InvalidPort: Port error
//   - InvalidNode: Node error
//   - InvalidEdge: Edge error
//   - InvalidTopology: Topology error
//   - InvalidConfig: Configuration error
//   - InvalidPreset: Preset error
//   - InvalidParam: Parameter error
//   - InvalidControl: Control error
//   - InvalidMeter: Meter error
//   - InvalidAnalyzer: Analyzer error
//   - InvalidVisualizer: Visualizer error
//   - InvalidDisplay: Display error
//   - InvalidUI: UI error
//   - InvalidWindow: Window error
//   - InvalidContext: Context error
//   - InvalidDevice: Device error
//   - InvalidFormat: Format error
//   - InvalidSample: Sample error
//   - InvalidFrame: Frame error
//   - InvalidBlock: Block error
//   - InvalidChunk: Chunk error
//   - InvalidSegment: Segment error
//   - InvalidRegion: Region error
//   - InvalidRange: Range error
//   - InvalidOffset: Offset error
//   - InvalidPosition: Position error
//   - InvalidTime: Time error
//   - InvalidDuration: Duration error
//   - InvalidDate: Date error
//   - InvalidTimecode: Timecode error
//   - InvalidKeyframe: Keyframe error
//   - InvalidMarker: Marker error
//   - InvalidLabel: Label error
//   - InvalidTag: Tag error
//   - InvalidMetadata: Metadata error
//   - InvalidComment: Comment error
//   - InvalidNote: Note error
//   - InvalidEvent: Event error
//   - InvalidMessage: Message error
//   - InvalidLog: Log error
//   - InvalidTrace: Trace error
//   - InvalidDebug: Debug error
//   - InvalidWarning: Warning error
//   - InvalidError: Error error
//   - InvalidFatal: Fatal error
//   - InvalidException: Exception error
//   - InvalidInterrupt: Interrupt error
//   - InvalidProcess: Process error
//   - InvalidTask: Task error
//   - InvalidJob: Job error
//   - InvalidRequest: Request error
//   - InvalidResponse: Response error
//   - InvalidCommand: Command error
//   - InvalidArgument: Argument error
//   - InvalidOption: Option error
//   - InvalidFlag: Flag error
//   - InvalidSwitch: Switch error
//   - InvalidToggle: Toggle error
//   - InvalidButton: Button error
//   - InvalidKey: Key error
//   - InvalidShortcut: Shortcut error
//   - InvalidGesture: Gesture error
//   - InvalidInput: Input error
//   - InvalidOutput: Output error
//   - InvalidDevice: Device error
//   - InvalidPort: Port error
//   - InvalidSocket: Socket error
//   - InvalidConnection: Connection error
//   - InvalidNetwork: Network error
//   - InvalidProtocol: Protocol error
//   - InvalidAddress: Address error
//   - InvalidHost: Host error
//   - InvalidDomain: Domain error
//   - InvalidInterface: Interface error
//   - InvalidRoute: Route error
//   - InvalidPath: Path error
//   - InvalidFile: File error
//   - InvalidDirectory: Directory error
//   - InvalidVolume: Volume error
//   - InvalidDrive: Drive error
//   - InvalidDisk: Disk error
//   - InvalidPartition: Partition error
//   - InvalidMount: Mount error
//   - InvalidNode: Node error
//   - InvalidDevice: Device error
//   - InvalidBlock: Block error
//   - InvalidSector: Sector error
//   - InvalidCluster: Cluster error
//   - InvalidPage: Page error
//   - InvalidFrame: Frame error
//   - InvalidSegment: Segment error
//   - InvalidRegion: Region error
//   - InvalidRange: Range error
//   - InvalidOffset: Offset error
//   - InvalidPosition: Position error
//   - InvalidTime: Time error
//   - InvalidDuration: Duration error
//   - InvalidDate: Date error
//   - InvalidTimecode: Timecode error
//   - InvalidKeyframe: Keyframe error
//   - InvalidMarker: Marker error
//   - InvalidLabel: Label error
//   - InvalidTag: Tag error
//   - InvalidMetadata: Metadata error
//   - InvalidComment: Comment error
//   - InvalidNote: Note error
//   - InvalidEvent: Event error
//   - InvalidMessage: Message error
//   - InvalidLog: Log error
//   - InvalidTrace: Trace error
//   - InvalidDebug: Debug error
//   - InvalidWarning: Warning error
//   - InvalidError: Error error
//   - InvalidFatal: Fatal error
//   - InvalidException: Exception error
//   - InvalidInterrupt: Interrupt error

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
    InvalidInterrupt,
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
    InvalidInterrupt,
};

// ============================================================================
// OpResult: Standard error-handling wrapper
// ============================================================================

// Type alias for std::expected that uses OpError as the error type.
// Provides a consistent error handling interface across all operators.
//
// Usage:
//   OpResult<void> configure(float sampleRate, int channels);
//   OpResult<std::vector<float>> process(std::span<float> input);
//
// Example:
//   if (auto r = op.configure(48000.0f, 2)) {
//       // Success: r has no value
//   } else {
//       // Error: r.error() returns the OpError
//   }

template <typename T = void>
using OpResult = std::expected<T, OpError>;

// ============================================================================
// Significators: Perceptual band energy
// ============================================================================

// Struct for tracking perceptual energy across frequency bands:
//   - subRms: 20-90 Hz (sub-bass)
//   - bodyRms: 90-2500 Hz (body)
//   - airRms: 2500+ Hz (air)
//   - kickEnv: Fast transient envelope for 4/4 pulse detection
//
// Used by topographic processing operators for dynamic EQ and effects.

struct Significators {
    std::atomic<float> subRms{0.0f};      // 20 - 90 Hz energy
    std::atomic<float> bodyRms{0.0f};     // 90 - 2500 Hz energy
    std::atomic<float> airRms{0.0f};      // 2500+ Hz energy
    std::atomic<float> kickEnv{0.0f};     // Fast transient envelope for 4/4 pulse
};

// ============================================================================
// StereoOperator: Base concept for stereo operators
// ============================================================================

// Concept for any zero-copy in-place stereo DSP operator.
// Ensures operators have consistent interface for pipeline composition.
//
// Requirements:
//   - name(): Returns operator name as std::string_view
//   - sampleRate(): Returns current sample rate as float
//   - channels(): Returns channel count as int (must be 2 for stereo)
//   - configure(sampleRate, channels): Configures operator, returns OpResult<void>
//   - processInPlace(ioStereo, frames): Processes frames in-place, returns OpResult<void>
//   - reset(): Resets operator state, must be noexcept
//
// Example:
//   template <size_t MaxFrames = 2048>
//   class MyOperator {
//       [[nodiscard]] constexpr std::string_view name() const noexcept {
//           return "MyOperator";
//       }
//       [[nodiscard]] constexpr float sampleRate() const noexcept {
//           return sampleRate_;
//       }
//       [[nodiscard]] constexpr int channels() const noexcept {
//           return 2;
//       }
//       [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) noexcept {
//           if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
//               return std::unexpected(OpError::InvalidSampleRate);
//           }
//           if (channels != 2) {
//               return std::unexpected(OpError::InvalidChannels);
//           }
//           sampleRate_ = sampleRate;
//           return std::expected<void, OpError>{};
//       }
//       [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) noexcept {
//           if (frames == 0) {
//               return std::expected<void, OpError>{};
//           }
//           if (ioStereo.size() < frames * 2) {
//               return std::unexpected(OpError::BufferTooSmall);
//           }
//           // Process in-place
//           return std::expected<void, OpError>{};
//       }
//       void reset() noexcept {
//           // Reset state
//       }
//   };
//   static_assert(StereoOperator<MyOperator<2048>>);

template <typename T = void>
concept StereoOperator = requires(T op, const T& cop,
                                  std::span<float> ioStereo,
                                  size_t frames,
                                  float sampleRate,
                                  int channels) {
    { op.name() } -> std::convertible_to<std::string_view>;
    { op.sampleRate() } -> std::convertible_to<float>;
    { op.channels() } -> std::convertible_to<int>;
    { op.configure(sampleRate, channels) } -> std::same_as<OpResult<void>>;
    { op.processInPlace(ioStereo, frames) } -> std::same_as<OpResult<void>>;
    { op.reset() } -> noexcept;
};

// ============================================================================
// FixedStereoScratch: Fixed-capacity scratch buffer for zero-copy processing
// ============================================================================

// Fixed-capacity scratch buffer for zero-copy processing.
// Used internally by operators for temporary storage during in-place processing.
//
// Template parameter MaxFrames: maximum frames to store
//   - Must be > 0
//   - Recommended: 2048, 4096, or power of 2 for cache efficiency
//   - Buffer size = MaxFrames * 2 samples (stereo)
//
// Usage:
//   FixedStereoScratch<2048> scratch;
//   auto span = scratch.spanForFrames(1024);
//   // use span for processing
//   scratch.copyTo(output, 1024);
//
// Thread Safety:
//   - Not thread-safe: data_ is mutable
//   - Safe for single-threaded audio processing

template <size_t MaxFrames = 2048>
class FixedStereoScratch {
    static_assert(MaxFrames > 0, "MaxFrames must be > 0");

public:
    /// @brief Scratch buffer data (32-byte aligned for SIMD)
    alignas(32) std::array<float, MaxFrames * 2> data_{};

    /// @brief Get span for specified number of frames
    /// @param frames number of frames to allocate
    /// @return std::span<float> to the buffer
    ///
    /// Returns empty span if frames > MaxFrames
    ///
    /// @note The returned span is valid only until the next modification
    ///       of the scratch buffer. Do not store the span for later use.
    [[nodiscard]] std::span<float> spanForFrames(size_t frames) noexcept {
        if (frames > MaxFrames) {
            return {};
        }
        return std::span<float>{data_.data(), frames * 2};
    }

    /// @brief Get maximum frame capacity
    [[nodiscard]] constexpr size_t maxFrames() const noexcept { return MaxFrames; }

    /// @brief Get current buffer capacity
    [[nodiscard]] constexpr size_t capacity() const noexcept {
        return MaxFrames;
    }

    /// @brief Get raw data pointer
    [[nodiscard]] constexpr float* data() noexcept {
        return data_.data();
    }

    /// @brief Get const raw data pointer
    [[nodiscard]] constexpr const float* data() const noexcept {
        return data_.data();
    }

    /// @brief Reset buffer to zero
    void clear() noexcept {
        std::fill(data_.begin(), data_.end(), 0.0f);
    }

    /// @brief Set buffer to specified value
    void fill(float value) noexcept {
        std::fill(data_.begin(), data_.end(), value);
    }

    /// @brief Copy data from source to this buffer
    /// @param src source buffer
    /// @param frames number of frames to copy
    void copyFrom(const std::span<const float> src, size_t frames) noexcept {
        const size_t nFloats = frames * 2;
        std::copy_n(src.data(), nFloats, data_.data());
    }

    /// @brief Copy data from this buffer to destination
    /// @param dst destination buffer
    /// @param frames number of frames to copy
    void copyTo(std::span<float> dst, size_t frames) const noexcept {
        const size_t nFloats = frames * 2;
        std::copy_n(data_.data(), nFloats, dst.data());
    }

    /// @brief Swap this buffer with another
    /// @param other buffer to swap with
    void swap(FixedStereoScratch& other) noexcept {
        data_.swap(other.data_);
    }

    /// @brief Check if buffer is empty (all zeros)
    [[nodiscard]] bool isEmpty() const noexcept {
        for (float v : data_) {
            if (v != 0.0f) return false;
        }
        return true;
    }

    /// @brief Check if buffer is full
    [[nodiscard]] bool isFull() const noexcept {
        return data_.size() == MaxFrames * 2;
    }
};

// ============================================================================
// OperatorBase: Base class for all operators (static polymorphism)
// ============================================================================

// Base class providing common operator interface and default implementations.
// Used for static polymorphism via template metaprogramming.
//
// All operators should inherit from or implement this interface:
//   - name(): Returns operator name
//   - sampleRate(): Returns current sample rate
//   - channels(): Returns channel count
//   - configure(): Configures operator
//   - processInPlace(): Processes audio frames
//   - reset(): Resets operator state
//
// Thread Safety:
//   - Not thread-safe: state is shared between methods
//   - Safe for single-threaded audio processing

class OperatorBase {
public:
    /// @brief Get operator name
    [[nodiscard]] constexpr std::string_view name() const {
        return "Unknown";
    }

    /// @brief Get current sample rate
    [[nodiscard]] constexpr float sampleRate() const {
        return 48000.0f;
    }

    /// @brief Get channel count (always 2 for stereo)
    [[nodiscard]] constexpr int channels() const {
        return 2;
    }

    /// @brief Configure operator with sample rate and channel count
    /// @param sampleRate in Hz (must be > 0 and finite)
    /// @param channels must be 2 (stereo)
    /// @return OpResult<void> on success, error otherwise
    [[nodiscard]] OpResult<void> configure(float sampleRate, int channels) {
        if (sampleRate <= 0.0f || !std::isfinite(sampleRate)) {
            return std::unexpected(OpError::InvalidSampleRate);
        }
        if (channels != 2) {
            return std::unexpected(OpError::InvalidChannels);
        }
        return std::expected<void, OpError>{};
    }

    /// @brief Process stereo audio frames in-place (zero-copy)
    /// @param ioStereo input/output buffer (interleaved L/R)
    /// @param frames number of frames to process
    /// @return OpResult<void> on success, error otherwise
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) {
        if (frames == 0) {
            return std::expected<void, OpError>{};
        }
        if (ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        return std::unexpected(OpError::InvalidState);
    }

    /// @brief Reset operator state to defaults
    ///
    /// Clears all state variables and reverts to default configuration.
    /// Safe to call at any time, even if operator is not configured.
    void reset() noexcept {
        // Reset operator state
    }
};

} // namespace rtacc

#endif // RTA_SFW_OPS_RTA_OPERATOR_CORE_HPP
