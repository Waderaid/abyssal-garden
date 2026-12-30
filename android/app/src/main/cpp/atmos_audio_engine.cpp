#include "atmos_audio_engine.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace abyssal::audio {

namespace {

// ITU-R BS.2051 7.1.4 loudspeaker azimuth/elevation directions in world space
// (+X right, +Y up, -Z forward)
constexpr std::array<Vec3, 12> makeSpeakerDirs() {
    auto dir = [](float azDeg, float elDeg) -> Vec3 {
        float az = azDeg * kPi / 180.0f;
        float el = elDeg * kPi / 180.0f;
        float ce = std::cos(el);
        return {std::sin(az) * ce, std::sin(el), -std::cos(az) * ce};
    };
    return {{
        dir(-30.0f,  0.0f),   // 0: FL
        dir( 30.0f,  0.0f),   // 1: FR
        dir(  0.0f,  0.0f),   // 2: FC
        dir(  0.0f, -25.0f),  // 3: LFE (omnidirectional low bass)
        dir(-135.0f, 0.0f),   // 4: BL
        dir( 135.0f, 0.0f),   // 5: BR
        dir(-90.0f,  0.0f),   // 6: SL
        dir( 90.0f,  0.0f),   // 7: SR
        dir(-45.0f,  48.0f),  // 8: TFL (overhead front-left surface waves)
        dir( 45.0f,  48.0f),  // 9: TFR (overhead front-right surface waves)
        dir(-135.0f, 48.0f),  // 10: TBL (overhead back-left surface waves)
        dir( 135.0f, 48.0f),  // 11: TBR (overhead back-right surface waves)
    }};
}

const std::array<Vec3, 12> kSpeakerDirs = makeSpeakerDirs();

inline float softLimit(float x) {
    // Smooth saturation near -1 dBFS, prevents harsh clipping
    constexpr float kCeil = 0.89f;
    if (std::fabs(x) < 0.7f) return x;
    return kCeil * std::tanh(x / kCeil);
}

inline float sanitize(float x) {
    return std::isfinite(x) ? x : 0.0f;
}

inline float ringReadFrac(const std::array<float, 128>& ring, uint32_t writeIdx, float delaySamples) {
    delaySamples = clampf(delaySamples, 0.0f, 120.0f);
    float pos = static_cast<float>(writeIdx) - delaySamples;
    while (pos < 0.0f) pos += 128.0f;
    int i0 = static_cast<int>(pos) & 127;
    int i1 = (i0 + 1) & 127;
    float frac = pos - std::floor(pos);
    return ring[i0] + (ring[i1] - ring[i0]) * frac;
}

} // namespace

const std::array<Vec3, 12>& SpatialAtmosEngine::speakerDirs714() {
    return kSpeakerDirs;
}

Vec3 SpatialAtmosEngine::worldToHead(const Vec3& vWorld, const ListenerState& listener) {
    // Apply conjugate of listener quaternion (qx, qy, qz, qw)
    float qx = -listener.qx, qy = -listener.qy, qz = -listener.qz, qw = listener.qw;
    float norm = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (norm < 1e-6f) return vWorld;
    qx /= norm; qy /= norm; qz /= norm; qw /= norm;
    // v' = v + 2 * cross(q.xyz, cross(q.xyz, v) + qw * v)
    float tx = qy * vWorld.z - qz * vWorld.y + qw * vWorld.x;
    float ty = qz * vWorld.x - qx * vWorld.z + qw * vWorld.y;
    float tz = qx * vWorld.y - qy * vWorld.x + qw * vWorld.z;
    return {
        vWorld.x + 2.0f * (qy * tz - qz * ty),
        vWorld.y + 2.0f * (qz * tx - qx * tz),
        vWorld.z + 2.0f * (qx * ty - qy * tx),
    };
}

