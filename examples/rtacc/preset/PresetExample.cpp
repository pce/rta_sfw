// ============================================================================
// PresetExample: Using Operator Presets for Quick Processing
// ============================================================================
//
// This example demonstrates the usage of operator presets for quick audio
// processing without manually configuring each operator parameter.
//
// Key concepts:
//   - Operator presets: Pre-configured operator settings
//   - Quick processing: Apply common effects with minimal configuration
//   - Preset switching: Change processing style on the fly
//
// Requirements:
//   - C++23 compiler (std::expected, std::span, std::string_view)
//   - rtacc library (includes/rtacc/operators/)
//
// Usage:
//   ./build/examples/rtacc/preset/PresetExample --in input.wav --out output.wav --preset <preset_name>
//
// Presets:
//   - "none": No processing
//   - "lowpass": Lowpass filter
//   - "highpass": Highpass filter
//   - "bandpass": Bandpass filter
//   - "lowshelf": Lowshelf filter
//   - "highshelf": Highshelf filter
//   - "notch": Notch filter
//   - "allpass": Allpass filter
//   - "ms_width": MS width (stereo widener)
//   - "sweet_spot": Sweet spot (limiter)
//   - "topographic": Topographic graph (frequency band processor)
//
// ============================================================================

#include <iostream>
#include <fstream>
#include <vector>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>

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
// Preset: Pre-configured operator settings
// ============================================================================

// Lowpass filter preset
static BiquadOperator<2048> make_lowpass_preset(float sampleRate) {
    return BiquadOperator<2048>{"Lowpass", {.kind = BiquadKind::Lowpass, .freqHz = 1000.0f}};
}

// Highpass filter preset
static BiquadOperator<2048> make_highpass_preset(float sampleRate) {
    return BiquadOperator<2048>{"Highpass", {.kind = BiquadKind::Highpass, .freqHz = 1000.0f}};
}

// Bandpass filter preset
static BiquadOperator<2048> make_bandpass_preset(float sampleRate) {
    return BiquadOperator<2048>{"Bandpass", {.kind = BiquadKind::Bandpass, .freqHz = 1000.0f}};
}

// Lowshelf filter preset
static BiquadOperator<2048> make_lowshelf_preset(float sampleRate) {
    return BiquadOperator<2048>{"Lowshelf", {.kind = BiquadKind::Lowshelf, .freqHz = 1000.0f, .gainDb = 6.0f}};
}

// Highshelf filter preset
static BiquadOperator<2048> make_highshelf_preset(float sampleRate) {
    return BiquadOperator<2048>{"Highshelf", {.kind = BiquadKind::Highshelf, .freqHz = 10000.0f, .gainDb = 6.0f}};
}

// Notch filter preset
static BiquadOperator<2048> make_notch_preset(float sampleRate) {
    return BiquadOperator<2048>{"Notch", {.kind = BiquadKind::Notch, .freqHz = 1000.0f}};
}

// Allpass filter preset
static BiquadOperator<2048> make_allpass_preset(float sampleRate) {
    return BiquadOperator<2048>{"Allpass", {.kind = BiquadKind::Allpass, .freqHz = 1000.0f}};
}

// MS Width preset
static MsWidthOperator<2048> make_ms_width_preset() {
    return MsWidthOperator<2048>{"MS Width"};
}

// Sweet Spot preset
static SweetSpotOperator<2048> make_sweet_spot_preset() {
    return SweetSpotOperator<2048>{.ceilingDb = -1.0f, .drive = 1.0f, .attackMs = 0.5f, .releaseMs = 80.0f};
}

// Topographic Graph preset
static TopographicGraphOp<2048> make_topographic_preset() {
    return TopographicGraphOp<2048>{"Topographic Graph"};
}

// ============================================================================
// Example: Preset-based Processing
// ============================================================================

int main(int argc, char** argv) {
    using namespace rtacc;

    // Parse command line arguments
    std::string input_path = "input.wav";
    std::string output_path = "output.wav";
    float sample_rate = 48000.0f;
    int channels = 2;
    std::string_view preset_name = "none";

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
        } else if (arg == "--preset" && i + 1 < argc) {
            preset_name = argv[++i];
        }
    }

    std::cout << "=== rtacc Preset Example ===" << std::endl;
    std::cout << "Input:  " << input_path << std::endl;
    std::cout << "Output: " << output_path << std::endl;
    std::cout << "Sample Rate: " << sample_rate << " Hz" << std::endl;
    std::cout << "Channels: " << channels << std::endl;
    std::cout << "Preset: " << preset_name << std::endl;
    std::cout << std::endl;

    // Create operator based on preset
    BiquadOperator<2048> lowpass = make_lowpass_preset(sample_rate);
    BiquadOperator<2048> highpass = make_highpass_preset(sample_rate);
    BiquadOperator<2048> bandpass = make_bandpass_preset(sample_rate);
    BiquadOperator<2048> lowshelf = make_lowshelf_preset(sample_rate);
    BiquadOperator<2048> highshelf = make_highshelf_preset(sample_rate);
    BiquadOperator<2048> notch = make_notch_preset(sample_rate);
    BiquadOperator<2048> allpass = make_allpass_preset(sample_rate);
    MsWidthOperator<2048> ms_width = make_ms_width_preset();
    SweetSpotOperator<2048> sweet_spot = make_sweet_spot_preset();
    TopographicGraphOp<2048> topographic = make_topographic_preset();

    // Create pipeline with selected preset
    OperatorPipeline<BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                     BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                     BiquadOperator<2048>, MsWidthOperator<2048>, SweetSpotOperator<2048>,
                     TopographicGraphOp<2048>> pipeline{};

    // Select operators based on preset
    if (preset_name == "none") {
        // No processing - empty pipeline
        pipeline = OperatorPipeline<BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                                   BiquadOperator<2048>, BiquadOperator<2048>, BiquadOperator<2048>,
                                   BiquadOperator<2048>, MsWidthOperator<2048>, SweetSpotOperator<2048>,
                                   TopographicGraphOp<2048>>{lowpass, highpass, bandpass, lowshelf, highshelf, notch, allpass, ms_width, sweet_spot, topographic};
    } else if (preset_name == "lowpass") {
        // Lowpass filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{lowpass};
    } else if (preset_name == "highpass") {
        // Highpass filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{highpass};
    } else if (preset_name == "bandpass") {
        // Bandpass filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{bandpass};
    } else if (preset_name == "lowshelf") {
        // Lowshelf filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{lowshelf};
    } else if (preset_name == "highshelf") {
        // Highshelf filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{highshelf};
    } else if (preset_name == "notch") {
        // Notch filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{notch};
    } else if (preset_name == "allpass") {
        // Allpass filter only
        pipeline = OperatorPipeline<BiquadOperator<2048>>{allpass};
    } else if (preset_name == "ms_width") {
        // MS width only
        pipeline = OperatorPipeline<MsWidthOperator<2048>>{ms_width};
    } else if (preset_name == "sweet_spot") {
        // Sweet spot limiter only
        pipeline = OperatorPipeline<SweetSpotOperator<2048>>{sweet_spot};
    } else if (preset_name == "topographic") {
        // Topographic graph only
        pipeline = OperatorPipeline<TopographicGraphOp<2048>>{topographic};
    } else {
        std::cerr << "Error: Unknown preset '" << preset_name << "' (use: none, lowpass, highpass, bandpass, lowshelf, highshelf, notch, allpass, ms_width, sweet_spot, topographic)" << std::endl;
        return 1;
    }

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
