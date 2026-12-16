#include <iostream>
#include <vector>

#include "stem_separation_controller.hpp"

int main() {
    using namespace rta::sfw_umx;

    constexpr float kSampleRate = 44100.0f;
    StftConfig cfg{.nFft = 4096, .hopSize = 1024};
    SpectralBandMaskEstimator estimator{kSampleRate, cfg.nFft};

    StemSeparationController controller{cfg, estimator};
    if (!controller.initializeAudio(kSampleRate)) {
        std::cerr << "Failed to open SDL3 audio stream\n";
        return 1;
    }

    // Example 2-second stereo input (44100 * 2 * 2 floats)
    std::vector<float> stereoMix(static_cast<size_t>(kSampleRate) * 2 * 2, 0.0f);

    controller.mixer().setLoop(true);
    controller.mixer().setChannelGain(StemId::Drums, 1.0f);
    controller.mixer().setChannelGain(StemId::Bass, 0.9f);
    controller.mixer().setChannelMute(StemId::Vocals, false);

    controller.startSeparation(std::move(stereoMix), kSampleRate, /*autoPlay=*/true);

    for (int step = 0; step < 300; ++step) {
        if (controller.pollAndRouteStems()) {
            std::cout << "4 stems routed into mixer bus!\n";
        }
        SDL_Delay(15);
    }

    controller.shutdown();
    return 0;
}
