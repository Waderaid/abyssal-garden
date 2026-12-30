#include "oboe_audio_output.h"
#include <android/log.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AbyssalAudio", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AbyssalAudio", __VA_ARGS__)

namespace abyssal::audio {

OboeAudioOutput::OboeAudioOutput(SpatialAtmosEngine& engine) : engine_(engine) {}

OboeAudioOutput::~OboeAudioOutput() {
    stop();
}

bool OboeAudioOutput::start() {
    if (running_) return true;
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Shared)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(oboe::ChannelCount::Stereo)
        ->setSampleRate(48000)
        ->setUsage(oboe::Usage::Game)
        ->setContentType(oboe::ContentType::Movie)
        ->setDataCallback(this)
        ->setErrorCallback(this);

    oboe::Result result = builder.openStream(stream_);
    if (result != oboe::Result::OK || !stream_) {
        LOGE("Failed to open Oboe stream: %s", oboe::convertToText(result));
        return false;
    }
    result = stream_->requestStart();
    if (result != oboe::Result::OK) {
        LOGE("Failed to start Oboe stream: %s", oboe::convertToText(result));
        stream_->close();
        stream_.reset();
        return false;
    }
    running_ = true;
    LOGI("Oboe Spatial Atmos stream started: %d Hz, %d ch, buf=%d",
         stream_->getSampleRate(), stream_->getChannelCount(), stream_->getBufferSizeInFrames());
    return true;
}

void OboeAudioOutput::stop() {
    if (stream_) {
        stream_->stop();
        stream_->close();
        stream_.reset();
    }
    running_ = false;
}

oboe::DataCallbackResult OboeAudioOutput::onAudioReady(oboe::AudioStream*, void* audioData, int32_t numFrames) {
    auto* out = static_cast<float*>(audioData);
    if (engine_.mode() == AudioMode::HorizonSpatializer714) {
        // Android AudioTrack CHANNEL_OUT_7POINT1POINT4 owns playback in Spatializer mode
        std::fill(out, out + numFrames * 2, 0.0f);
        return oboe::DataCallbackResult::Continue;
    }
    engine_.renderStereo(out, numFrames);
    return oboe::DataCallbackResult::Continue;
}

void OboeAudioOutput::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    LOGE("Oboe stream error after close: %s; restarting", oboe::convertToText(error));
    running_ = false;
    if (error == oboe::Result::ErrorDisconnected) {
        start();
    }
}

} // namespace abyssal::audio
