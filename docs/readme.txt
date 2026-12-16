# RTA-SFW C++23 Operators Library

A modern, zero-copy, SDL3-agnostic DSP operator library for real-time audio processing.

## Overview

This library provides a collection of stereo audio operators implemented in C++23 with:

- **Zero-copy processing**: All operators accept `std::span<float>` and process in-place
- **Fixed-capacity scratch buffers**: No heap allocations during audio processing
- **Static polymorphism**: C++23 concepts and templates replace virtual inheritance
- **SDL3-agnostic**: Operators know nothing about SDL, ImGui, or any audio backend
- **Error handling**: `std::expected` for robust error propagation
- **Thread-safe**: Atomic significators for concurrent access

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                    Operator Core (RtaOperatorCore.hpp)      │
│  • OpError enum & std::expected alias                       │
│  • StereoOperator concept (C++23 requires clause)           │
│  • BiquadOperator, MsWidthOperator, etc.                    │
│  • FixedStereoScratch<MaxFrames> template                  │
└─────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────┐
│                   Individual Operators                      │
│  ┌─────────────────────────────────────────────────────┐   │
│  │  BiquadOperator<MaxFrames>                          │   │
│  │    • 2nd-order IIR filter (LPF, HPF, Bandpass, etc.)│   │
│  │    • Zero-copy std::span<float> processing          │   │
│  │    • Fixed scratch buffer (MaxFrames * 2 floats)    │   │
│  └─────────────────────────────────────────────────────┘   │
│  ┌─────────────────────────────────────────────────────┐   │
│  │  MsWidthOperator<MaxFrames>                        │   │
│  │    • Mid/Side stereo width control                  │   │
│  │    • Smoothed width parameter                      │   │
│  └─────────────────────────────────────────────────────┘   │
│  ┌─────────────────────────────────────────────────────┐   │
│  │  SweetSpotOperator<MaxFrames>                     │   │
│  │    • Envelope limiter + soft clipper               │   │
│  │    • Peak detection with exponential envelope     │   │
│  └─────────────────────────────────────────────────────┘   │
│  ┌─────────────────────────────────────────────────────┐   │
│  │  TopographicGraphOp<MaxFrames>                   │   │
│  │    • 3-band crossover (Sub/Body/Air)              │   │
│  │    • Cross-modulation matrix                     │   │
│  │    • Mid/Side width on Air band                  │   │
│  │    • Sweet spot protector                        │   │
│  └─────────────────────────────────────────────────────┘   │
└─────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────┐
│                  OperatorPipeline<Ops...>                  │
│  • Compile-time variadic composition                      │
│  • std::tuple + fold expressions (no virtual calls)        │
│  • Zero-overhead at runtime                              │
└─────────────────────────────────────────────────────────────┘
```

## Key Concepts

### StereoOperator Concept

```cpp
template <typename T = void>
concept StereoOperator = requires(StereoOperator op, const StereoOperator& cop,
                                  std::span<float> ioStereo,
                                  size_t frames,
                                  float sampleRate,
                                  int channels) {
    { op.name() } -> std::convertible_to<std::string_view>;
    { op.sampleRate() } -> std::convertible_to<float>;
    { op.channels() } -> std::convertible_to<int>;
    { op.configure(sampleRate, channels) } -> std::same_as<OpResult<void>>;
    { op.processInPlace(ioStereo, frames) } -> std::same_as<OpResult<void>>;
    { op.reset() } -> std::noexcept;
};
```

All operators must implement this interface. The `processInPlace` method:
- Accepts a `std::span<float>` pointing to interleaved L/R samples
- Processes `frames` stereo frames in-place (modifies the input buffer)
- Returns `std::expected<void, OpError>` for error handling

### FixedStereoScratch Template

```cpp
template <size_t MaxFrames = 2048>
class FixedStereoScratch {
    alignas(32) std::array<float, MaxFrames * 2> data_{};
    
