#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace rta::sfw::io {

enum class WavError : uint8_t {
    OpenFailed,
    InvalidRiffHeader,
    UnsupportedFormat,
    UnsupportedChannels,
    UnsupportedSampleRate,
    CorruptChunk,
    ReadFailed,
    WriteFailed,
    NotOpen,
    BufferTooSmall
};

template <typename T = void>
using WavResult = std::expected<T, WavError>;

struct WavSpec {
    uint32_t sampleRate = 48000;
    uint16_t channels = 2;
    uint16_t bitsPerSample = 32;
    uint16_t audioFormat = 3; // 1 = PCM, 3 = IEEE float
};

namespace detail {

template <typename T>
[[nodiscard]] bool readPod(std::ifstream& in, T& out) noexcept {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&out), sizeof(T)));
}

template <typename T>
[[nodiscard]] bool writePod(std::ofstream& out, const T& val) noexcept {
    return static_cast<bool>(out.write(reinterpret_cast<const char*>(&val), sizeof(T)));
}

[[nodiscard]] inline float sample24ToFloat(const uint8_t b[3]) noexcept {
    int32_t v = static_cast<int32_t>(b[0]) |
                (static_cast<int32_t>(b[1]) << 8) |
                (static_cast<int32_t>(b[2]) << 16);
    if (v & 0x00800000) {
        v |= ~0x00FFFFFF; // sign-extend 24-bit two's complement
    }
    return std::clamp(static_cast<float>(v) / 8388608.0f, -1.0f, 1.0f);
}

[[nodiscard]] inline uint32_t floatToBits(float f) noexcept {
    return std::bit_cast<uint32_t>(f);
}

[[nodiscard]] inline float bitsToFloat(uint32_t bits) noexcept {
    return std::bit_cast<float>(bits);
}

} // namespace detail

// Reads a WAV file and exposes interleaved stereo float frames (`channels = 2`).
class WavStereoReader {
public:
    WavStereoReader() = default;
    ~WavStereoReader() { close(); }

    WavStereoReader(const WavStereoReader&) = delete;
    WavStereoReader& operator=(const WavStereoReader&) = delete;

    WavStereoReader(WavStereoReader&& other) noexcept
        : stream_(std::move(other.stream_)),
          spec_(other.spec_),
          dataOffset_(other.dataOffset_),
          dataBytes_(other.dataBytes_),
          bytesRead_(other.bytesRead_),
          isOpen_(other.isOpen_) {
        other.isOpen_ = false;
    }

    WavStereoReader& operator=(WavStereoReader&& other) noexcept {
        if (this != &other) {
            close();
            stream_ = std::move(other.stream_);
            spec_ = other.spec_;
            dataOffset_ = other.dataOffset_;
            dataBytes_ = other.dataBytes_;
            bytesRead_ = other.bytesRead_;
            isOpen_ = other.isOpen_;
            other.isOpen_ = false;
        }
        return *this;
    }