void SpatialAtmosEngine::computeBinauralParams(const Vec3& dirHead, int sampleRate,
                                               float& gainL, float& gainR,
                                               float& delaySamplesL, float& delaySamplesR,
                                               float& shadowCutoffL, float& shadowCutoffR,
                                               float& elevationBright) {
    float len = std::sqrt(dirHead.x * dirHead.x + dirHead.y * dirHead.y + dirHead.z * dirHead.z);
    if (len < 1e-5f) {
        gainL = gainR = 0.707f;
        delaySamplesL = delaySamplesR = 0.0f;
        shadowCutoffL = shadowCutoffR = 0.85f;
        elevationBright = 1.0f;
        return;
    }
    float x = dirHead.x / len; // +1 = right ear, -1 = left ear
    float y = dirHead.y / len; // +1 = overhead, -1 = below
    float z = dirHead.z / len; // -1 = front, +1 = behind

    // Woodworth ITD approximation (head radius 0.0875m, speed of sound in air at ears ~343 m/s)
    // Max ITD ~ 0.65 ms => ~31 samples at 48 kHz
    float sinAz = clampf(x, -1.0f, 1.0f);
    float theta = std::asin(std::fabs(sinAz));
    float itdSec = (0.0875f / 343.0f) * (theta + std::fabs(sinAz));
    float itdSamples = itdSec * static_cast<float>(sampleRate);
    if (x >= 0.0f) {
        // Sound to the right arrives at RIGHT ear first, delayed at LEFT ear
        delaySamplesR = 0.0f;
        delaySamplesL = itdSamples;
    } else {
        delaySamplesL = 0.0f;
        delaySamplesR = itdSamples;
    }

    // Equal-power panning + subtle front/back pinna darkening (-Z front brightest, +Z rear slightly warmer)
    float pan = (x * 0.5f + 0.5f); // 0 = left, 1 = right
    float rearFactor = clampf(z * 0.5f + 0.5f, 0.0f, 1.0f);
    float fbScale = 1.0f - 0.16f * rearFactor;
    float elevScale = 0.90f + 0.12f * y;
    gainL = std::cos(pan * kPi * 0.5f) * fbScale * elevScale;
    gainR = std::sin(pan * kPi * 0.5f) * fbScale * elevScale;

    // Head-shadow low-pass filter alpha (higher = brighter, lower = muffled far ear)
    float nearAlpha = 0.92f - 0.25f * rearFactor;
    float farAlpha = 0.26f + 0.16f * (1.0f - std::fabs(x)) - 0.06f * rearFactor;
    if (x >= 0.0f) {
        shadowCutoffR = clampf(nearAlpha, 0.2f, 0.98f);
        shadowCutoffL = clampf(farAlpha, 0.12f, 0.95f);
    } else {
        shadowCutoffL = clampf(nearAlpha, 0.2f, 0.98f);
        shadowCutoffR = clampf(farAlpha, 0.12f, 0.95f);
    }
    // Overhead height channels (+Y) get gentle air/presence cue; below-horizon sounds get slightly warmer
    elevationBright = clampf(0.82f + 0.28f * y, 0.65f, 1.15f);
}

void SpatialAtmosEngine::FdnReverb::init(int sr) {
    float scale = static_cast<float>(sr) / 48000.0f;
    for (int i = 0; i < 4; ++i) {
        int len = std::max(64, static_cast<int>(kDelays[i] * scale));
        lines[i].assign(len, 0.0f);
        pos[i] = 0;
        lp[i] = 0.0f;
    }
}

void SpatialAtmosEngine::FdnReverb::process(float inL, float inR, float damping, float feedback, float& outL, float& outR) {
    float r[4];
    for (int i = 0; i < 4; ++i) {
        float v = lines[i][pos[i]];
        lp[i] += damping * (v - lp[i]); // Underwater absorption low-pass inside tank
        r[i] = lp[i];
    }
    // Orthogonal Hadamard 4x4 mixing matrix (gain 0.5)
    float m0 = 0.5f * ( r[0] + r[1] + r[2] + r[3]);
    float m1 = 0.5f * ( r[0] - r[1] + r[2] - r[3]);
    float m2 = 0.5f * ( r[0] + r[1] - r[2] - r[3]);
    float m3 = 0.5f * ( r[0] - r[1] - r[2] + r[3]);
    lines[0][pos[0]] = sanitize(inL + m0 * feedback);
    lines[1][pos[1]] = sanitize(inR + m1 * feedback);
    lines[2][pos[2]] = sanitize(inL * 0.7f - inR * 0.7f + m2 * feedback);
    lines[3][pos[3]] = sanitize(-inL * 0.7f - inR * 0.7f + m3 * feedback);
    for (int i = 0; i < 4; ++i) {
        if (++pos[i] >= static_cast<int>(lines[i].size())) pos[i] = 0;
    }
    outL = 0.5f * (r[0] + r[2]);
    outR = 0.5f * (r[1] + r[3]);
}

