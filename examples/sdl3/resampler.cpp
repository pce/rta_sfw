#include <array>
#include <span>

#include "io/WavStreamIo.hpp"
#include "operators/StereoResamplerOp.hpp"
#include "operators/TopographicGraphOp.hpp"

void resampleAndFinalize(rta::sfw::io::WavStereoReader& reader,
                          rta::sfw::io::WavStereoWriter& writer,
                          float targetSampleRate) {
    using namespace rta::sfw::ops;

    constexpr size_t kInFrames = 1024;
    constexpr size_t kMaxOutFrames = 4096;

    StereoResamplerOp<kInFrames, kMaxOutFrames> resampler{
        "WavResampler",
        ResamplerConfig{.srcSampleRate = static_cast<float>(reader.sampleRate()),
                        .dstSampleRate = targetSampleRate}
    };
    (void)resampler.configure(targetSampleRate, 2);

    TopographicGraphOp<kMaxOutFrames> topo{"Topo"};
    (void)topo.configure(targetSampleRate, 2);

    std::array<float, kInFrames * 2> inBuf{};
    std::array<float, kMaxOutFrames * 2> outBuf{};

    for (;;) {
        auto readRes = reader.readStereoFrames(inBuf, kInFrames);
        if (!readRes || *readRes == 0) break;

        auto rsRes = resampler.resample(inBuf, *readRes, outBuf, kMaxOutFrames);
        if (!rsRes) break;

        const size_t outFrames = *rsRes;
        std::span<float> outSpan{outBuf.data(), outFrames * 2};
        (void)topo.processInPlace(outSpan, outFrames);
        (void)writer.writeStereoFrames(outSpan, outFrames);
    }
}