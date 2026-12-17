#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string_view>

#include "rtacc/io/WavStreamIo.hpp"
#include "rtacc/operators/NewYorkCompressionOp.hpp"
#include "rtacc/operators/OperatorPipeline.hpp"
#include "rtacc/operators/StereoResamplerOp.hpp"
#include "rtacc/operators/TopographicGraphOp.hpp"

namespace {

constexpr size_t kInBlockFrames = 1024;
constexpr size_t kMaxOutFrames = 4096;

struct CliOptions {
    std::string_view inPath{};
    std::string_view outPath{"resampled_finalized.wav"};
    float targetSampleRate = 48000.0f;
    int preset = 0;
    float flight = 0.0f;
    float nyMix = 0.30f;
    float nyDuckDepth = 0.45f;
};

void printUsage(const char* prog) noexcept {
    std::fprintf(stderr,
        "Usage: %s --in <input.wav> [options]\n"
        "  -i, --in <path>          Input WAV file\n"
        "  -o, --out <path>         Output WAV file (default: resampled_finalized.wav)\n"
        "  --rate <hz>              Target output sample rate (default: 48000)\n"
        "  --preset <0|1>           Topographic preset: 0=Studio54, 1=Techno (default: 0)\n"
        "  --flight <0.0..1.0>      Frog-to-Flight perspective tilt (default: 0.0)\n"
        "  --ny-mix <0.0..1.0>      New York parallel wet mix (default: 0.30)\n"
        "  --ny-duck <0.0..1.0>     Low-band sidechain duck depth on NY wet branch (default: 0.45)\n",
        prog);
}

bool parseArgs(int argc, char** argv, CliOptions& opts) noexcept {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if ((arg == "-h" || arg == "--help")) {
            printUsage(argv[0]);
            return false;
        }
        if ((arg == "-i" || arg == "--in") && i + 1 < argc) {
            opts.inPath = argv[++i];
        } else if ((arg == "-o" || arg == "--out") && i + 1 < argc) {
            opts.outPath = argv[++i];
        } else if (arg == "--rate" && i + 1 < argc) {
            const float r = std::strtof(argv[++i], nullptr);
            if (r >= 8000.0f && r <= 192000.0f) {
                opts.targetSampleRate = r;
            }
        } else if (arg == "--preset" && i + 1 < argc) {
            opts.preset = std::atoi(argv[++i]);
        } else if (arg == "--flight" && i + 1 < argc) {
            opts.flight = std::strtof(argv[++i], nullptr);
        } else if (arg == "--ny-mix" && i + 1 < argc) {
            opts.nyMix = std::strtof(argv[++i], nullptr);
        } else if (arg == "--ny-duck" && i + 1 < argc) {
            opts.nyDuckDepth = std::strtof(argv[++i], nullptr);
        } else {
            std::fprintf(stderr, "Unknown or incomplete argument: %s\n", argv[i]);
            printUsage(argv[0]);
            return false;
        }
    }

    if (opts.inPath.empty()) {
        std::fprintf(stderr, "Error: --in <input.wav> is required.\n");
        printUsage(argv[0]);
        return false;
    }
    return true;
}

