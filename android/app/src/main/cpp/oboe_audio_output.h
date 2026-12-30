#pragma once

#include "atmos_audio_engine.h"
#include <oboe/Oboe.h>
#include <memory>

namespace abyssal::audio {

class OboeAudioOutput : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    explicit OboeAudioOutput(SpatialAtmosEngine& engine);
    ~OboeAudioOutput() override;

    bool start();
    void stop();
    bool isRunning() const { return running_; }

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* stream, void* audioData, int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result error) override;

private:
    SpatialAtmosEngine& engine_;
    std::shared_ptr<oboe::AudioStream> stream_;
    bool running_ = false;
};

} // namespace abyssal::audio