    [[nodiscard]] WavResult<void> open(const std::filesystem::path& path) {
        close();

        std::ifstream in(path, std::ios::binary);
        if (!in) {
            return std::unexpected(WavError::OpenFailed);
        }

        std::array<char, 4> riff{};
        uint32_t riffSize = 0;
        std::array<char, 4> wave{};
        if (!detail::readPod(in, riff) || !detail::readPod(in, riffSize) || !detail::readPod(in, wave)) {
            return std::unexpected(WavError::ReadFailed);
        }
        if (std::string_view{riff.data(), 4} != "RIFF" ||
            std::string_view{wave.data(), 4} != "WAVE") {
            return std::unexpected(WavError::InvalidRiffHeader);
        }

        bool foundFmt = false;
        bool foundData = false;
        WavSpec parsed{};
        uint64_t dataStart = 0;
        uint64_t dataLen = 0;

        while (in && !(foundFmt && foundData)) {
            std::array<char, 4> chunkId{};
            uint32_t chunkSize = 0;
            if (!detail::readPod(in, chunkId) || !detail::readPod(in, chunkSize)) {
                break;
            }
            const std::string_view id{chunkId.data(), 4};
            const auto chunkStart = static_cast<uint64_t>(in.tellg());

            if (id == "fmt ") {
                uint16_t fmtTag = 0;
                uint16_t numCh = 0;
                uint32_t sr = 0;
                uint32_t byteRate = 0;
                uint16_t blockAlign = 0;
                uint16_t bps = 0;

                if (!detail::readPod(in, fmtTag) ||
                    !detail::readPod(in, numCh) ||
                    !detail::readPod(in, sr) ||
                    !detail::readPod(in, byteRate) ||
                    !detail::readPod(in, blockAlign) ||
                    !detail::readPod(in, bps)) {
                    return std::unexpected(WavError::CorruptChunk);
                }

                // Support WAVE_FORMAT_EXTENSIBLE (0xFFFE) with PCM (1) or IEEE float (3)
                if (fmtTag == 0xFFFE && chunkSize >= 40) {
                    uint16_t cbSize = 0;
                    uint16_t validBits = 0;
                    uint32_t channelMask = 0;
                    uint16_t subFormat = 0;
                    if (detail::readPod(in, cbSize) &&
                        detail::readPod(in, validBits) &&
                        detail::readPod(in, channelMask) &&
                        detail::readPod(in, subFormat)) {
                        fmtTag = subFormat;
                    }
                }

                if ((fmtTag != 1 && fmtTag != 3) || numCh == 0 || sr == 0) {
                    return std::unexpected(WavError::UnsupportedFormat);
                }

                parsed.audioFormat = fmtTag;
                parsed.channels = numCh;
                parsed.sampleRate = sr;
                parsed.bitsPerSample = bps;
                foundFmt = true;
            } else if (id == "data") {
                dataStart = chunkStart;
                dataLen = chunkSize;
                foundData = true;
            }

            const uint64_t nextOffset = chunkStart + static_cast<uint64_t>(chunkSize) + (chunkSize & 1u);
            in.seekg(static_cast<std::streamoff>(nextOffset), std::ios::beg);
        }

        if (!foundFmt || !foundData) {
            return std::unexpected(WavError::CorruptChunk);
        }

        in.clear();
        in.seekg(static_cast<std::streamoff>(dataStart), std::ios::beg);
        if (!in) {
            return std::unexpected(WavError::ReadFailed);
        }

        stream_ = std::move(in);
        spec_ = parsed;
        dataOffset_ = dataStart;
        dataBytes_ = dataLen;
        bytesRead_ = 0;
        isOpen_ = true;
        return {};
    }

    void close() noexcept {
        if (stream_.is_open()) {
            stream_.close();
        }
        isOpen_ = false;
        bytesRead_ = 0;
        dataBytes_ = 0;
    }

    [[nodiscard]] bool isOpen() const noexcept { return isOpen_; }
    [[nodiscard]] const WavSpec& spec() const noexcept { return spec_; }
    [[nodiscard]] uint32_t sampleRate() const noexcept { return spec_.sampleRate; }
    [[nodiscard]] uint16_t sourceChannels() const noexcept { return spec_.channels; }