bool runPipelineOnWav(const CliOptions& opts) {
    using namespace rta::sfw::io;
    using namespace rta::sfw::ops;

    WavStereoReader reader;
    if (auto r = reader.open(opts.inPath); !r) {
        std::fprintf(stderr, "Failed to open input WAV '%.*s' (err=%u)\n",
                     static_cast<int>(opts.inPath.size()), opts.inPath.data(),
                     static_cast<unsigned>(r.error()));
        return false;
    }

    const float srcRate = static_cast<float>(reader.sampleRate());
    const float dstRate = opts.targetSampleRate;

    WavStereoWriter writer;
    if (auto w = writer.open(opts.outPath, static_cast<uint32_t>(dstRate)); !w) {
        std::fprintf(stderr, "Failed to open output WAV '%.*s' (err=%u)\n",
                     static_cast<int>(opts.outPath.size()), opts.outPath.data(),
                     static_cast<unsigned>(w.error()));
        return false;
    }

    StereoResamplerOp<kInBlockFrames, kMaxOutFrames> resampler{
        "StereoResampler",
        StereoResamplerConfig{.inputSampleRate = srcRate, .outputSampleRate = dstRate}
    };
    if (auto cfg = resampler.configure(dstRate, 2); !cfg) {
        std::fprintf(stderr, "Resampler configure failed (err=%u)\n",
                     static_cast<unsigned>(cfg.error()));
        return false;
    }

    NewYorkCompressionOp<kMaxOutFrames> nyComp{
        "NYParallel",
        NewYorkCompConfig{
            .thresholdDb = -24.0f,
            .ratio = 8.0f,
            .kneeDb = 6.0f,
            .attackMs = 3.0f,
            .releaseMs = 90.0f,
            .makeupDb = 6.0f,
            .parallelMix = opts.nyMix,
            .drive = 1.15f,
            .scSource = SidechainSource::LowBandKey,
            .scThresholdDb = -16.0f,
            .scDuckDepth = opts.nyDuckDepth
        }
    };

    TopographicGraphOp<kMaxOutFrames> topoGraph{"TopographicGraph"};

    OperatorPipeline dspStage{nyComp, topoGraph};
    if (auto cfg = dspStage.configure(dstRate, 2); !cfg) {
        std::fprintf(stderr, "DSP pipeline configure failed (err=%u)\n",
                     static_cast<unsigned>(cfg.error()));
        return false;
    }
    dspStage.at<1>().applyPreset(opts.preset);
    dspStage.at<1>().setFlight(opts.flight);

    std::array<float, kInBlockFrames * 2> inBuf{};
    std::array<float, kMaxOutFrames * 2> resampledBuf{};
    uint64_t totalInFrames = 0;
    uint64_t totalOutFrames = 0;

    for (;;) {
        auto readRes = reader.readStereoFrames(inBuf, kInBlockFrames);
        if (!readRes) {
            std::fprintf(stderr, "Read error (err=%u)\n",
                         static_cast<unsigned>(readRes.error()));
            return false;
        }

        const size_t readFrames = *readRes;
        if (readFrames == 0) {
            break;
        }
        totalInFrames += static_cast<uint64_t>(readFrames);

        auto rsRes = resampler.resample(inBuf, readFrames, resampledBuf, kMaxOutFrames);
        if (!rsRes) {
            std::fprintf(stderr, "Resample error (err=%u)\n",
                         static_cast<unsigned>(rsRes.error()));
            return false;
        }

        const size_t outFrames = *rsRes;
        if (outFrames == 0) {
            continue;
        }

        std::span<float> stereoSpan{resampledBuf.data(), outFrames * 2};
        if (auto procRes = dspStage.processInPlace(stereoSpan, outFrames); !procRes) {
            std::fprintf(stderr, "DSP pipeline error (err=%u)\n",
                         static_cast<unsigned>(procRes.error()));
            return false;
        }

        if (auto wrRes = writer.writeStereoFrames(stereoSpan, outFrames); !wrRes) {
            std::fprintf(stderr, "Write error (err=%u)\n",
                         static_cast<unsigned>(wrRes.error()));
            return false;
        }
        totalOutFrames += static_cast<uint64_t>(outFrames);
    }

    if (auto fin = writer.close(); !fin) {
        std::fprintf(stderr, "WAV finalize error (err=%u)\n",
                     static_cast<unsigned>(fin.error()));
        return false;
    }

    const auto& sig = dspStage.at<1>().significators();
    std::printf("Done: %.*s | %.0f Hz -> %.0f Hz | inFrames=%llu outFrames=%llu | "
                "sub=%.3f body=%.3f air=%.3f kick=%.3f\n",
                static_cast<int>(opts.outPath.size()), opts.outPath.data(),
                static_cast<double>(srcRate), static_cast<double>(dstRate),
                static_cast<unsigned long long>(totalInFrames),
                static_cast<unsigned long long>(totalOutFrames),
                static_cast<double>(sig.subRms),
                static_cast<double>(sig.bodyRms),
                static_cast<double>(sig.airRms),
                static_cast<double>(sig.kickEnv));
    return true;
}

} // namespace

int main(int argc, char** argv) {
    CliOptions opts{};
    if (!parseArgs(argc, argv, opts)) {
        return 1;
    }
    return runPipelineOnWav(opts) ? 0 : 1;
}