SpatialAtmosEngine::SpatialAtmosEngine(int sampleRate) : sampleRate_(std::max(16000, sampleRate)) {
    reverb_.init(sampleRate_);
    // Initialize fixed landmark objects
    objects_[6].worldPos = kShipwreckPos;
    objects_[6].baseGain = 0.65f;
    objects_[6].refDist = 7.0f;
    objects_[6].maxDist = 65.0f;
    objects_[6].reverbSend = 0.45f;
    objects_[6].active = true;
}

void SpatialAtmosEngine::setStem(const std::string& name, int channels, int sampleRate,
                                 const float* interleaved, size_t frameCount) {
    if (!interleaved || frameCount == 0 || channels <= 0) return;
    StemBuffer buf;
    buf.channels = channels;
    buf.sampleRate = sampleRate > 0 ? sampleRate : 48000;
    buf.samples.assign(interleaved, interleaved + frameCount * static_cast<size_t>(channels));
    std::lock_guard<std::mutex> lock(dataMutex_);
    stems_[name] = std::move(buf);

    // Wire pooled object voices to their matching stems safely
    auto getStem = [&](const std::string& key) -> const StemBuffer* {
        auto it = stems_.find(key);
        return it != stems_.end() ? &it->second : nullptr;
    };
    const StemBuffer* bub = getStem("bubbles_underwater");
    const StemBuffer* rush = getStem("water_rush_swim");
    const StemBuffer* ship = getStem("shipwreck_creak");
    const StemBuffer* reef = getStem("reef_hydrophone");
    for (int i = 0; i < 4; ++i) {
        objects_[i].stem = bub;
        objects_[i].loop = true;
        objects_[i].phase = i * 48000.0 * 3.1;
        objects_[i].baseGain = 0.60f;
        objects_[i].refDist = 2.8f;
        objects_[i].maxDist = 32.0f;
        objects_[i].reverbSend = 0.25f;
    }
    for (int i = 4; i < 6; ++i) {
        objects_[i].stem = rush;
        objects_[i].loop = true;
        objects_[i].phase = (i - 4) * 48000.0 * 4.7;
        objects_[i].baseGain = 0.42f;
        objects_[i].refDist = 4.5f;
        objects_[i].maxDist = 40.0f;
        objects_[i].reverbSend = 0.35f;
    }
    objects_[6].stem = ship;
    objects_[6].loop = true;
    objects_[7].stem = reef;
    objects_[7].loop = true;
    objects_[7].baseGain = 0.48f;
    objects_[7].refDist = 9.0f;
    objects_[7].maxDist = 52.0f;
    objects_[7].reverbSend = 0.30f;
}

void SpatialAtmosEngine::setLandmarks(const std::vector<Vec3>& vents,
                                      const std::vector<MantaDef>& mantas,
                                      const std::vector<SpongeGarden>& gardens) {
    std::lock_guard<std::mutex> lock(dataMutex_);
    vents_ = vents;
    mantas_ = mantas;
    gardens_ = gardens;
}

void SpatialAtmosEngine::updateListener(const ListenerState& state) {
    std::lock_guard<std::mutex> lock(listenerMutex_);
    listener_ = state;
}

void SpatialAtmosEngine::setMode(AudioMode mode) {
    mode_.store(static_cast<int>(mode), std::memory_order_relaxed);
}

