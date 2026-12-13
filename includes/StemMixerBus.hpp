#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "UmxhqStftWiener.hpp"

namespace rta::sfw_umx {

struct StemChannel {
    StemId stem = StemId::Vocals;
    float gain = 1.0f;
    float pan = 0.0f; // -1.0 (Left) .. 0.0 (Center) .. +1.0 (Right)
    bool muted = false;
    bool solo = false;
    std::vector<float> samples{}; // Interleaved stereo floats
};

// Lock-free stereo stem mixer: reads channel buffers via a published snapshot
// and writes summed stereo frames into `outInterleavedStereo`.
class StemMixerBus {
public:
    StemMixerBus() {
        for (size_t i = 0; i < kNumStems; ++i) {
            channels_[i].stem = static_cast<StemId>(i);
        }
    }

    // Main/UI thread: replace all 4 stem buffers via move semantics and publish
    // a new snapshot index so the audio thread switches cleanly without locking.
    void installSeparatedStems(SeparatedStems&& separated, bool resetCursor = true) {
        const size_t nextIdx = 1u - (activeSnapshot_.load(std::memory_order_acquire) & 1u);
        auto& snap = snapshots_[nextIdx];

        size_t maxFrames = 0;
        for (size_t i = 0; i < kNumStems; ++i) {
            snap[i].stem = static_cast<StemId>(i);
            snap[i].gain = channels_[i].gain;
            snap[i].pan = channels_[i].pan;
            snap[i].muted = channels_[i].muted;
            snap[i].solo = channels_[i].solo;
            snap[i].samples = std::move(separated.stems[i]);

            const size_t chFrames = snap[i].samples.size() / 2;
            maxFrames = std::max(maxFrames, chFrames);
        }

        totalFrames_.store(maxFrames, std::memory_order_release);
        if (resetCursor) {
            frameCursor_.store(0, std::memory_order_release);
        }
        activeSnapshot_.store(nextIdx, std::memory_order_release);
    }

    // Main/UI thread: update channel parameters (gain, pan, mute, solo) on both slots
    // so changes take effect immediately regardless of active slot.
    void setChannelGain(StemId id, float gain) noexcept {
        const float clamped = std::max(0.0f, gain);
        const auto idx = static_cast<size_t>(id);
        channels_[idx].gain = clamped;
        for (auto& snap : snapshots_) snap[idx].gain = clamped;
    }

    void setChannelPan(StemId id, float pan) noexcept {
        const float clamped = std::clamp(pan, -1.0f, 1.0f);
        const auto idx = static_cast<size_t>(id);
        channels_[idx].pan = clamped;
        for (auto& snap : snapshots_) snap[idx].pan = clamped;
    }

    void setChannelMute(StemId id, bool muted) noexcept {
        const auto idx = static_cast<size_t>(id);
        channels_[idx].muted = muted;
        for (auto& snap : snapshots_) snap[idx].muted = muted;
    }

    void setChannelSolo(StemId id, bool solo) noexcept {
        const auto idx = static_cast<size_t>(id);
        channels_[idx].solo = solo;
        for (auto& snap : snapshots_) snap[idx].solo = solo;
    }

    void setPlaying(bool playing) noexcept {
        playing_.store(playing, std::memory_order_release);
    }

    void setLoop(bool loop) noexcept {
        loop_.store(loop, std::memory_order_release);
    }

    void setMasterGain(float gain) noexcept {
        masterGain_.store(std::max(0.0f, gain), std::memory_order_relaxed);
    }

    [[nodiscard]] bool isPlaying() const noexcept {
        return playing_.load(std::memory_order_acquire);
    }

    [[nodiscard]] size_t cursorFrames() const noexcept {
        return frameCursor_.load(std::memory_order_acquire);
    }

    [[nodiscard]] size_t totalFrames() const noexcept {
        return totalFrames_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::span<const float> stemView(StemId id) const noexcept {
        const size_t snapIdx = activeSnapshot_.load(std::memory_order_acquire) & 1u;
        return snapshots_[snapIdx][static_cast<size_t>(id)].samples;
    }

    // Audio thread: zero-copy mix into `outInterleavedStereo` (`frames` stereo pairs).
    void mixInto(std::span<float> outInterleavedStereo, size_t frames) noexcept {
        const size_t neededFloats = frames * 2;
        if (frames == 0 || outInterleavedStereo.size() < neededFloats) {
            return;
        }

        std::ranges::fill(outInterleavedStereo.subspan(0, neededFloats), 0.0f);

        if (!playing_.load(std::memory_order_acquire)) {
            return;
        }

        const size_t maxFrames = totalFrames_.load(std::memory_order_acquire);
        if (maxFrames == 0) {
            return;
        }

        const size_t snapIdx = activeSnapshot_.load(std::memory_order_acquire) & 1u;
        const auto& snap = snapshots_[snapIdx];

        bool anySolo = false;
        for (const auto& ch : snap) {
            if (ch.solo) {
                anySolo = true;
                break;
            }
        }

        // Precompute constant-power pan gains per channel
        std::array<float, kNumStems> gainL{};
        std::array<float, kNumStems> gainR{};
        const float master = masterGain_.load(std::memory_order_relaxed);

        for (size_t s = 0; s < kNumStems; ++s) {
            const auto& ch = snap[s];
            const bool audible = !ch.muted && (!anySolo || ch.solo);
            if (!audible || ch.samples.empty()) {
                gainL[s] = 0.0f;
                gainR[s] = 0.0f;
                continue;
            }
            // pan in [-1, 1] -> angle in [0, pi/2]
            const float angle = (ch.pan + 1.0f) * 0.25f * std::numbers::pi_v<float>;
            gainL[s] = ch.gain * master * std::cos(angle);
            gainR[s] = ch.gain * master * std::sin(angle);
        }

        size_t cursor = frameCursor_.load(std::memory_order_relaxed);
        const bool shouldLoop = loop_.load(std::memory_order_acquire);

        for (size_t f = 0; f < frames; ++f) {
            if (cursor >= maxFrames) {
                if (shouldLoop) {
                    cursor = 0;
                } else {
                    playing_.store(false, std::memory_order_relaxed);
                    break;
                }
            }

            float sumL = 0.0f;
            float sumR = 0.0f;

            for (size_t s = 0; s < kNumStems; ++s) {
                const auto& samples = snap[s].samples;
                const size_t idx = cursor * 2;
                if (idx + 1 < samples.size() && (gainL[s] != 0.0f || gainR[s] != 0.0f)) {
                    sumL += samples[idx] * gainL[s];
                    sumR += samples[idx + 1] * gainR[s];
                }
            }

            outInterleavedStereo[f * 2] = sumL;
            outInterleavedStereo[f * 2 + 1] = sumR;
            ++cursor;
        }

        frameCursor_.store(cursor, std::memory_order_release);
    }

private:
    std::array<StemChannel, kNumStems> channels_{};
    std::array<std::array<StemChannel, kNumStems>, 2> snapshots_{};
    std::atomic<size_t> activeSnapshot_{0};
    std::atomic<size_t> totalFrames_{0};
    std::atomic<size_t> frameCursor_{0};
    std::atomic<bool> playing_{false};
    std::atomic<bool> loop_{false};
    std::atomic<float> masterGain_{0.8f};
};

} // namespace rta::sfw_umx