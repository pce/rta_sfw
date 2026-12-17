// ============================================================================
// FixedStereoScratch: Fixed-capacity scratch buffer for zero-copy processing
// ============================================================================

// Fixed-capacity scratch buffer for zero-copy processing.
// Used internally by operators for temporary storage during in-place processing.
//
// Design Decisions:
//   - 32-byte aligned for SIMD optimization
//   - Template parameter MaxFrames: maximum frames to store
//   - Returns empty span if requested frames exceed capacity
//
// Usage:
//   FixedStereoScratch<2048> scratch;
//   auto span = scratch.spanForFrames(1024);
//   // use span for processing
//
// ============================================================================

#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <span>

namespace rtacc {

// ============================================================================
// Fixed Stereo Scratch Buffer
// ============================================================================

// Template parameter MaxFrames: maximum frames to store
//   - Must be > 0
//   - Recommended: 2048, 4096, or power of 2 for cache efficiency
//   - Buffer size = MaxFrames * 2 samples (stereo)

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

} // namespace rtacc