    // Reads up to `maxFrames` stereo pairs into `outInterleavedStereo` (size >= maxFrames * 2).
    // Returns number of stereo frames actually read.
    [[nodiscard]] WavResult<size_t> readStereoFrames(std::span<float> outInterleavedStereo,
                                                     size_t maxFrames) {
        if (!isOpen_) {
            return std::unexpected(WavError::NotOpen);
        }
        if (maxFrames == 0) {
            return size_t{0};
        }
        if (outInterleavedStereo.size() < maxFrames * 2) {
            return std::unexpected(WavError::BufferTooSmall);
        }

        const size_t bytesPerSample = spec_.bitsPerSample / 8u;
        const size_t srcCh = spec_.channels;
        if (bytesPerSample == 0 || srcCh == 0) {
            return std::unexpected(WavError::UnsupportedFormat);
        }

        const size_t frameBytes = bytesPerSample * srcCh;
        const uint64_t remainingBytes = (bytesRead_ < dataBytes_) ? (dataBytes_ - bytesRead_) : 0;
        const size_t availableFrames = static_cast<size_t>(
            std::min<uint64_t>(remainingBytes / frameBytes, static_cast<uint64_t>(maxFrames)));

        if (availableFrames == 0) {
            return size_t{0};
        }

        rawScratch_.resize(availableFrames * frameBytes);
        if (!stream_.read(reinterpret_cast<char*>(rawScratch_.data()),
                          static_cast<std::streamsize>(rawScratch_.size()))) {
            return std::unexpected(WavError::ReadFailed);
        }
        bytesRead_ += rawScratch_.size();

        for (size_t f = 0; f < availableFrames; ++f) {
            const uint8_t* framePtr = rawScratch_.data() + f * frameBytes;
            float l = 0.0f;
            float r = 0.0f;

            auto readSample = [&](size_t chIdx) -> float {
                const uint8_t* p = framePtr + chIdx * bytesPerSample;
                if (spec_.audioFormat == 3 && spec_.bitsPerSample == 32) {
                    uint32_t bits = 0;
                    std::memcpy(&bits, p, sizeof(uint32_t));
                    return detail::bitsToFloat(bits);
                }
                if (spec_.audioFormat == 1) {
                    if (spec_.bitsPerSample == 16) {
                        int16_t s = 0;
                        std::memcpy(&s, p, sizeof(int16_t));
                        return static_cast<float>(s) / 32768.0f;
                    }
                    if (spec_.bitsPerSample == 24) {
                        return detail::sample24ToFloat(p);
                    }
                    if (spec_.bitsPerSample == 8) {
                        return (static_cast<float>(p[0]) - 128.0f) / 128.0f;
                    }
                    if (spec_.bitsPerSample == 32) {
                        int32_t s = 0;
                        std::memcpy(&s, p, sizeof(int32_t));
                        return static_cast<float>(s) / 2147483648.0f;
                    }
                }
                return 0.0f;
            };

            if (srcCh == 1) {
                const float mono = readSample(0);
                l = mono;
                r = mono;
            } else {
                l = readSample(0);
                r = readSample(1);
            }

            outInterleavedStereo[f * 2] = l;
            outInterleavedStereo[f * 2 + 1] = r;
        }

        return availableFrames;
    }

private:
    std::ifstream stream_{};
    WavSpec spec_{};
    uint64_t dataOffset_ = 0;
    uint64_t dataBytes_ = 0;
    uint64_t bytesRead_ = 0;
    bool isOpen_ = false;
    std::vector<uint8_t> rawScratch_{};
};

// Writes a standard 32-bit IEEE float stereo WAV file using `std::ofstream`.
class WavStereoWriter {
public:
    WavStereoWriter() = default;
    ~WavStereoWriter() { close(); }

    WavStereoWriter(const WavStereoWriter&) = delete;
    WavStereoWriter& operator=(const WavStereoWriter&) = delete;

    [[nodiscard]] WavResult<void> open(const std::filesystem::path& path,
                                       uint32_t sampleRate = 48000) {
        close();
        if (sampleRate == 0) {
            return std::unexpected(WavError::UnsupportedSampleRate);
        }

        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            return std::unexpected(WavError::OpenFailed);
        }

        stream_ = std::move(out);
        sampleRate_ = sampleRate;
        framesWritten_ = 0;

        if (!writeHeaderPlaceholder()) {
            stream_.close();
            return std::unexpected(WavError::WriteFailed);
        }