float SpatialAtmosEngine::sampleStem(const StemBuffer* stem, double& phase, bool loop, int ch, double rateScale) const {
    if (!stem || stem->samples.empty()) return 0.0f;
    size_t nf = stem->frames();
    if (nf == 0) return 0.0f;
    if (phase >= static_cast<double>(nf)) {
        if (loop) phase = std::fmod(phase, static_cast<double>(nf));
        else return 0.0f;
    }
    int c = std::min(ch, stem->channels - 1);
    size_t i0 = static_cast<size_t>(phase);
    size_t i1 = loop ? ((i0 + 1) % nf) : std::min(i0 + 1, nf - 1);
    float frac = static_cast<float>(phase - static_cast<double>(i0));
    float s0 = stem->samples[i0 * static_cast<size_t>(stem->channels) + c];
    float s1 = stem->samples[i1 * static_cast<size_t>(stem->channels) + c];
    if (ch == stem->channels - 1) {
        phase += (static_cast<double>(stem->sampleRate) / static_cast<double>(sampleRate_)) * rateScale;
    }
    return s0 + (s1 - s0) * frac;
}

void SpatialAtmosEngine::triggerNextWhale(const ListenerState& st) {
    const char* keys[3] = {"whale_humpback", "whale_blue", "whale_52hz"};
    auto it = stems_.find(keys[whaleSeq_ % 3]);
    if (it == stems_.end()) {
        whaleCooldown_ = 4.0f;
        return;
    }
    int slot = 8 + static_cast<int>(whaleSeq_ & 1u);
    auto& w = objects_[slot];
    w.stem = &it->second;
    w.loop = false;
    w.phase = 0.0;
    w.active = true;
    w.baseGain = 0.55f;
    w.refDist = 18.0f;
    w.maxDist = 140.0f;
    w.reverbSend = 0.85f;
    // Place whale calls around the whale fluke landmark or distant sunlit canyon horizon
    float angle = rng_.next() * kTau;
    float dist = rng_.rr(22.0f, 52.0f);
    if ((whaleSeq_ % 3) == 0) {
        w.worldPos = {kWhaleFlukePos.x + std::cos(angle) * 14.0f, rng_.rr(-32.0f, -14.0f), kWhaleFlukePos.z + std::sin(angle) * 14.0f};
    } else {
        w.worldPos = {st.posX + std::cos(angle) * dist, rng_.rr(-34.0f, -12.0f), st.posZ + std::sin(angle) * dist};
    }
    whaleSeq_++;
    whaleCooldown_ = rng_.rr(14.0f, 28.0f);
}

void SpatialAtmosEngine::refreshSpatialTargets(const ListenerState& st, float blockDurationSec) {
    // Nearest 4 bubble vents
    if (!vents_.empty()) {
        std::array<std::pair<float, int>, 4> best;
        best.fill({1e12f, -1});
        for (int i = 0; i < static_cast<int>(vents_.size()); ++i) {
            float dx = vents_[i].x - st.posX, dz = vents_[i].z - st.posZ;
            float d2 = dx * dx + dz * dz;
            for (int slot = 0; slot < 4; ++slot) {
                if (d2 < best[slot].first) {
                    for (int s = 3; s > slot; --s) best[s] = best[s - 1];
                    best[slot] = {d2, i};
                    break;
                }
            }
        }
        for (int slot = 0; slot < 4; ++slot) {
            if (best[slot].second >= 0) {
                const auto& v = vents_[best[slot].second];
                // Bubbles rise from seafloor vent up past listener to surface
                objects_[slot].worldPos = {v.x, clampf(st.posY, v.y, -1.0f), v.z};
                objects_[slot].active = (objects_[slot].stem != nullptr);
            } else {
                objects_[slot].active = false;
            }
        }
    }

    // Nearest 2 gliding manta rays
    if (!mantas_.empty()) {
        std::array<std::pair<float, Vec3>, 2> best;
        best.fill({1e12f, Vec3{}});
        for (const auto& m : mantas_) {
            Vec3 p = m.positionAt(st.worldTime);
            float dx = p.x - st.posX, dy = p.y - st.posY, dz = p.z - st.posZ;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < best[0].first) {
                best[1] = best[0];
                best[0] = {d2, p};
            } else if (d2 < best[1].first) {
                best[1] = {d2, p};
            }
        }
        for (int i = 0; i < 2; ++i) {
            objects_[4 + i].worldPos = best[i].second;
            objects_[4 + i].active = (objects_[4 + i].stem != nullptr && best[i].first < 45.0f * 45.0f);
        }
    }

    // Shipwreck creak
    objects_[6].worldPos = kShipwreckPos;
    objects_[6].active = (objects_[6].stem != nullptr);

    // Nearest sponge/coral garden reef bioacoustics
    if (!gardens_.empty()) {
        float bestD2 = 1e12f;
        Vec3 bestPos{};
        for (const auto& gd : gardens_) {
            float dx = gd.x - st.posX, dz = gd.z - st.posZ;
            float d2 = dx * dx + dz * dz;
            if (d2 < bestD2) { bestD2 = d2; bestPos = {gd.x, -38.0f, gd.z}; }
        }
        objects_[7].worldPos = bestPos;
        objects_[7].active = (objects_[7].stem != nullptr);
    }

    // Whale call scheduler
    whaleCooldown_ -= blockDurationSec;
    if (whaleCooldown_ <= 0.0f) {
        triggerNextWhale(st);
    }
    for (int i = 8; i <= 9; ++i) {
        if (objects_[i].active && objects_[i].stem &&
            objects_[i].phase >= static_cast<double>(objects_[i].stem->frames())) {
            objects_[i].active = false;
        }
    }
}