    [[nodiscard]] std::span<float> spanForFrames(size_t frames) noexcept {
        if (frames > MaxFrames) return {};
        return std::span<float>{data_.data(), frames * 2};
    }
};
```

Provides a reusable, aligned scratch buffer for zero-copy processing.

### OpResult Type Alias

```cpp
template <typename T = void>
using OpResult = std::expected<T, OpError>;
```

Standard error-handling wrapper for operator methods.

## Operators

### BiquadOperator<MaxFrames>

Second-order IIR biquad filter with support for:
- **Lowpass** (0-20 kHz)
- **Highpass** (20 Hz-20 kHz)
- **Bandpass** (narrow band)
- **Lowshelf** (bass boost/cut)
- **Highshelf** (treble boost/cut)
- **Notch** (narrow band cut)
- **Allpass** (phase shift)

**Usage:**
```cpp
BiquadOperator<2048> lpf{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
if (auto cfg = lpf.configure(48000.0f, 2); !cfg) {
    // Handle error
}
// Process audio
if (auto res = lpf.processInPlace(audio, frames); !res) {
    // Handle error
}
```

### MsWidthOperator<MaxFrames>

Mid/Side stereo width controller:
- **Target width**: 0.0 (mono) to 2.0 (2x wider than stereo)
- **Smooth time**: Exponential smoothing of width transitions
- **Zero-copy**: Processes L/R to M/S and back with width modulation

**Usage:**
```cpp
MsWidthOperator<2048> widthOperator;
widthOperator.configure(48000.0f, 2);
widthOperator.setTargetWidth(1.5f); // 50% wider than stereo
```

### SweetSpotOperator<MaxFrames>

Envelope limiter + soft clipper for peak protection:
- **Ceiling**: -1.0 dBFS to +inf dB (default: -1.0 dBFS)
- **Drive**: Soft clip amount (1.0 = gentle tanh-based clipping)
- **Attack/Release**: Exponential envelope smoothing

**Usage:**
```cpp
SweetSpotOperator<2048> protector{.ceilingDb = -1.0f, .drive = 1.0f,
                                  .attackMs = 0.5f, .releaseMs = 80.0f};
```

### TopographicGraphOp<MaxFrames>

3-band topographic soundstage processor with cross-modulation:

**Frequency Bands:**
- **Sub** (20-90 Hz): Foundation, kick drum
- **Body** (90-2500 Hz): Main content, vocals, instruments
- **Air** (2500-20000 Hz): Air, reverb, high frequencies

**Features:**
- **3-band crossover**: Biquad filters isolate frequency bands
- **Cross-modulation matrix**: Band energies modulate each other
  - Kick energy ducks sub and body
  - Sub energy ducks body
  - Body energy modulates air width
- **Flight perspective**: Frog (0.0) to Flight (1.0) view
- **Mid/Side width on Air band**: Stereo image control
- **Sweet spot protector**: Prevents clipping

**Usage:**
```cpp
TopographicGraphOp<2048> graph{"Main Mix"};
graph.configure(48000.0f, 2);

// Apply preset
graph.applyPreset(1); // Techno Pumper

// Set parameters
graph.setFlight(0.5f);      // 50% flight perspective
graph.setAirWidth(1.25f);    // 25% wider than stereo
```

## Operator Pipeline

Compile-time composition of operators using `std::tuple` and fold expressions:

```cpp
using Pipeline = ops::OperatorPipeline<
    ops::BiquadOperator<2048>{.kind = BiquadKind::Lowpass, .freqHz = 100.0f},
    ops::BiquadOperator<2048>{.kind = BiquadKind::Highpass, .freqHz = 2500.0f},
    ops::MsWidthOperator<2048>{.targetWidth = 1.25f},
    ops::SweetSpotOperator<2048>{.ceilingDb = -1.0f, .drive = 1.0f}
>;

// Configure all operators
if (auto cfg = pipeline.configure(48000.0f, 2); !cfg) {
    // Handle error
}

// Process audio through all operators
if (auto res = pipeline.processInPlace(audio, frames); !res) {
    // Handle error
}

// Access individual operators
pipeline.at<0>().reset(); // Reset first operator
```

## Zero-Copy Processing

All operators use zero-copy `std::span<float>` processing:

```cpp
// Input: std::span<float> pointing to interleaved L/R samples
// Output: Same buffer modified in-place
std::span<float> audio{...}; // e.g., 4096 * 2 = 8192 floats (2048 stereo frames)
size_t frames = audio.size() / 2;

if (auto res = operator.processInPlace(audio, frames); !res) {
    // Handle error
}
// 'audio' now contains processed samples
```

**Memory layout:**
- Index `2*i` = Left channel, frame `i`
- Index `2*i+1` = Right channel, frame `i`

## Scratch Buffer Management

Each operator has a fixed-capacity scratch buffer:

```cpp
template <size_t MaxFrames = 2048>
class MyOperator {
    FixedStereoScratch<MaxFrames> scratch_{};
    
    [[nodiscard]] OpResult<void> processInPlace(std::span<float> ioStereo, size_t frames) {
        if (frames > MaxFrames || ioStereo.size() < frames * 2) {
            return std::unexpected(OpError::BufferTooSmall);
        }
        
        auto scratch = scratch_.spanForFrames(frames);
        // Copy input to scratch
        std::copy_n(ioStereo.data(), frames * 2, scratch.data());
        
        // Process...
        
        // Copy scratch to output
        std::copy_n(scratch.data(), frames * 2, ioStereo.data());
    }
};
```

**Alignment:** `alignas(32)` ensures SIMD-friendly memory layout.

## Thread Safety

Significators (band energies, kick envelope, etc.) are `std::atomic<float>`:

```cpp
struct Significators {
    std::atomic<float> subRms{0.0f};
    std::atomic<float> bodyRms{0.0f};
    std::atomic<float> airRms{0.0f};
    std::atomic<float> kickEnv{0.0f};
};

// Main thread can read while audio thread processes
float sub = significators.subRms.load(std::memory_order_relaxed);
```

## Build Instructions

```bash
# Build C++23 operators library
cmake -B build -DCMAKE_CXX_STANDARD=23
cmake --build build --target rta_sfw_ops

# Link in your application
target_link_libraries(my_app PRIVATE rta_sfw_ops)
```

## Example: Complete Pipeline

```cpp
#include "operators/OperatorPipeline.hpp"
#include "operators/TopographicGraphOp.hpp"

int main() {
    // Create pipeline with multiple operators
    using Pipeline = ops::OperatorPipeline<
        ops::BiquadOperator<2048>{.kind = BiquadKind::Lowpass, .freqHz = 100.0f},
        ops::TopographicGraphOp<2048>{}
    >;
    
    // Configure at 48kHz, stereo
    if (auto cfg = Pipeline.configure(48000.0f, 2); !cfg) {
        std::cerr << "Configuration failed: " << cfg.error() << "\n";
        return 1;
    }
    
    // Process audio
    std::vector<float> audio(48000 * 2 * 10); // 10 seconds at 48kHz
    size_t frames = audio.size() / 2;
    
    if (auto res = Pipeline.processInPlace(audio, frames); !res) {
        std::cerr << "Processing failed: " << res.error() << "\n";
        return 1;
    }
    
    // Access significators
    const auto& sig = Pipeline.at<1>().significators();
    std::cout << "Sub: " << sig.subRms << ", Body: " << sig.bodyRms << "\n";
    
    return 0;
}
```

## Performance Characteristics

| Operator          | Complexity      | Scratch (frames) | Notes                          |
|-------------------|-----------------|------------------|--------------------------------|
| BiquadOperator    | O(frames)       | MaxFrames       | 2 biquad states per channel     |
| MsWidthOperator   | O(frames)       | 2 * MaxFrames   | Mid/Side conversion             |
| SweetSpotOperator | O(frames)       | MaxFrames       | Peak detection per channel     |
| TopographicGraphOp| O(5 * frames)   | 3 * MaxFrames   | 3 bands + scratch buffers       |

**Typical memory usage at 48kHz, 2048 frames:**
- BiquadOperator: ~32 KB (2048 * 2 * 4 bytes)
- TopographicGraphOp: ~96 KB (3 * 2048 * 2 * 4 bytes)

## Migration from C

The C API (`rta_sfw.h`) is being migrated to this C++23 architecture:

| C API                    | C++23 Equivalent                    |
|--------------------------|-------------------------------------|
| `rta_biquad_process_stereo` | `BiquadOperator::processInPlace`   |
| `rta_ms_width_process_stereo` | `MsWidthOperator::processInPlace` |
| `rta_graph_process_block` | `TopographicGraphOp::processInPlace` |

**Key differences:**
- C: `float io_lr[frames]` (separate L/R arrays)
- C++23: `std::span<float> ioStereo` (interleaved L/R)
- C: `void process()` (no error handling)
- C++23: `std::expected<void, OpError> processInPlace()`

## Future Enhancements

- [ ] More biquad filter types (peaking EQ, parametric EQ)
- [ ] Multiband compressor operator
- [ ] Stereo enhancer operator (HRTF-based)
- [ ] Pitch shift operator (phase vocoder)
- [ ] Granular synthesis operator
- [ ] Operator chaining helpers (operator overloading)

## License

Part of RTA-SFW (RealTimeAudio Software Frequency Warping)

See [../README.md](../README.md) for project license.
