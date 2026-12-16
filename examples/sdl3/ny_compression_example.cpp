// ny_compression_example.cpp
//
// New York Parallel Compression + Topographic Bands
//
// Demonstrates a modern C++23 DSP pipeline with:
// 1. New York Parallel Compression (NYPC) with external sidechain
// 2. Topographic 3-band processing (Sub/Body/Air)
// 3. Interactive visualization and control
//
// Usage:
//   ./ny_compression_example --in input.wav --out output.wav --rate 48000
//
// Controls (while running):
//   R  - Toggle recording
//   V  - Toggle visualization
//   1  - Studio54 preset
//   2  - Techno preset
//   M  - Toggle monitor
//   UP/DOWN - Adjust flight perspective
//   Q/A     - Adjust sub->body/kick->body ducking
//   W/S     - Adjust kick->body ducking
//   E/D     - Adjust air width
//   C      - Adjust NY compression threshold
//   X      - Adjust NY compression ratio
//   Y      - Adjust NY compression knee
//   T      - Adjust NY attack/release
//   G      - Adjust NY makeup gain
//   P      - Adjust NY parallel mix
//   B      - Adjust NY drive
//   K      - Adjust sidechain threshold
//   L      - Adjust sidechain duck depth

#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <atomic>
#include <thread>
#include <cmath>
#include <numbers>
#include <algorithm>
#include <ranges>
#include <span>
#include <stop_token>
#include <expected>
#include <string_view>
#include <memory>

#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>

#include "operators/NewYorkCompressionOp.hpp"
#include "operators/TopographicGraphOp.hpp"
#include "operators/OperatorPipeline.hpp"

// Simple WAV file reader (C++23 version)
struct WavHeader {
    uint32_t riff;
    uint32_t file_size;
    uint32_t wave;
    uint32_t fmt_size;
    uint16_t fmt_1;
    uint16_t fmt_2;
    uint32_t fmt_3;
    uint32_t fmt_4;
    uint32_t fmt_5;
    uint32_t fmt_6;
    uint32_t data_size;
    uint32_t data;
};

static bool readWavHeader(const std::vector<uint8_t>& data, WavHeader& header) {
    if (data.size() < sizeof(WavHeader)) return false;
    header.riff = *reinterpret_cast<const uint32_t*>(data.data());
    header.file_size = *reinterpret_cast<const uint32_t*>(data.data() + 4);
    header.wave = *reinterpret_cast<const uint32_t*>(data.data() + 8);
    header.fmt_size = *reinterpret_cast<const uint32_t*>(data.data() + 12);
    header.fmt_1 = *reinterpret_cast<const uint16_t*>(data.data() + 16);
    header.fmt_2 = *reinterpret_cast<const uint16_t*>(data.data() + 18);
    header.fmt_3 = *reinterpret_cast<const uint32_t*>(data.data() + 20);
    header.fmt_4 = *reinterpret_cast<const uint32_t*>(data.data() + 24);
    header.fmt_5 = *reinterpret_cast<const uint32_t*>(data.data() + 28);
    header.fmt_6 = *reinterpret_cast<const uint32_t*>(data.data() + 32);
    header.data_size = *reinterpret_cast<const uint32_t*>(data.data() + 36);
    header.data = *reinterpret_cast<const uint32_t*>(data.data() + 40);
    return true;
}

static std::vector<float> decodeWavToFloat(const std::vector<uint8_t>& data) {
    WavHeader header;
    if (!readWavHeader(data, header)) {
        throw std::runtime_error("Invalid WAV header");
    }

    std::vector<float> samples;
    size_t sample_offset = 44;

    if (header.fmt_1 == 1) {
        // 16-bit PCM
        const int16_t* pcm_data = reinterpret_cast<const int16_t*>(data.data() + sample_offset);
        size_t num_samples = header.data_size / 4;
        samples.resize(num_samples * 2);
        for (size_t i = 0; i < num_samples; ++i) {
            samples[i * 2] = static_cast<float>(pcm_data[i * 2]) / 32768.0f;
            samples[i * 2 + 1] = static_cast<float>(pcm_data[i * 2 + 1]) / 32768.0f;
        }
    } else if (header.fmt_1 == 6) {
        // 32-bit float
        const float* float_data = reinterpret_cast<const float*>(data.data() + sample_offset);
        size_t num_samples = header.data_size / 8;
        samples.resize(num_samples * 2);
        for (size_t i = 0; i < num_samples; ++i) {
            samples[i * 2] = float_data[i * 2];
            samples[i * 2 + 1] = float_data[i * 2 + 1];
        }
    } else {
        throw std::runtime_error("Unsupported WAV format");
    }

    return samples;
}