void SpatialAtmosEngine::renderBedFrame(const ListenerState& st, std::array<float, 12>& bed12, float depthSurfaceFactor) {
    bed12.fill(0.0f);
    auto itDeep = stems_.find("ocean_deep_bed");
    auto itSurr = stems_.find("ocean_surround_bed");
    auto itSurf = stems_.find("ocean_surface_waves");

    float dL = 0.0f, dR = 0.0f;
    if (itDeep != stems_.end()) {
        dL = sampleStem(&itDeep->second, deepPhase_, true, 0);
        dR = sampleStem(&itDeep->second, deepPhase_, true, 1);
    }
    float sL = 0.0f, sR = 0.0f;
    if (itSurr != stems_.end()) {
        sL = sampleStem(&itSurr->second, surrPhase_, true, 0, 0.96);
        sR = sampleStem(&itSurr->second, surrPhase_, true, 1, 0.96);
    }
    float wL = 0.0f, wR = 0.0f;
    if (itSurf != stems_.end()) {
        wL = sampleStem(&itSurf->second, surfPhase_, true, 0, 0.98);
        wR = sampleStem(&itSurf->second, surfPhase_, true, 1, 0.98);
    }

    // Depth-dependent low-pass filter on overhead ocean surface waves
    // Near surface (depthSurfaceFactor=1): open & airy; deep seabed (0): warm submerged rumble
    float surfCutoff = 0.08f + 0.65f * depthSurfaceFactor;
    surfLpL_ += surfCutoff * (wL - surfLpL_);
    surfLpR_ += surfCutoff * (wR - surfLpR_);
    float surfGain = 0.16f + 0.62f * depthSurfaceFactor * depthSurfaceFactor;

    // Gentle slow breathing modulation on ambient bed so it feels alive
    float breath = 0.88f + 0.12f * std::sin(lfoTime_ * 0.17f);
    float deepG = 0.62f * breath;
    float surrG = 0.50f * (0.90f + 0.10f * std::cos(lfoTime_ * 0.11f));

    // Ear-level 7.1 bed (real hydrophones)
    bed12[0] = dL * deepG;
    bed12[1] = dR * deepG;
    bed12[2] = 0.25f * (dL + dR) * deepG;
    // Sub-110 Hz deep abyssal pressure in LFE
    float lfeIn = 0.5f * (dL + dR + sL + sR);
    lfeLp_ += 0.014f * (lfeIn - lfeLp_);
    bed12[3] = lfeLp_ * 0.72f;
    bed12[4] = sL * surrG;
    bed12[5] = sR * surrG;
    bed12[6] = 0.55f * dL * deepG + 0.45f * sL * surrG;
    bed12[7] = 0.55f * dR * deepG + 0.45f * sR * surrG;

    // 4 Overhead Atmos Height channels (TFL, TFR, TBL, TBR): real ocean surface waves!
    bed12[8]  = surfLpL_ * surfGain;
    bed12[9]  = surfLpR_ * surfGain;
    bed12[10] = surfLpR_ * surfGain * 0.72f; // slight decorrelation behind
    bed12[11] = surfLpL_ * surfGain * 0.72f;
    (void)st;
}