        isOpen_ = true;
        return {};
    }

    // Writes `frames` stereo pairs from `interleavedStereo` (size >= frames * 2).
    [[nodiscard]] WavResult<void> writeStereoFrames(std::span<const float> interleavedStereo,
                                                    size_t frames) {
        if (!isOpen_) {
            return std::unexpected(WavError::NotOpen);
        }
        if (frames == 0) {
            return {};
        }
        if (interleavedStereo.size() < frames * 2) {
            return std::unexpected(WavError::BufferTooSmall);
        }

        const size_t floatCount = frames * 2;
        outScratch_.resize(floatCount);
        for (size_t i = 0; i < floatCount; ++i) {
            outScratch_[i] = detail::floatToBits(interleavedStereo[i]);
        }

        if (!stream_.write(reinterpret_cast<const char*>(outScratch_.data()),
                           static_cast<std::streamsize>(outScratch_.size() * sizeof(uint32_t)))) {
            return std::unexpected(WavError::WriteFailed);
        }

        framesWritten_ += static_cast<uint64_t>(frames);
        return {};
    }

    // Finalizes RIFF/data chunk sizes and closes the stream.
    [[nodiscard]] WavResult<void> close() {
        if (!isOpen_) {
            return {};
        }

        const uint32_t dataBytes = static_cast<uint32_t>(
            std::min<uint64_t>(framesWritten_ * 2ULL * sizeof(float), 0xFFFFFFFFULL));
        const uint32_t riffBytes = 36u + dataBytes;

        stream_.seekp(4, std::ios::beg);
        const bool okRiff = detail::writePod(stream_, riffBytes);

        stream_.seekp(40, std::ios::beg);
        const bool okData = detail::writePod(stream_, dataBytes);

        stream_.flush();
        stream_.close();
        isOpen_ = false;

        if (!okRiff || !okData) {
            return std::unexpected(WavError::WriteFailed);
        }
        return {};
    }

    [[nodiscard]] bool isOpen() const noexcept { return isOpen_; }
    [[nodiscard]] uint64_t framesWritten() const noexcept { return framesWritten_; }

private:
    [[nodiscard]] bool writeHeaderPlaceholder() {
        constexpr uint16_t kChannels = 2;
        constexpr uint16_t kBitsPerSample = 32;
        constexpr uint16_t kAudioFormatFloat = 3;
        constexpr uint16_t kBlockAlign = kChannels * (kBitsPerSample / 8);
        const uint32_t byteRate = sampleRate_ * static_cast<uint32_t>(kBlockAlign);
        constexpr uint32_t kFmtChunkSize = 16;
        constexpr uint32_t kPlaceholderSize = 0;

        const std::array<char, 4> riff{'R', 'I', 'F', 'F'};
        const std::array<char, 4> wave{'W', 'A', 'V', 'E'};
        const std::array<char, 4> fmt{'f', 'm', 't', ' '};
        const std::array<char, 4> data{'d', 'a', 't', 'a'};

        return detail::writePod(stream_, riff) &&
               detail::writePod(stream_, kPlaceholderSize) &&
               detail::writePod(stream_, wave) &&
               detail::writePod(stream_, fmt) &&
               detail::writePod(stream_, kFmtChunkSize) &&
               detail::writePod(stream_, kAudioFormatFloat) &&
               detail::writePod(stream_, kChannels) &&
               detail::writePod(stream_, sampleRate_) &&
               detail::writePod(stream_, byteRate) &&
               detail::writePod(stream_, kBlockAlign) &&
               detail::writePod(stream_, kBitsPerSample) &&
               detail::writePod(stream_, data) &&
               detail::writePod(stream_, kPlaceholderSize);
    }

    std::ofstream stream_{};
    uint32_t sampleRate_ = 48000;
    uint64_t framesWritten_ = 0;
    bool isOpen_ = false;
    std::vector<uint32_t> outScratch_{};
};

} // namespace rta::sfw::io