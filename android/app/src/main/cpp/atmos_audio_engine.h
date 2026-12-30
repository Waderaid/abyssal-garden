#pragma once

#include "abyssal_world.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace abyssal::audio {

enum class AudioMode : int {
    Binaural714 = 0,       // Real-time 7.1.4 Atmos bed + 6DoF 3D objects -> HRTF binaural stereo (Oboe/AAudio)
    HorizonSpatializer714 = 1, // Real 12-ch CHANNEL_OUT_7POINT1POINT4 PCM -> Horizon OS Spatializer
    DolbyDdpPlus3D = 2,    // ExoPlayer E-AC-3 5.1/JOC bed + real-time 3D scene objects overlay
};

struct StemBuffer {
    int channels = 1;
    int sampleRate = 48000;
    std::vector<float> samples; // interleaved
    size_t frames() const { return channels > 0 ? samples.size() / static_cast<size_t>(channels) : 0; }
};

struct ListenerState {
    float posX = 10.0f, posY = -41.0f, posZ = 7.0f;
    // OpenXR orientation quaternion (x, y, z, w) rotating head-local (+X right, +Y up, -Z fwd) into world
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
    float worldTime = 0.0f;
    float purpleZone = 0.0f; // [0..1]
};

// Pure portable C++20 Spatial Atmos 7.1.4 + 6DoF 3D Object VR Audio Engine
class SpatialAtmosEngine {
public:
    explicit SpatialAtmosEngine(int sampleRate = 48000);

    void setStem(const std::string& name, int channels, int sampleRate, const float* interleaved, size_t frameCount);
    void setLandmarks(const std::vector<Vec3>& vents,
                      const std::vector<MantaDef>& mantas,
                      const std::vector<SpongeGarden>& gardens);
    void updateListener(const ListenerState& state);

    void setMode(AudioMode mode);
    AudioMode mode() const { return static_cast<AudioMode>(mode_.load(std::memory_order_relaxed)); }
    void setMuted(bool muted) { muted_.store(muted, std::memory_order_relaxed); }
    bool isMuted() const { return muted_.load(std::memory_order_relaxed); }
    void setMasterVolume(float vol) { masterVol_.store(clampf(vol, 0.0f, 1.5f), std::memory_order_relaxed); }
    float masterVolume() const { return masterVol_.load(std::memory_order_relaxed); }

    // Render stereo binaural float output (interleaved L,R). Safe to call from Oboe audio thread.
    void renderStereo(float* outInterleaved, int numFrames);

    // Render true 12-channel 7.1.4 Atmos PCM (FL, FR, FC, LFE, BL, BR, SL, SR, TFL, TFR, TBL, TBR)
    // for Android/Horizon OS AudioTrack CHANNEL_OUT_7POINT1POINT4 + Spatializer.
    void render714(float* outInterleaved12, int numFrames);

    // Expose virtual 7.1.4 speaker unit directions in world space (for tests & verification)
    static const std::array<Vec3, 12>& speakerDirs714();

    // Rotate a world-space vector into head-local space (+X right, +Y up, -Z forward)
    static Vec3 worldToHead(const Vec3& vWorld, const ListenerState& listener);

    // Compute per-ear binaural weights & ITD sample delay for a head-local unit direction
    static void computeBinauralParams(const Vec3& dirHead, int sampleRate,
                                      float& gainL, float& gainR,
                                      float& delaySamplesL, float& delaySamplesR,
                                      float& shadowCutoffL, float& shadowCutoffR,
                                      float& elevationBright);

private:
    struct ObjectVoice {
        const StemBuffer* stem = nullptr;
        double phase = 0.0;
        bool loop = true;
        bool active = false;
        Vec3 worldPos{};
        float baseGain = 1.0f;
        float refDist = 4.0f;
        float maxDist = 60.0f;
        float reverbSend = 0.25f;
        // HRTF ITD ring buffer & one-pole head-shadow / elevation state
        std::array<float, 128> ringL{};
        std::array<float, 128> ringR{};
        uint32_t ringIdx = 0;
        float lpL = 0.0f, lpR = 0.0f;
        float waterLp = 0.0f;
        float prevSample = 0.0f;
    };

    struct SpeakerBinauralState {
        std::array<float, 128> ringL{};
        std::array<float, 128> ringR{};
        uint32_t ringIdx = 0;
        float lpL = 0.0f, lpR = 0.0f;
        float shelfL = 0.0f, shelfR = 0.0f;
    };

    struct FdnReverb {
        // 4-line underwater Feedback Delay Network reverb
        static constexpr int kDelays[4] = {1553, 2111, 2837, 3671};
        std::array<std::vector<float>, 4> lines;
        std::array<int, 4> pos{0, 0, 0, 0};
        std::array<float, 4> lp{0.0f, 0.0f, 0.0f, 0.0f};

        void init(int sr);
        void process(float inL, float inR, float damping, float feedback, float& outL, float& outR);
    };

    float sampleStem(const StemBuffer* stem, double& phase, bool loop, int ch, double rateScale = 1.0) const;
    void refreshSpatialTargets(const ListenerState& st, float blockDurationSec);
    void renderBedFrame(const ListenerState& st, std::array<float, 12>& bed12, float depthSurfaceFactor);
    void processObjectSample(ObjectVoice& v, const ListenerState& st, bool objectsOnly,
                             float& dryL, float& dryR, float& revInL, float& revInR,
                             std::array<float, 12>* vbap12 = nullptr);
    void triggerNextWhale(const ListenerState& st);

    int sampleRate_;
    std::atomic<int> mode_{static_cast<int>(AudioMode::Binaural714)};
    std::atomic<bool> muted_{false};
    std::atomic<float> masterVol_{0.85f};
    std::atomic<float> smoothGain_{0.0f};

    std::mutex dataMutex_;
    std::unordered_map<std::string, StemBuffer> stems_;
    std::vector<Vec3> vents_;
    std::vector<MantaDef> mantas_;
    std::vector<SpongeGarden> gardens_;

    // Double-buffered lock-free-friendly listener snapshot
    std::mutex listenerMutex_;
    ListenerState listener_;

    // Bed playback phases
    double deepPhase_ = 0.0;
    double surrPhase_ = 0.0;
    double surfPhase_ = 0.0;
    double rushPhase_ = 0.0;
    float lfeLp_ = 0.0f;
    float surfLpL_ = 0.0f, surfLpR_ = 0.0f;
    float rushLp_ = 0.0f;
    float smoothSpeed_ = 0.0f;
    float smoothDepth_ = 0.1f;
    float smoothPurple_ = 0.0f;
    float lfoTime_ = 0.0f;

    // Speaker virtualizer state for 7.1.4 bed
    std::array<SpeakerBinauralState, 12> spkState_{};

    // Pooled 3D scene objects:
    // 0..3 = nearest 4 bubble vents
    // 4..5 = nearest 2 swimming mantas
    // 6    = sunken shipwreck
    // 7    = nearest coral/sponge garden
    // 8..9 = whale calls (humpback / blue / 52Hz)
    static constexpr int kNumObjects = 10;
    std::array<ObjectVoice, kNumObjects> objects_{};
    float whaleCooldown_ = 6.0f;
    uint32_t whaleSeq_ = 0;

    FdnReverb reverb_;
    Rng rng_{424242};
};

} // namespace abyssal::audio