void SpatialAtmosEngine::processObjectSample(ObjectVoice& v, const ListenerState& st, bool objectsOnly,
                                             float& dryL, float& dryR, float& revInL, float& revInR,
                                             std::array<float, 12>* vbap12) {
    if (!v.active || !v.stem) return;
    float dx = v.worldPos.x - st.posX;
    float dy = v.worldPos.y - st.posY;
    float dz = v.worldPos.z - st.posZ;
    float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist > v.maxDist) {
        // Keep advancing non-looping calls or silent idle loops smoothly
        if (!v.loop) sampleStem(v.stem, v.phase, false, 0);
        return;
    }

    float raw = sampleStem(v.stem, v.phase, v.loop, 0);
    // Distance attenuation (inverse-distance rolloff clamped cleanly)
    float atten = v.refDist / (v.refDist + std::max(0.0f, dist - v.refDist));
    atten *= 1.0f - clampf((dist - v.maxDist * 0.7f) / (v.maxDist * 0.3f), 0.0f, 1.0f);
    // Underwater high-frequency absorption with distance
    float waterAlpha = clampf(1.0f / (1.0f + dist * 0.08f), 0.08f, 0.96f);
    v.waterLp += waterAlpha * (raw - v.waterLp);
    float mono = v.waterLp * v.baseGain * atten;
    (void)objectsOnly;

    Vec3 dirWorld = {dx, dy, dz};
    Vec3 dirHead = worldToHead(dirWorld, st);

    if (vbap12 != nullptr) {
        // Project into 12-channel 7.1.4 Atmos speakers (VBAP-style cosine power weighting)
        float dl = std::max(dist, 1e-4f);
        Vec3 u = {dirHead.x / dl, dirHead.y / dl, dirHead.z / dl};
        float sumW = 0.0f;
        std::array<float, 12> w{};
        for (int s = 0; s < 12; ++s) {
            if (s == 3) continue; // skip LFE for point objects
            float dot = kSpeakerDirs[s].x * u.x + kSpeakerDirs[s].y * u.y + kSpeakerDirs[s].z * u.z;
            float p = std::max(0.0f, dot);
            w[s] = p * p * p;
            sumW += w[s] * w[s];
        }
        float norm = sumW > 1e-6f ? (1.0f / std::sqrt(sumW)) : 0.0f;
        for (int s = 0; s < 12; ++s) (*vbap12)[s] += mono * w[s] * norm;
        revInL += mono * v.reverbSend * 0.5f;
        revInR += mono * v.reverbSend * 0.5f;
        return;
    }

    float gL, gR, dL, dR, cL, cR, eBright;
    computeBinauralParams(dirHead, sampleRate_, gL, gR, dL, dR, cL, cR, eBright);

    v.ringL[v.ringIdx] = mono;
    v.ringR[v.ringIdx] = mono;
    float sL = ringReadFrac(v.ringL, v.ringIdx, dL) * gL;
    float sR = ringReadFrac(v.ringR, v.ringIdx, dR) * gR;
    v.ringIdx = (v.ringIdx + 1) & 127;

    v.lpL += clampf(cL * eBright, 0.1f, 0.99f) * (sL - v.lpL);
    v.lpR += clampf(cR * eBright, 0.1f, 0.99f) * (sR - v.lpR);
    dryL += v.lpL;
    dryR += v.lpR;
    revInL += v.lpL * v.reverbSend;
    revInR += v.lpR * v.reverbSend;
}

