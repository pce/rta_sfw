#include <array>
#include <cstdio>
#include <span>

#include "operators/NewYorkCompressionOp.hpp"
#include "operators/OperatorPipeline.hpp"
#include "operators/TopographicGraphOp.hpp"

int main() {
    using namespace rta::sfw::ops;

    constexpr size_t kFrames = 512;
    constexpr float kSampleRate = 48000.0f;

    NewYorkCompressionOp<kFrames> nyComp{
        "NYParallel",
        NewYorkCompConfig{
            .thresholdDb = -24.0f,
            .ratio = 8.0f,
            .kneeDb = 6.0f,
            .makeupDb = 6.0f,
            .parallelMix = 0.30f,
            .scSource = SidechainSource::LowBandKey,
            .scThresholdDb = -16.0f,
            .scDuckDepth = 0.45f
        }
    };

    TopographicGraphOp<kFrames> topoGraph{"Topographic"};

    OperatorPipeline pipeline{nyComp, topoGraph};
    if (auto cfg = pipeline.configure(kSampleRate, 2); !cfg) {
        std::fprintf(stderr, "Pipeline configure failed: %u\n", static_cast<unsigned>(cfg.error()));
        return 1;
    }

    pipeline.at<1>().applyPreset(1);
    pipeline.at<1>().setFlight(0.5f);

    std::array<float, kFrames * 2> stereoBuffer{};
    std::span<float> span{stereoBuffer};

    if (auto res = pipeline.processInPlace(span, kFrames); !res) {
        std::fprintf(stderr, "Process failed: %u\n", static_cast<unsigned>(res.error()));
        return 1;
    }

    const auto& sig = pipeline.at<1>().significators();
    std::printf("sub=%.3f body=%.3f air=%.3f kick=%.3f\n",
                static_cast<double>(sig.subRms),
                static_cast<double>(sig.bodyRms),
                static_cast<double>(sig.airRms),
                static_cast<double>(sig.kickEnv));
    return 0;
}