// ============================================================================
// ScratchBufferExample: Zero-Copy Processing with FixedStereoScratch
// ============================================================================
//
// This example demonstrates the usage of FixedStereoScratch for zero-copy
// audio processing. The scratch buffer allows operators to process audio
// frames without intermediate copies, improving performance.
//
// Key concepts:
//   - FixedStereoScratch: Fixed-capacity scratch buffer for zero-copy processing
//   - Span management: Requesting and releasing buffer spans
//   - Operator chaining: Multiple operators sharing the same scratch buffer
//
// Requirements:
//   - C++23 compiler (std::expected, std::span, std::string_view)
//   - rtacc library (includes/rtacc/operators/)
//
// Usage:
//   ./build/examples/rtacc/scratch/ScratchBufferExample --in input.wav --out output.wav
//
// ============================================================================

#include <iostream>
#include <fstream>
#include <vector>
#include <array>
#include <cmath>
#include <cstring>

#include "rtacc/RtaOperatorCore.hpp"
#include "rtacc/operators/BiquadOperator.hpp"
#include "rtacc/operators/MsWidthOperator.hpp"
#include "rtacc/operators/SweetSpotOperator.hpp"
#include "rtacc/operators/TopographicGraphOp.hpp"
#include "rtacc/OperatorPipeline.hpp"
#include "rtacc/FixedStereoScratch.hpp"

// ============================================================================
// Helper: Simple WAV file I/O (minimal implementation)
// ============================================================================

struct WavHeader {
    uint32_t riff;      // "RIFF"
    uint32_t file_size;
    uint32_t wave;      // "WAVE"
    uint32_t fmt_size;  // 16
    uint32_t fmt_riff;  // "fmt "
    uint32_t fmt_channels;
    uint32_t fmt_sample_rate;
    uint32_t fmt_byte_rate;
    uint32_t fmt_block_size;
    uint32_t data_size; // 32
    uint32_t data_riff; // "data"
};

static bool read_wav_header(const char* path, WavHeader& header) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;

    file.read(reinterpret_cast<char*>(&header), sizeof(header));
    return file.good();
}

static bool write_wav_header(const char* path, const WavHeader& header) {
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;

    file.write(reinterpret_cast<const char*>(&header), sizeof(header));
    return file.good();
}

static bool write_wav_data(const char* path, const std::vector<float>& data,
                          uint32_t sample_rate, uint32_t channels, uint16_t bit_depth) {
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;

    // Write header
    WavHeader header{};
    header.riff = 0x46464952; // "RIFF"
    header.file_size = data.size() * 2 + 36;
    header.wave = 0x45415757; // "WAVE"
    header.fmt_size = 16;
    header.fmt_riff = 0x20206D74; // "fmt "
    header.fmt_channels = channels;
    header.fmt_sample_rate = sample_rate;
    header.fmt_byte_rate = sample_rate * channels * (bit_depth / 8);
    header.fmt_block_size = channels * (bit_depth / 8);
    header.data_size = data.size() * (bit_depth / 8);
    header.data_riff = 0x61746164; // "data"

    write_wav_header(path, header);

    // Write data
    if (bit_depth == 16) {
        std::vector<int16_t> int16_data(data.size());
        for (size_t i = 0; i < data.size(); ++i) {
            int16_data[i] = static_cast<int16_t>(std::lround(data[i] * 32767.0f));
        }
        file.write(reinterpret_cast<const char*>(int16_data.data()), int16_data.size() * 2);
    } else {
        file.write(reinterpret_cast<const char*>(data.data()), data.size() * 4);
    }

    return file.good();
}

// ============================================================================
// Example: Scratch Buffer Processing with Multiple Operators
// ============================================================================

