


TODO

- Create test files for the C library (rta_sfw. and rta_sfw_abi.c)
- Create test files for the C++ library (rta_sfw_ops.cpp)



```cpp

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

```





Prototype of a RealTimeAudio (RTA) 

# Software Frequency-Band Warping (RTA-SFW)

Real-Time Topographic Soundstage, 
Cross-Modulation Patch Matrix, and C-Operator Architecture

Practical Examples includes a Finalizer and a Test Terrain Flight Simulation.



### Bands

- The Bedrock (20 Hz−90 Hz)
- The Foothills and Ridges (90 Hz−2.5 kHz)
- The Atmosphere (2.5 kHz−20 kHz)


### Perspective Transformation: Frog vs. Flight View, Portrait or Landscape


- Mid/Side Spatial Expansion
- Atmospheric Spectral Tilt: High-frequency air absorption and low-mid ground-reflection
roll-off are coupled to θ, softening harsh close-range transients into a wide panoramic relief
without using fatiguing harmonic exciters or feedback distortion loops.




```
cmake -B build -DCMAKE_C_STANDARD=23
cmake --build build -j
```

## SDL Finalizer



Live mic/line-in with matrix & visualization; press R to record, V for viz-only
```
./build/rta_sdl3_live --out out_live.wav
```

Feed a WAV file, run Techno Pumper preset at 0.65 flight, save finalized WAV
```
./build/rta_sdl3_live --in assets/input.wav --out finalized_techno.wav --preset 1 --flight 0.65
```

```
cmake --build build -j

# Studio 54 baseline with gentle flight tilt
./build/rta_sdl3_finalizer --in assets/input.aif --out out_studio54.wav --preset studio54 --flight 0.25

# Techno Pumper with heavier kick-to-body ducking and wider air
./build/rta_sdl3_finalizer --in assets/input.wav --out out_techno.wav --preset techno --flight 0.50 --kick-body -0.60 --air-width 1.40

```