// Simple WAV file writer
static void writeWavFile(const std::string& path, const std::vector<float>& samples,
                        int sampleRate, int channels, int bitsPerSample) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Failed to open output file for writing");
    }

    size_t numSamples = samples.size() / 2;
    size_t bytesPerSample = (bitsPerSample == 16) ? 2 : 4;
    size_t dataSize = numSamples * bytesPerSample * channels;

    // RIFF header
    file.write("RIFF", 4);
    file.write(reinterpret_cast<const char*>(&dataSize + 36), 4);
    file.write("WAVE", 4);

    // fmt chunk
    file.write("fmt ", 4);
    file.write(reinterpret_cast<const char*>(&bitsPerSample == 16 ? 16 : 40), 4);
    file.write(reinterpret_cast<const char*>(&channels), 2);
    file.write(reinterpret_cast<const char*>(&sampleRate), 4);
    uint32_t byteRate = sampleRate * bytesPerSample * channels;
    file.write(reinterpret_cast<const char*>(&byteRate), 4);
    uint16_t blockAlign = channels * bytesPerSample;
    file.write(reinterpret_cast<const char*>(&blockAlign), 2);
    file.write(reinterpret_cast<const char*>(&bitsPerSample), 2);

    // data chunk
    file.write("data", 4);
    file.write(reinterpret_cast<const char*>(&dataSize), 4);

    if (bitsPerSample == 16) {
        std::vector<int16_t> pcmData(samples.size() / 2 * channels);
        for (size_t i = 0; i < samples.size(); i += 2) {
            float s = samples[i];
            float s2 = samples[i + 1];
            pcmData[i * channels] = static_cast<int16_t>(s * 32767.0f);
            pcmData[i * channels + 1] = static_cast<int16_t>(s2 * 32767.0f);
        }
        file.write(reinterpret_cast<const char*>(pcmData.data()), pcmData.size() * 2);
    } else {
        const float* floatData = samples.data();
        file.write(reinterpret_cast<const char*>(floatData), samples.size() * sizeof(float));
    }

    file.close();
}

// New York Parallel Compression configuration
struct NewYorkCompConfig {
    float thresholdDb = -24.0f;
    float ratio = 4.0f;
    float kneeDb = 3.0f;
    float attackMs = 3.0f;
    float releaseMs = 50.0f;
    float makeupDb = 6.0f;
    float parallelMix = 0.5f;
    float drive = 1.0f;
    SidechainSource scSource = SidechainSource::ExternalSpan;
    float scThresholdDb = -16.0f;
    float scDuckDepth = 0.5f;
};

// New York Parallel Compression operator configuration
struct NewYorkCompParams {
    NewYorkCompConfig config;
    float sampleRate = 48000.0f;
};

// Simple visualizer for compression processing
struct CompressionVisualizer {
    std::atomic<bool> running{true};
    std::atomic<bool> vizOnly{false};
    std::atomic<int> preset{0}; // 0 = Studio54, 1 = Techno
    std::atomic<int> threshold{0}; // -24 to 0 dB
    std::atomic<int> ratio{4}; // 1:1 to 20:1
    std::atomic<int> knee{3}; // 0 to 10 dB
    std::atomic<int> attack{3}; // 0 to 100 ms
    std::atomic<int> release{50}; // 0 to 200 ms
    std::atomic<int> makeup{6}; // 0 to 12 dB
    std::atomic<int> parallelMix{50}; // 0 to 100%
    std::atomic<int> drive{0}; // 0 to 2 (0 = no drive, 2 = max)
    std::atomic<int> scThreshold{0}; // -24 to 0 dB
    std::atomic<int> scDuckDepth{50}; // 0 to 100%