int main(int argc, char** argv) {
    using namespace rtacc;

    // Parse command line arguments
    std::string input_path = "input.wav";
    std::string output_path = "output.wav";
    float sample_rate = 48000.0f;
    int channels = 2;
    size_t scratch_size = 2048; // Default scratch buffer size

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--in" && i + 1 < argc) {
            input_path = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "--rate" && i + 1 < argc) {
            sample_rate = std::stof(argv[++i]);
        } else if (arg == "--channels" && i + 1 < argc) {
            channels = std::stoi(argv[++i]);
        } else if (arg == "--scratch" && i + 1 < argc) {
            scratch_size = std::stoul(argv[++i]);
        }
    }

    std::cout << "=== rtacc Scratch Buffer Example ===" << std::endl;
    std::cout << "Input:  " << input_path << std::endl;
    std::cout << "Output: " << output_path << std::endl;
    std::cout << "Sample Rate: " << sample_rate << " Hz" << std::endl;
    std::cout << "Channels: " << channels << std::endl;
    std::cout << "Scratch Size: " << scratch_size << " frames" << std::endl;
    std::cout << std::endl;

    // Create operators
    // BiquadOperator: Second-order IIR filter (lowpass, highpass, bandpass, shelf, notch, allpass)
    //   - Lowpass: Passes frequencies below cutoff, attenuates above
    //   - Highpass: Passes frequencies above cutoff, attenuates below
    //   - Bandpass: Passes frequencies around cutoff, attenuates elsewhere
    //   - Lowshelf: Boosts/cuts low frequencies below cutoff
    //   - Highshelf: Boosts/cuts high frequencies above cutoff
    //   - Notch: Attenuates narrow band around cutoff (notch filter)
    //   - Allpass: Preserves magnitude, shifts phase
    BiquadOperator<2048> lowpass{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
    BiquadOperator<2048> highpass{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};
    BiquadOperator<2048> bandpass{"Bandpass", {.kind = BiquadKind::Bandpass, .freqHz = 1000.0f}};
    BiquadOperator<2048> lowshelf{"Lowshelf", {.kind = BiquadKind::Lowshelf, .freqHz = 1000.0f, .gainDb = 6.0f}};
    BiquadOperator<2048> highshelf{"Highshelf", {.kind = BiquadKind::Highshelf, .freqHz = 10000.0f, .gainDb = 6.0f}};
    BiquadOperator<2048> notch{"Notch", {.kind = BiquadKind::Notch, .freqHz = 1000.0f}};
    BiquadOperator<2048> allpass{"Allpass", {.kind = BiquadKind::Allpass, .freqHz = 1000.0f}};
    
    // MsWidthOperator: Mid/Side stereo width control
    //   - Converts to mid/side, applies width gain, converts back to L/R
    //   - Positive width: Widens stereo image
    //   - Negative width: Narrows stereo image (to mono)
    MsWidthOperator<2048> ms_width{"MS Width"};
    
    // SweetSpotOperator: Dynamic range compressor with ceiling
    //   - Compresses signal to stay below ceiling (prevents clipping)
    //   - Drive: Input gain before compression
    //   - Attack/Release: Time constants for compression curve
    SweetSpotOperator<2048> sweet_spot{.ceilingDb = -1.0f, .drive = 1.0f, .attackMs = 0.5f, .releaseMs = 80.0f};
    
    // TopographicGraphOp: Frequency band processor (sub, body, air)
    //   - Sub band: 20-90 Hz (bass foundation)
    //   - Body band: 90-2500 Hz (midrange content)
    //   - Air band: 2500+ Hz (high frequencies, air)
    //   - Applies different processing to each band
    TopographicGraphOp<2048> topographic{"Topographic Graph"};

    // Create scratch buffer with specified size
    FixedStereoScratch<scratch_size> scratch;

    // Configure operators
    std::cout << "Configuring operators..." << std::endl;

    if (!lowpass.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Lowpass operator" << std::endl;
        return 1;
    }
    std::cout << "  - Lowpass: " << lowpass.name() << " configured" << std::endl;

    if (!highpass.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Highpass operator" << std::endl;
        return 1;
    }
    std::cout << "  - Highpass: " << highpass.name() << " configured" << std::endl;

    if (!bandpass.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Bandpass operator" << std::endl;
        return 1;
    }
    std::cout << "  - Bandpass: " << bandpass.name() << " configured" << std::endl;

    if (!lowshelf.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Lowshelf operator" << std::endl;
        return 1;
    }
    std::cout << "  - Lowshelf: " << lowshelf.name() << " configured" << std::endl;

    if (!highshelf.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Highshelf operator" << std::endl;
        return 1;
    }
    std::cout << "  - Highshelf: " << highshelf.name() << " configured" << std::endl;

    if (!notch.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Notch operator" << std::endl;
        return 1;
    }
    std::cout << "  - Notch: " << notch.name() << " configured" << std::endl;

    if (!allpass.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Allpass operator" << std::endl;
        return 1;
    }
    std::cout << "  - Allpass: " << allpass.name() << " configured" << std::endl;

    if (!ms_width.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure MsWidth operator" << std::endl;
        return 1;
    }
    std::cout << "  - MsWidth: " << ms_width.name() << " configured" << std::endl;

    if (!sweet_spot.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure SweetSpot operator" << std::endl;
        return 1;
    }
    std::cout << "  - SweetSpot: " << sweet_spot.name() << " configured" << std::endl;

    if (!topographic.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure Topographic operator" << std::endl;
        return 1;
    }
    std::cout << "  - Topographic: " << topographic.name() << " configured" << std::endl;

    // Create output buffer
    constexpr size_t kMaxFrames = 2048;
    std::vector<float> output_buffer(kMaxFrames * 2);

    // Process audio
    std::cout << "Processing audio with scratch buffer..." << std::endl;

    size_t total_frames = 0;
    size_t frames_processed = 0;

    // Read input file and process
    std::ifstream input_file(input_path, std::ios::binary);
    if (!input_file) {
        std::cerr << "Error: Could not open input file: " << input_path << std::endl;
        return 1;
    }

    // Get file size
    input_file.seekg(0, std::ios::end);
    size_t file_size = input_file.tellg();
    input_file.seekg(0, std::ios::beg);

    // Estimate number of frames (assuming 44100 Hz stereo, 16-bit WAV)
    size_t estimated_frames = (file_size - 44) / (2 * 2); // 44 byte header, 2 bytes per sample

    // Process in chunks using scratch buffer
    while (frames_processed < estimated_frames) {
        size_t frames_to_read = std::min(kMaxFrames, estimated_frames - frames_processed);

        // Read frames from input
        input_file.read(reinterpret_cast<char*>(output_buffer.data()), frames_to_read * 2 * 4);
        size_t frames_read = frames_to_read;

        if (frames_read == 0) break;

        // Get scratch buffer span
        auto scratch_span = scratch.spanForFrames(frames_read);
        size_t scratch_frames = scratch_span.size() / 2;

        if (scratch_frames == 0) {
            std::cerr << "Error: Scratch buffer too small for requested frames" << std::endl;
            return 1;
        }

        // Process each operator using the same scratch buffer (zero-copy)
        // This is the key benefit: no intermediate copies between operators
        lowpass.processInPlace(scratch_span, scratch_frames);
        highpass.processInPlace(scratch_span, scratch_frames);
        bandpass.processInPlace(scratch_span, scratch_frames);
        lowshelf.processInPlace(scratch_span, scratch_frames);
        highshelf.processInPlace(scratch_span, scratch_frames);
        notch.processInPlace(scratch_span, scratch_frames);
        allpass.processInPlace(scratch_span, scratch_frames);
        ms_width.processInPlace(scratch_span, scratch_frames);
        sweet_spot.processInPlace(scratch_span, scratch_frames);
        topographic.processInPlace(scratch_span, scratch_frames);

        // Copy processed data to output buffer
        std::memcpy(output_buffer.data(), scratch_span.data(), scratch_frames * 2 * 4);

        frames_processed += frames_read;
        total_frames += frames_read;

        if (total_frames % 1024 == 0) {
            std::cout << "  Processed " << total_frames << " frames..." << std::endl;
        }
    }

    // Write output file
    std::cout << "Writing output file..." << std::endl;

    if (!write_wav_header(output_path.c_str(), WavHeader{})) {
        std::cerr << "Error: Failed to write WAV header" << std::endl;
        return 1;
    }

    if (!write_wav_data(output_path.c_str(), output_buffer, sample_rate, channels, 16)) {
        std::cerr << "Error: Failed to write WAV data" << std::endl;
        return 1;
    }

    std::cout << "  Output written: " << output_path << std::endl;
    std::cout << "  Total frames: " << total_frames << std::endl;
    std::cout << "  Processing complete!" << std::endl;

    return 0;
}
