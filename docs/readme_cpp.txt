# C++23 Stem Separation with SDL3

This example demonstrates a complete real-time stem separation pipeline using C++23 features, SDL3 audio streams, and the RTA-SFW architecture.


cmake -B build -DCMAKE_C_STANDARD=23
cmake --build build --target rta_ab_batch -j

./build/rta_ab_batch \
  --in assets/meldmonpoloy600_101bpm.aif \
  --out build/test_ab.wav \
  --rate 44100 \
  --rate-b 32000 \
  --bit-depth 16 \
  --bit-depth-b 12 \
  --ambience-mids 0.10 \
  --ambience-mids-b 0.65


## Architecture Overview

```
┌─────────────────────────────────────────────────────────────────┐
│                    Input Stereo WAV File                        │
│                    (Interleaved L/R floats)                     │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│              UmxhqStftWienerProcessor (std::jthread)            │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │  STFT → Mask Estimation → Wiener Filter → iSTFT         │   │
│  └─────────────────────────────────────────────────────────┘   │
│  Output: 4 separated stems (Vocals, Drums, Bass, Other)        │
│  (Each stem: interleaved stereo float buffer)                  │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼ (move semantics, lock-free)
┌─────────────────────────────────────────────────────────────────┐
│                    StemMixerBus                                 │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │  4 StemChannels:                                        │   │
│  │    • Vocals: gain, pan, mute, solo, samples             │   │
│  │    • Drums:  gain, pan, mute, solo, samples             │   │
│  │    • Bass:   gain, pan, mute, solo, samples             │   │
│  │    • Other:  gain, pan, mute, solo, samples             │   │
│  └─────────────────────────────────────────────────────────┘   │
│  Lock-free stereo mixing via snapshot swapping                 │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│                    Bus Finalizer                                │
│  (e.g., RtaTopographicGraph, SimpleTopographicFinalizer)        │
│  Applies spectral tilt, mid/side processing, ducking, etc.     │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│              SDL3 Audio Stream Callback                         │
│  1. Mix stems into stereo bus (lock-free)                      │
│  2. Apply finalizer in-place                                   │
│  3. Push to SDL3 stream via SDL_PutAudioStreamData             │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│                    Output (Speakers / File)                    │
└─────────────────────────────────────────────────────────────────┘
```

## Key Components

### 1. `stem_mixer_bus.hpp`

A **lock-free stereo stem mixer** that routes 4 separated stems into a mixed stereo output.

**Features:**
- **4 StemChannels**: Vocals, Drums, Bass, Other
- **Per-channel controls**: gain, pan (-1.0 to +1.0), mute, solo
- **Lock-free design**: Uses snapshot swapping via `std::atomic<size_t>`
- **Constant-power panning**: Uses `cos(θ)` and `sin(θ)` for stereo image
- **Mute/Solo logic**: Solo takes precedence; muted channels are silent
- **Loop support**: Seamless looping when input ends
- **Master gain**: Global output level control

**Thread Safety:**
- Main/UI thread: Updates channel parameters, installs new stems
- Audio thread: Reads snapshots, mixes, writes to SDL3 stream
- No locks in audio callback - uses atomic snapshot index

### 2. `stem_separation_controller.hpp`

A **controller** that orchestrates the entire stem separation pipeline.

**Features:**
- **Off-thread STFT/Wiener/iSTFT**: Runs on `std::jthread` with `std::stop_token`
- **Lock-free stem routing**: Moves completed stems into `StemMixerBus`
- **SDL3 audio stream**: Zero-copy callback that mixes and outputs
- **Pluggable finalizer**: Template parameter for bus finalizer
- **Auto-play on complete**: Optional automatic playback when separation finishes

**Thread Model:**
- **Worker thread** (`std::jthread`): Processes audio through STFT → Wiener → iSTFT
- **Main/UI thread**: Polls for completed stems, updates mixer parameters
- **Audio thread** (SDL3): Lock-free mixing and output

**Usage:**
```cpp
StemSeparationController controller{cfg, estimator};
controller.initializeAudio(sampleRate);

// Start separation in background
controller.startSeparation(std::move(stereoMix), sampleRate);

// In main loop: poll and route completed stems
while (running) {
    controller.pollAndRouteStems();
    // Update mixer parameters from UI
    controller.mixer().setChannelGain(...);
    controller.mixer().setChannelPan(...);
    // Render audio
}

controller.shutdown();
```