    void toggleViz() {
        vizOnly = !vizOnly;
    }

    void setPreset(int id) {
        preset = id;
        if (id == 0) {
            threshold = -24;
            ratio = 4;
            knee = 3;
            attack = 3;
            release = 50;
            makeup = 6;
            parallelMix = 50;
            drive = 0;
            scThreshold = -16;
            scDuckDepth = 50;
        } else {
            threshold = -26;
            ratio = 10;
            knee = 6;
            attack = 2;
            release = 85;
            makeup = 7;
            parallelMix = 35;
            drive = 20;
            scThreshold = -16;
            scDuckDepth = 55;
        }
    }

    void setThreshold(int val) {
        threshold = std::clamp(val, -24, 0);
    }

    void setRatio(int val) {
        ratio = std::clamp(val, 1, 20);
    }

    void setKnee(int val) {
        knee = std::clamp(val, 0, 10);
    }

    void setAttack(int val) {
        attack = std::clamp(val, 0, 100);
    }

    void setRelease(int val) {
        release = std::clamp(val, 0, 200);
    }

    void setMakeup(int val) {
        makeup = std::clamp(val, 0, 12);
    }

    void setParallelMix(int val) {
        parallelMix = std::clamp(val, 0, 100);
    }

    void setDrive(int val) {
        drive = std::clamp(val, 0, 2);
    }

    void setScThreshold(int val) {
        scThreshold = std::clamp(val, -24, 0);
    }

    void setScDuckDepth(int val) {
        scDuckDepth = std::clamp(val, 0, 100);
    }
};

