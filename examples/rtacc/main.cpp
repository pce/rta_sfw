#include <array>
#include <cstdio>
#include <span>

#include "io/WavStreamIo.hpp"
#include "operators/NewYorkCompressionOp.hpp"
#include "operators/OperatorPipeline.hpp"
#include "operators/TopographicGraphOp.hpp"

int main() {
    using namespace rta::sfw::io;
    using namespace rta::sfw::ops;

    constexpr size_t kBlockFrames = 1024;

    WavStereoReader reader;
    if (auto r = reader.open("input.wav"); !r) {
        std::fprintf(stderr, "Failed to open input.wav (err=%u)\n", static_cast<unsigned>(r.error()));
        return 1;
    }

    const uint32_t sr = reader.sampleRate();
    WavStereoWriter writer;
    if (auto w = writer.open("output.wav", sr); !w) {
        std::fprintf(stderr, "Failed to open output.wav (err=%u)\n", static_cast<unsigned>(w.error()));
        return 1;
    }

    NewYorkCompressionOp<kBlockFrames> ny{"NYComp"};
    TopographicGraphOp<kBlockFrames> topo{"Topo"};
    OperatorPipeline pipeline{ny, topo};
    if (auto cfg = pipeline.configure(static_cast<float>(sr), 2); !cfg) {
        std::fprintf(stderr, "Failed to configure pipeline (err=%u)\n", static_cast<unsigned>(cfg.error()));
        return 1;
    }

    std::array<float, kBlockFrames * 2> buf{};
    for (;;) {
        auto readRes = reader.readStereoFrames(buf, kBlockFrames);
        if (!readRes) {
            std::fprintf(stderr, "Read error (err=%u)\n", static_cast<unsigned>(readRes.error()));
            return 1;
        }
        const size_t frames = *readRes;
        if (frames == 0) break;

        std::span<float> span{buf.data(), frames * 2};
        if (auto proc = pipeline.processInPlace(span, frames); !proc) {
            std::fprintf(stderr, "DSP error (err=%u)\n", static_cast<unsigned>(proc.error()));
            return 1;
        }
        if (auto wr = writer.writeStereoFrames(span, frames); !wr) {
            std::fprintf(stderr, "Write error (err=%u)\n", static_cast<unsigned>(wr.error()));
            return 1;
        }
    }

    if (auto fin = writer.close(); !fin) {
        std::fprintf(stderr, "Finalize error (err=%u)\n", static_cast<unsigned>(fin.error()));
        return 1;
    }
    return 0;
}