### 3. `stem_separation_example.cpp`

A **complete example** that demonstrates the full pipeline with SDL3.

**Features:**
- **WAV file I/O**: Reads stereo WAV files, writes finalized output
- **Real-time visualization**: Shows stem levels and parameters
- **Interactive controls**:
  - `R`: Toggle visualization
  - `1/2`: Switch presets (Studio54/Techno)
  - `M`: Toggle monitor (playback)
  - `UP/DOWN`: Adjust flight perspective (frog ↔ flight)
  - `Q/A`: Adjust sub→body ducking
  - `W/S`: Adjust kick→body ducking
  - `E/D`: Adjust air width
- **Multiple finalizers**:
  - `SimpleTopographicFinalizer`: Basic spectral tilt
  - `RtaTopographicGraph`: Full 3-band graph with mid/side processing

**Build:**
```bash
cmake -B build -DCMAKE_CXX_STANDARD=23
cmake --build build --target rta_sdl3_stem_separation
```

**Run:**
```bash
./build/rta_sdl3_stem_separation --in input.wav --out output.wav --rate 44100
```

## Integration with RTA-SFW

The C++23 stem separation code integrates with the existing C-based RTA-SFW library:

```cpp
// C++23 stem separation
RtaTopographicGraph finalizer;
finalizer.configure(sampleRate, 2);
finalizer.setFlight(0.5f);
finalizer.setAirWidth(0.5f);

controller.finalizer() = std::move(finalizer);
```

The finalizer can be:
- **SimpleTopographicFinalizer**: Minimal implementation for demonstration
- **RtaTopographicGraph**: Full implementation from `rta_sfw.h` (when ported to C++)

## Performance Considerations

### Memory
- **STFT buffers**: `nFft` complex bins per channel
- **Stem buffers**: `totalFrames * 2` floats per stem (interleaved stereo)
- **Callback scratch**: `ChunkFrames * 2` floats (typically 1024)

### CPU
- **STFT**: O(N log N) per frame (Cooley-Tukey FFT)
- **Mask estimation**: O(numFrames * numBins) per channel
- **Wiener filter**: O(numFrames * numBins) per stem
- **iSTFT**: O(N log N) per stem
- **Mixing**: O(numStems * frames)
- **Finalizer**: Depends on implementation (biquads are O(frames))

### Optimization Tips
1. **Use `std::jthread` with `std::stop_token`** for clean cancellation
2. **Move semantics** for stem buffers (avoid copies)
3. **Lock-free snapshot swapping** for thread safety
4. **Precompute FFT** if processing continuous audio
5. **Batch processing** in audio callback (e.g., 1024 frames at a time)

## Stem Separation Quality

The `SpectralBandMaskEstimator` uses frequency-based heuristics:

| Stem   | Frequency Range      | Characteristics                    |
|--------|---------------------|-----------------------------------|
| Vocals  | 1.4 kHz centered     | Human voice range, harmonic-rich   |
| Drums   | 120 Hz peak + 4 kHz  | Percussive, transient-heavy        |
| Bass    | < 250 Hz             | Low-frequency foundation           |
| Other   | Broad (45% energy)   | Remaining content (guitar, etc.)   |

**Limitations:**
- Works best on **mixed music** (not speech-only)
- **4 stems** is a simplification (real music has more sources)
- **STFT artifacts** may cause smearing
- **Real-time** mode trades off quality for latency

## Future Enhancements

1. **Better mask estimators**:
   - Deep learning models (Open-Unmix, Demucs)
   - Harmonic/percussive source separation
   - Speaker diarization

2. **More stems**:
   - Guitar, piano, strings, etc.
   - Left/right drum split
   - Lead vocals vs backing vocals

3. **Advanced finalizers**:
   - Full mid/side processing
   - Dynamic EQ based on stem content
   - Spatial repositioning

4. **Real-time streaming**:
   - Microphone input
   - Network streaming
   - Lower latency modes

## License

Part of RTA-SFW (RealTimeAudio Software Frequency Warping)

See [README.md](../../README.md) for project license.