int main(int argc, char* argv[]) {
    using namespace rta::sfw::ops;

    std::string inputPath = "input.wav";
    std::string outputPath = "output.wav";
    int sampleRate = 48000;
    bool saveOutput = true;

    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--in" && i + 1 < argc) {
            inputPath = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            outputPath = argv[++i];
        } else if (arg == "--rate" && i + 1 < argc) {
            sampleRate = std::stoi(argv[++i]);
        } else if (arg == "--no-save") {
            saveOutput = false;
        }
    }

    std::cout << "=== New York Parallel Compression + Topographic Bands ===\n";
    std::cout << "Input: " << inputPath << "\n";
    std::cout << "Output: " << outputPath << "\n";
    std::cout << "Sample Rate: " << sampleRate << " Hz\n\n";

    // Load input WAV file
    std::vector<uint8_t> wavData;
    {
        std::ifstream file(inputPath, std::ios::binary);
        if (!file) {
            std::cerr << "Failed to open input file: " << inputPath << "\n";
            return 1;
        }
        file.seekg(0, std::ios::end);
        wavData.resize(file.tellg());
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char*>(wavData.data()), wavData.size());
    }

    // Decode WAV to float
    std::vector<float> mixStereo = decodeWavToFloat(wavData);
    std::vector<float> kickSidechainStereo(mixStereo.size());

    // Copy kick sidechain from mix (or load separately)
    for (size_t i = 0; i < mixStereo.size(); ++i) {
        kickSidechainStereo[i] = mixStereo[i];
    }

    std::cout << "Loaded " << mixStereo.size() / 2 << " frames of stereo audio\n";

    // Initialize operators
    NewYorkCompConfig nyConfig{
        .thresholdDb = -24.0f,
        .ratio = 4.0f,
        .kneeDb = 3.0f,
        .attackMs = 3.0f,
        .releaseMs = 50.0f,
        .makeupDb = 6.0f,
        .parallelMix = 0.5f,
        .drive = 1.0f,
        .scSource = SidechainSource::ExternalSpan,
        .scThresholdDb = -16.0f,
        .scDuckDepth = 0.5f
    };

    NewYorkCompressionOp<2048> nyComp{
        "NYParallel",
        nyConfig
    };

    TopographicGraphOp<2048> bandsOp{"TopoBands"};

    // Create pipeline
    OperatorPipeline<NewYorkCompressionOp<2048>, TopographicGraphOp<2048>> pipeline{nyComp, bandsOp};

    // Configure operators
    if (auto cfg = pipeline.configure(static_cast<float>(sampleRate), 2); !cfg) {
        std::cerr << "Failed configuring operators (err=" << static_cast<unsigned>(cfg.error()) << ")\n";
        return 1;
    }

    // Initialize visualizer
    CompressionVisualizer viz;
    viz.setPreset(preset);

    // Main loop
    int frameCount = 0;
    const int maxFrames = 300; // ~6 seconds at 48kHz

    while (viz.running && frameCount < maxFrames) {
        // Process events
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                viz.running = false;
                break;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                switch (ev.key.key) {
                    case SDLK_r:
                        viz.toggleViz();
                        break;
                    case SDLK_1:
                        viz.setPreset(0);
                        break;
                    case SDLK_2:
                        viz.setPreset(1);
                        break;
                    case SDLK_m:
                        // Toggle monitor (playback)
                        break;
                    case SDLK_UP:
                        viz.setFlight(viz.flight + 10);
                        break;
                    case SDLK_DOWN:
                        viz.setFlight(viz.flight - 10);
                        break;
                    case SDLK_q:
                        viz.setSubToBody(viz.subToBody + 10);
                        break;
                    case SDLK_a:
                        viz.setSubToBody(viz.subToBody - 10);
                        break;
                    case SDLK_w:
                        viz.setKickToBody(viz.kickToBody + 10);
                        break;
                    case SDLK_s:
                        viz.setKickToBody(viz.kickToBody - 10);
                        break;
                    case SDLK_e:
                        viz.setAirWidth(viz.airWidth + 20);
                        break;
                    case SDLK_d:
                        viz.setAirWidth(viz.airWidth - 20);
                        break;
                    case SDLK_c:
                        viz.setThreshold(viz.threshold + 1);
                        break;
                    case SDLK_x:
                        viz.setRatio(viz.ratio + 1);
                        break;
                    case SDLK_y:
                        viz.setKnee(viz.knee + 1);
                        break;
                    case SDLK_t:
                        viz.setAttack(viz.attack + 5);
                        break;
                    case SDLK_g:
                        viz.setMakeup(viz.makeup + 1);
                        break;
                    case SDLK_p:
                        viz.setParallelMix(viz.parallelMix + 5);
                        break;
                    case SDLK_b:
                        viz.setDrive(viz.drive + 5);
                        break;
                    case SDLK_k:
                        viz.setScThreshold(viz.scThreshold + 1);
                        break;
                    case SDLK_l:
                        viz.setScDuckDepth(viz.scDuckDepth + 5);
                        break;
                    default:
                        break;
                }
            }
        }

        // Update NY compression parameters
        NewYorkCompConfig nyConfig{
            .thresholdDb = viz.threshold,
            .ratio = viz.ratio,
            .kneeDb = viz.knee,
            .attackMs = viz.attack,
            .releaseMs = viz.release,
            .makeupDb = viz.makeup,
            .parallelMix = viz.parallelMix / 100.0f,
            .drive = viz.drive / 20.0f,
            .scSource = SidechainSource::ExternalSpan,
            .scThresholdDb = viz.scThreshold,
            .scDuckDepth = viz.scDuckDepth / 100.0f
        };

        nyComp.config = nyConfig;

        // Process audio
        size_t frames = mixStereo.size() / 2;

        // Process through NY compression with sidechain
        if (auto res = nyComp.processWithSidechain(mixStereo, kickSidechainStereo, frames); !res) {
            std::cerr << "NY Compression error: " << static_cast<unsigned>(res.error()) << "\n";
        }

        // Process through topographic bands
        if (auto res = bandsOp.processInPlace(mixStereo, frames); !res) {
            std::cerr << "Bands processing error: " << static_cast<unsigned>(res.error()) << "\n";
        }

        frameCount++;

        // Render frame
        SDL_SetRenderDrawColor(renderer, 10, 12, 16, 255);
        SDL_RenderClear(renderer);

        // Draw visualization
        if (viz.vizOnly) {
            // Draw compression parameters
            float paramHeight = 120.0f;
            float segWidth = (windowWidth - 100.0f) / 3.0f;
            float paramY = windowHeight - paramHeight - 20.0f;

            // Compression ratio
            SDL_SetRenderDrawColor(renderer, 100, 150, 200, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f, paramY, segWidth, paramHeight * viz.ratio / 20.0f});

            // Compression threshold
            SDL_SetRenderDrawColor(renderer, 150, 100, 200, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + segWidth, paramY, segWidth, paramHeight * (viz.threshold + 24) / 24.0f});

            // Sidechain threshold
            SDL_SetRenderDrawColor(renderer, 200, 150, 100, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + segWidth * 2, paramY, segWidth, paramHeight * (viz.scThreshold + 24) / 24.0f});
        } else {
            // Draw compression and bands visualization
            float compHeight = 80.0f;
            float bandsHeight = 80.0f;
            float vizHeight = windowHeight - compHeight - bandsHeight - 40.0f;

            // Draw compression parameters
            float paramHeight = 100.0f;
            float segWidth = (windowWidth - 100.0f) / 3.0f;
            float paramY = vizHeight;

            // Compression ratio
            SDL_SetRenderDrawColor(renderer, 100, 150, 200, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f, paramY, segWidth, paramHeight * viz.ratio / 20.0f});

            // Compression threshold
            SDL_SetRenderDrawColor(renderer, 150, 100, 200, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + segWidth, paramY, segWidth, paramHeight * (viz.threshold + 24) / 24.0f});

            // Sidechain threshold
            SDL_SetRenderDrawColor(renderer, 200, 150, 100, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + segWidth * 2, paramY, segWidth, paramHeight * (viz.scThreshold + 24) / 24.0f});

            // Draw band levels
            float bandHeight = 80.0f;
            float bandY = vizHeight - bandHeight;

            // Sub band
            float sub = 0.0f;
            if (bandsOp.at<1>().configured()) {
                const auto& sig = bandsOp.at<1>().significators();
                sub = sig.subRms * 2.0f;
            }
            SDL_SetRenderDrawColor(renderer, 255, 130, 50, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f, bandY, 100.0f, bandHeight * sub});

            // Body band
            float body = 0.0f;
            if (bandsOp.at<1>().configured()) {
                const auto& sig = bandsOp.at<1>().significators();
                body = sig.bodyRms * 2.0f;
            }
            SDL_SetRenderDrawColor(renderer, 235, 195, 60, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + 100.0f, bandY, 100.0f, bandHeight * body});

            // Air band
            float air = 0.0f;
            if (bandsOp.at<1>().configured()) {
                const auto& sig = bandsOp.at<1>().significators();
                air = sig.airRms * 2.0f;
            }
            SDL_SetRenderDrawColor(renderer, 90, 200, 255, 255);
            SDL_RenderFillRect(renderer, &SDL_FRect{20.0f + 200.0f, bandY, 100.0f, bandHeight * air});
        }

        SDL_RenderPresent(renderer);

        // Update status
        std::cout << "\r"
                  << "[VIZ=" << (viz.vizOnly ? "ON" : "OFF") << "] "
                  << "NY: Threshold=" << viz.threshold << "dB | Ratio=" << viz.ratio << ":1 | "
                  << "Bands: Sub=" << bandsOp.at<1>().significators().subRms * 1000.0f
                  << " Body=" << bandsOp.at<1>().significators().bodyRms * 1000.0f
                  << " Air=" << bandsOp.at<1>().significators().airRms * 1000.0f
                  << " frames=" << frameCount
                  << "   ";
        std::cout.flush();

        SDL_Delay(16);
    }

    // Save output if requested
    if (saveOutput) {
        writeWavFile(outputPath, mixStereo, sampleRate, 2, 16);
        std::cout << "\nSaved output to: " << outputPath << "\n";
    }

    std::cout << "\n=== Processing Complete ===\n";
    return 0;
}