void SpatialAtmosEngine::renderStereo(float* outInterleaved, int numFrames) {
    if (!outInterleaved || numFrames <= 0) return;

    ListenerState st;
    {
        std::lock_guard<std::mutex> lock(listenerMutex_);
        st = listener_;
    }

    AudioMode curMode = mode();
    bool objectsOnly = (curMode == AudioMode::DolbyDdpPlus3D);
    float targetGain = muted_.load(std::memory_order_relaxed) ? 0.0f : masterVol_.load(std::memory_order_relaxed);
    float sg = smoothGain_.load(std::memory_order_relaxed);

    float speed = std::sqrt(st.velX * st.velX + st.velY * st.velY + st.velZ * st.velZ);
    if (speed > 60.0f) speed = 0.0f;

    std::lock_guard<std::mutex> dataLock(dataMutex_);
    refreshSpatialTargets(st, static_cast<float>(numFrames) / static_cast<float>(sampleRate_));
    auto itRush = stems_.find("water_rush_swim");
    const StemBuffer* rushStem = itRush != stems_.end() ? &itRush->second : nullptr;

    std::array<float, 12> bed12{};
    std::array<Vec3, 12> spkHead{};
    std::array<float, 12> spkGL{}, spkGR{}, spkDL{}, spkDR{}, spkCL{}, spkCR{}, spkElev{};
    for (int s = 0; s < 12; ++s) {
        spkHead[s] = worldToHead(kSpeakerDirs[s], st);
        computeBinauralParams(spkHead[s], sampleRate_,
                              spkGL[s], spkGR[s], spkDL[s], spkDR[s], spkCL[s], spkCR[s], spkElev[s]);
    }

    for (int f = 0; f < numFrames; ++f) {
        lfoTime_ += 1.0f / static_cast<float>(sampleRate_);
        smoothSpeed_ += 0.002f * (speed - smoothSpeed_);
        float depthSurf = clampf(1.0f + st.posY / 30.0f, 0.0f, 1.0f);
        smoothDepth_ += 0.001f * (depthSurf - smoothDepth_);
        smoothPurple_ += 0.001f * (st.purpleZone - smoothPurple_);
        sg += 0.002f * (targetGain - sg);

        float dryL = 0.0f, dryR = 0.0f, revInL = 0.0f, revInR = 0.0f;

        if (!objectsOnly) {
            renderBedFrame(st, bed12, smoothDepth_);
            for (int s = 0; s < 12; ++s) {
                float x = bed12[s];
                if (s == 3) {
                    // LFE goes evenly to both ears without ITD
                    dryL += x * 0.65f;
                    dryR += x * 0.65f;
                    continue;
                }
                auto& ss = spkState_[s];
                ss.ringL[ss.ringIdx] = x;
                ss.ringR[ss.ringIdx] = x;
                float sL = ringReadFrac(ss.ringL, ss.ringIdx, spkDL[s]) * spkGL[s];
                float sR = ringReadFrac(ss.ringR, ss.ringIdx, spkDR[s]) * spkGR[s];
                ss.ringIdx = (ss.ringIdx + 1) & 127;

                float aL = clampf(spkCL[s] * spkElev[s], 0.12f, 0.99f);
                float aR = clampf(spkCR[s] * spkElev[s], 0.12f, 0.99f);
                ss.lpL += aL * (sL - ss.lpL);
                ss.lpR += aR * (sR - ss.lpR);
                dryL += ss.lpL * 0.34f;
                dryR += ss.lpR * 0.34f;
                if (s >= 8) {
                    revInL += ss.lpL * 0.16f;
                    revInR += ss.lpR * 0.16f;
                }
            }
        }

        // 6DoF 3D scene objects (active in ALL modes including Dolby DD+ overlay!)
        for (int i = 0; i < kNumObjects; ++i) {
            processObjectSample(objects_[i], st, objectsOnly, dryL, dryR, revInL, revInR, nullptr);
        }

        // Player swim rush (modulates real turbulent hydrophone flow by swim velocity)
        if (rushStem) {
            float rushRaw = sampleStem(rushStem, rushPhase_, true, 0, 0.85 + 0.015 * smoothSpeed_);
            float rushGain = 0.52f * std::pow(clampf(smoothSpeed_ / 26.0f, 0.0f, 1.0f), 1.15f);
            float rushAlpha = clampf(0.10f + 0.025f * smoothSpeed_, 0.08f, 0.72f);
            rushLp_ += rushAlpha * (rushRaw - rushLp_);
            dryL += rushLp_ * rushGain * 0.8f;
            dryR += rushLp_ * rushGain * 0.8f;
        }

        // Lush underwater FDN reverb (warmer & deeper inside Purple Grotto)
        float fb = 0.66f + 0.16f * smoothPurple_;
        float damp = 0.28f - 0.08f * smoothPurple_;
        float rvL = 0.0f, rvR = 0.0f;
        reverb_.process(revInL, revInR, damp, fb, rvL, rvR);
        float wet = 0.28f + 0.18f * smoothPurple_;

        float outL = softLimit(sanitize((dryL + rvL * wet) * sg));
        float outR = softLimit(sanitize((dryR + rvR * wet) * sg));
        outInterleaved[f * 2] = outL;
        outInterleaved[f * 2 + 1] = outR;
    }
    smoothGain_.store(sg, std::memory_order_relaxed);
}

