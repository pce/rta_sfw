#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

#include "StemMixerBus.hpp"
#include "UmxhqStftWiener.hpp"

// Concept matching our earlier C++23 operator contract
template <typename Op>
concept BusFinalizerOp = requires(Op& op, std::span<float> samples, size_t frames, float sr, int ch) {
    { op.configure(sr, ch) };
    { op.processInPlace(samples, frames) };
    { op.reset() };
};

struct NoopBusFinalizer {
    void configure(float, int) noexcept {}
    void processInPlace(std::span<float>, size_t) noexcept {}
    void reset() noexcept {}
};

template <rta::sfw_umx::MaskEstimator Estimator = rta::sfw_umx::SpectralBandMaskEstimator,
          BusFinalizerOp Finalizer = NoopBusFinalizer,
          size_t ChunkFrames = 1024>
class StemSeparationController {
public:
    StemSeparationController(rta::sfw_umx::StftConfig cfg,
                           Estimator estimator,
                           Finalizer finalizer = Finalizer{})
        : processor_(cfg, std::move(estimator)),
          finalizer_(std::move(finalizer)) {}

    ~StemSeparationController() noexcept { shutdown(); }

    StemSeparationController(const StemSeparationController&) = delete;
    StemSeparationController& operator=(const StemSeparationController&) = delete;

    [[nodiscard]] bool initializeAudio(float sampleRate = 44100.0f) noexcept {
        shutdown();

        spec_.format = SDL_AUDIO_F32;
        spec_.channels = 2;
        spec_.freq = static_cast<int>(sampleRate);

        finalizer_.configure(static_cast<float>(spec_.freq), spec_.channels);

        stream_ = SDL_OpenAudioDeviceStream(
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
            &spec_,
            &StemSeparationController::streamCallback,
            this
        );
        return stream_ != nullptr;
    }

    void shutdown() noexcept {
        mixer_.setPlaying(false);
        cancelSeparation();
        if (stream_) {
            SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        }
    }

    // Launches a std::jthread to separate `stereoMix` into 4 stems off-thread.
    void startSeparation(std::vector<float>&& stereoMix, float sampleRate, bool autoPlay = true) {
        cancelSeparation();
        autoPlayOnComplete_.store(autoPlay, std::memory_order_release);
        readyFlag_.store(false, std::memory_order_release);
        separating_.store(true, std::memory_order_release);

        worker_ = std::jthread([this,
                                input = std::move(stereoMix),
                                sampleRate](std::stop_token st) mutable {
            const size_t totalFrames = input.size() / 2;
            auto res = processor_.separateStereo(input, totalFrames, sampleRate, st);
            if (res && !st.stop_requested()) {
                completedStems_ = std::move(*res);
                readyFlag_.store(true, std::memory_order_release);
            }
            separating_.store(false, std::memory_order_release);
        });
    }

    void cancelSeparation() noexcept {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
        separating_.store(false, std::memory_order_release);
    }

    // Call on the main/UI thread in Update() to move completed stems into the mixer bus.
    bool pollAndRouteStems() {
        if (!readyFlag_.load(std::memory_order_acquire)) {
            return false;
        }

        rta::sfw_umx::SeparatedStems stems = std::move(completedStems_);
        readyFlag_.store(false, std::memory_order_release);

        mixer_.installSeparatedStems(std::move(stems), /*resetCursor=*/true);

        if (autoPlayOnComplete_.load(std::memory_order_acquire)) {
            play();
        }
        return true;
    }

    void play() noexcept {
        if (!stream_) return;
        mixer_.setPlaying(true);
        SDL_ResumeAudioStreamDevice(stream_);
    }

    void pause() noexcept {
        if (!stream_) return;
        mixer_.setPlaying(false);
        SDL_PauseAudioStreamDevice(stream_);
    }

    [[nodiscard]] bool isSeparating() const noexcept {
        return separating_.load(std::memory_order_acquire);
    }

    [[nodiscard]] rta::sfw_umx::StemMixerBus& mixer() noexcept { return mixer_; }
    [[nodiscard]] const rta::sfw_umx::StemMixerBus& mixer() const noexcept { return mixer_; }

    [[nodiscard]] Finalizer& finalizer() noexcept { return finalizer_; }
    [[nodiscard]] const Finalizer& finalizer() const noexcept { return finalizer_; }

private:
    static void SDLCALL streamCallback(void* userdata, SDL_AudioStream* stream,
                                       int additionalAmount, int /*totalAmount*/) {
        auto* self = static_cast<StemSeparationController*>(userdata);
        if (!self || !stream || additionalAmount <= 0) {
            return;
        }
        self->onStreamRequest(stream, additionalAmount);
    }

    void onStreamRequest(SDL_AudioStream* stream, int additionalBytes) noexcept {
        constexpr size_t ch = 2;
        constexpr size_t bytesPerFrame = sizeof(float) * ch;
        const size_t frames = std::min(static_cast<size_t>(additionalBytes) / bytesPerFrame, ChunkFrames);
        if (frames == 0) {
            return;
        }

        const size_t floatCount = frames * ch;
        std::span<float> chunk{callbackScratch_.data(), floatCount};

        // 1. Mix active stems (Vocals, Drums, Bass, Other) with gain/pan/mute/solo
        mixer_.mixInto(chunk, frames);

        // 2. Run finalizer (e.g., RtaTopographicGraph) in-place on the mixed stereo bus
        finalizer_.processInPlace(chunk, frames);

        // 3. Push to SDL3 stream
        SDL_PutAudioStreamData(stream, chunk.data(), static_cast<int>(floatCount * sizeof(float)));
    }

    rta::sfw_umx::UmxhqStftWienerProcessor<Estimator> processor_;
    Finalizer finalizer_{};
    rta::sfw_umx::StemMixerBus mixer_{};

    SDL_AudioStream* stream_ = nullptr;
    SDL_AudioSpec spec_{};

    std::jthread worker_{};
    rta::sfw_umx::SeparatedStems completedStems_{};
    std::array<float, ChunkFrames * 2> callbackScratch_{};

    std::atomic<bool> separating_{false};
    std::atomic<bool> readyFlag_{false};
    std::atomic<bool> autoPlayOnComplete_{true};
};