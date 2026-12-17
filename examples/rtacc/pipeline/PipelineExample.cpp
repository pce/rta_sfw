// ============================================================================
// PipelineExample: Chaining Operators with OperatorPipeline
// ============================================================================
//
// This example demonstrates the usage of OperatorPipeline to chain multiple
// operators together for complex audio processing chains.
//
// Key concepts:
//   - OperatorPipeline: Static polymorphic operator chain
//   - Operator composition: Combining operators for complex effects
//   - Zero-copy processing: Using scratch buffers for efficiency
//
// Requirements:
//   - C++23 compiler (std::expected, std::span, std::string_view)
//   - rtacc library (includes/rtacc/operators/)
//
// Usage:
//   ./build/examples/rtacc/pipeline/PipelineExample --in input.wav --out output.wav
//
// ============================================================================

#include <iostream>
#include <fstream>
#include <vector>
#include <array>
#include <cmath>
#include <cstring>

#include "rtacc/operators/RtaOperatorCore.hpp"
#include "rtacc/operators/BiquadOperator.hpp"
#include "rtacc/operators/MsWidthOperator.hpp"
#include "rtacc/operators/SweetSpotOperator.hpp"
#include "rtacc/operators/TopographicGraphOp.hpp"
#include "rtacc/operators/OperatorPipeline.hpp"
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
// Example: Pipeline Processing with Multiple Operators
// ============================================================================

int main(int argc, char** argv) {
    using namespace rtacc;

    // Parse command line arguments
    std::string input_path = "input.wav";
    std::string output_path = "output.wav";
    float sample_rate = 48000.0f;
    int channels = 2;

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
        }
    }

    std::cout << "=== rtacc Pipeline Example ===" << std::endl;
    std::cout << "Input:  " << input_path << std::endl;
    std::cout << "Output: " << output_path << std::endl;
    std::cout << "Sample Rate: " << sample_rate << " Hz" << std::endl;
    std::cout << "Channels: " << channels << std::endl;
    std::cout << std::endl;

    // Create operators for the pipeline
    // BiquadOperator: Second-order IIR filter (lowpass, highpass, bandpass, shelf, notch, allpass)
    //   - Lowpass: Passes frequencies below cutoff, attenuates above
    //   - Highpass: Passes frequencies above cutoff, attenuates below
    //   - Bandpass: Passes frequencies around cutoff, attenuates elsewhere
    //   - Lowshelf: Boosts/cuts low frequencies below cutoff
    //   - Highshelf: Boosts/cuts high frequencies above cutoff
    //   - Notch: Attenuates narrow band around cutoff (notch filter)
    //   - Allpass: Preserves magnitude, shifts phase
    BiquadOperator<2048> lowpass{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
    
    // Highpass filter (1000 Hz)
    BiquadOperator<2048> highpass{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};
    
    // Bandpass filter (1000 Hz)
    BiquadOperator<2048> bandpass{"Bandpass", {.kind = BiquadKind::Bandpass, .freqHz = 1000.0f}};
    
    // Lowshelf (1000 Hz, +6 dB)
    BiquadOperator<2048> lowshelf{"Lowshelf", {.kind = BiquadKind::Lowshelf, .freqHz = 1000.0f, .gainDb = 6.0f}};
    
    // Highshelf (10000 Hz, +6 dB)
    BiquadOperator<2048> highshelf{"Highshelf", {.kind = BiquadKind::Highshelf, .freqHz = 10000.0f, .gainDb = 6.0f}};
    
    // Notch filter (1000 Hz)
    BiquadOperator<2048> notch{"Notch", {.kind = BiquadKind::Notch, .freqHz = 1000.0f}};
    
    // Allpass filter (1000 Hz)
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

    // Create pipeline with operators
    // Pipeline: Lowpass -> Highpass -> Bandpass -> Lowshelf -> Highshelf -> Notch -> Allpass -> MS Width -> Sweet Spot -> Topographic
    OperatorPipeline<BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                     BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                     BiquadOperator<2048>, MsWidthOperator<2048>, SweetSpotOperator<2048>,
                     TopographicGraphOp<2048>> pipeline{
        lowpass, highpass, bandpass, lowshelf, highshelf, notch, allpass, ms_width, sweet_spot, topographic
    };

    // Create scratch buffer for zero-copy processing
    FixedStereoScratch<2048> scratch;

    // Configure pipeline
    std::cout << "Configuring pipeline with " << pipeline.operatorSize() << " operators..." << std::endl;

    if (!pipeline.configure(sample_rate, channels)) {
        std::cerr << "Error: Failed to configure pipeline" << std::endl;
        return 1;
    }

    // Print pipeline configuration
    std::cout << "Pipeline configuration:" << std::endl;
    for (size_t i = 0; i < pipeline.operatorSize(); ++i) {
        std::cout << "  [" << i << "] " << pipeline.at<i>().name() << std::endl;
    }
    std::cout << std::endl;

    // Create output buffer
    constexpr size_t kMaxFrames = 2048;
    std::vector<float> output_buffer(kMaxFrames * 2);

    // Process audio
    std::cout << "Processing audio through pipeline..." << std::endl;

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

    // Process in chunks
    while (frames_processed < estimated_frames) {
        size_t frames_to_read = std::min(kMaxFrames, estimated_frames - frames_processed);

        // Read frames from input
        input_file.read(reinterpret_cast<char*>(output_buffer.data()), frames_to_read * 2 * 4);
        size_t frames_read = frames_to_read;

        if (frames_read == 0) break;

        // Process through pipeline using scratch buffer (zero-copy)
        auto scratch_span = scratch.spanForFrames(frames_read);
        size_t scratch_frames = scratch_span.size() / 2;

        // Process through entire pipeline
        pipeline.processInPlace(scratch_span, scratch_frames);

        // Copy to output buffer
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