void SpatialAtmosEngine::render714(float* outInterleaved12, int numFrames) {
    if (!outInterleaved12 || numFrames <= 0) return;

    ListenerState st;
    {
        std::lock_guard<std::mutex> lock(listenerMutex_);
        st = listener_;
    }

    float targetGain = muted_.load(std::memory_order_relaxed) ? 0.0f : masterVol_.load(std::memory_order_relaxed);
    float sg = smoothGain_.load(std::memory_order_relaxed);
    float speed = std::sqrt(st.velX * st.velX + st.velY * st.velY + st.velZ * st.velZ);
    if (speed > 60.0f) speed = 0.0f;

    std::lock_guard<std::mutex> dataLock(dataMutex_);
    refreshSpatialTargets(st, static_cast<float>(numFrames) / static_cast<float>(sampleRate_));
    auto itRush = stems_.find("water_rush_swim");
    const StemBuffer* rushStem = itRush != stems_.end() ? &itRush->second : nullptr;

    std::array<float, 12> bed12{};
    std::array<float, 12> obj12{};
    for (int f = 0; f < numFrames; ++f) {
        lfoTime_ += 1.0f / static_cast<float>(sampleRate_);
        smoothSpeed_ += 0.002f * (speed - smoothSpeed_);
        float depthSurf = clampf(1.0f + st.posY / 30.0f, 0.0f, 1.0f);
        smoothDepth_ += 0.001f * (depthSurf - smoothDepth_);
        smoothPurple_ += 0.001f * (st.purpleZone - smoothPurple_);
        sg += 0.002f * (targetGain - sg);

        renderBedFrame(st, bed12, smoothDepth_);
        obj12.fill(0.0f);
        float dL = 0.0f, dR = 0.0f, rvInL = 0.0f, rvInR = 0.0f;
        for (int i = 0; i < kNumObjects; ++i) {
            processObjectSample(objects_[i], st, false, dL, dR, rvInL, rvInR, &obj12);
        }

        if (rushStem) {
            float rushRaw = sampleStem(rushStem, rushPhase_, true, 0, 0.85 + 0.015 * smoothSpeed_);
            float rushGain = 0.45f * std::pow(clampf(smoothSpeed_ / 26.0f, 0.0f, 1.0f), 1.15f);
            rushLp_ += clampf(0.10f + 0.025f * smoothSpeed_, 0.08f, 0.72f) * (rushRaw - rushLp_);
            float r = rushLp_ * rushGain;
            bed12[0] += r * 0.6f; bed12[1] += r * 0.6f;
            bed12[6] += r * 0.4f; bed12[7] += r * 0.4f;
        }

        float rvL = 0.0f, rvR = 0.0f;
        reverb_.process(rvInL, rvInR, 0.28f - 0.08f * smoothPurple_, 0.66f + 0.16f * smoothPurple_, rvL, rvR);
        float wet = 0.24f + 0.16f * smoothPurple_;
        bed12[4] += rvL * wet; bed12[5] += rvR * wet;
        bed12[10] += rvL * wet * 0.5f; bed12[11] += rvR * wet * 0.5f;

        for (int c = 0; c < 12; ++c) {
            outInterleaved12[f * 12 + c] = softLimit(sanitize((bed12[c] + obj12[c]) * sg));
        }
    }
    smoothGain_.store(sg, std::memory_order_relaxed);
}

} // namespace abyssal::audio
