#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string_view>

#include "rtacc/io/WavStreamIo.hpp"

#include "rtacc/operators/OperatorPipeline.hpp"
#include "rtacc/operators/TopographicGraphOp.hpp"

namespace {

constexpr size_t kStreamBlockFrames = 1024;

struct VariantParams {
    int preset = 0;
    bool hasFlight = false;
    float flight = 0.0f;
    bool hasAirWidth = false;
    float airWidth = 1.0f;
    rta::sfw::ops::MatrixWeights matrix{};
};

void applyParams(rta::sfw::ops::TopographicGraphOp<kStreamBlockFrames>& op,
                 const VariantParams& p) noexcept {
    op.applyPreset(p.preset);
    op.setMatrixWeights(p.matrix);
    if (p.hasFlight) op.setFlight(p.flight);
    if (p.hasAirWidth) op.setAirWidth(p.airWidth);
}

bool renderPass(std::string_view inPath,
                std::string_view outPath,
                int sampleRate,
                const VariantParams& params) {
    RtaWavReader reader{};
    if (!rta_wav_reader_open(&reader, inPath.data(), sampleRate, 2)) {
        std::fprintf(stderr, "Failed to open input WAV '%.*s'.\n",
                     static_cast<int>(inPath.size()), inPath.data());
        return false;
    }

    RtaWavWriter writer{};
    if (!rta_wav_writer_open(&writer, outPath.data(), sampleRate, 2)) {
        std::fprintf(stderr, "Failed to open output WAV '%.*s'.\n",
                     static_cast<int>(outPath.size()), outPath.data());
        rta_wav_reader_close(&reader);
        return false;
    }

    rta::sfw::ops::TopographicGraphOp<kStreamBlockFrames> graphOp{"RtaGraph"};
    if (auto cfg = graphOp.configure(static_cast<float>(sampleRate), 2); !cfg) {
        std::fprintf(stderr, "Failed configuring operator (err=%u).\n",
                     static_cast<unsigned>(cfg.error()));
        rta_wav_writer_close(&writer);
        rta_wav_reader_close(&reader);
        return false;
    }
    applyParams(graphOp, params);

    std::array<float, kStreamBlockFrames * 2> inBuf{};
    bool ok = true;

    for (;;) {
        const size_t n = rta_wav_reader_read_f32(&reader, inBuf.data(), kStreamBlockFrames);
        if (n == 0) break;

        std::span<float> stereoSpan{inBuf.data(), n * 2};
        if (auto res = graphOp.processInPlace(stereoSpan, n); !res) {
            std::fprintf(stderr, "DSP error (err=%u).\n", static_cast<unsigned>(res.error()));
            ok = false;
            break;
        }

        if (!rta_wav_writer_write_f32(&writer, stereoSpan.data(), n)) {
            std::fprintf(stderr, "Failed writing output '%.*s'.\n",
                         static_cast<int>(outPath.size()), outPath.data());
            ok = false;
            break;
        }
    }

    const auto sig = graphOp.significators();
    std::printf("Rendered -> %.*s (preset=%d, sub=%.3f, body=%.3f, air=%.3f, kick=%.3f)\n",
                static_cast<int>(outPath.size()), outPath.data(),
                params.preset,
                static_cast<double>(sig.subRms),
                static_cast<double>(sig.bodyRms),
                static_cast<double>(sig.airRms),
                static_cast<double>(sig.kickEnv));

    rta_wav_writer_close(&writer);
    rta_wav_reader_close(&reader);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s --in <input.wav> [--out <output.wav>] [--rate <hz>] [--preset <0|1>] [--flight <0..1>]\n",
                     argv[0]);
        return 1;
    }

    std::string_view inPath{};
    std::string_view outPath{"finalized.wav"};
    int sampleRate = 48000;
    VariantParams params{};

    for (int i = 1; i < argc; ++i) {
        std::string_view arg{argv[i]};
        if ((arg == "-i" || arg == "--in") && i + 1 < argc) {
            inPath = argv[++i];
        } else if ((arg == "-o" || arg == "--out") && i + 1 < argc) {
            outPath = argv[++i];
        } else if (arg == "--rate" && i + 1 < argc) {
            sampleRate = std::atoi(argv[++i]);
        } else if (arg == "--preset" && i + 1 < argc) {
            params.preset = std::atoi(argv[++i]);
        } else if (arg == "--flight" && i + 1 < argc) {
            params.hasFlight = true;
            params.flight = std::strtof(argv[++i], nullptr);
        } else if (arg == "--air-width" && i + 1 < argc) {
            params.hasAirWidth = true;
            params.airWidth = std::strtof(argv[++i], nullptr);
        }
    }

    if (inPath.empty()) {
        std::fprintf(stderr, "Missing --in <input.wav>\n");
        return 1;
    }

    if (!SDL_Init(SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const bool ok = renderPass(inPath, outPath, sampleRate, params);
    SDL_Quit();
    return ok ? 0 : 1;
}
