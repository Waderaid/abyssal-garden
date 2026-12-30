#include "../android/app/src/main/cpp/abyssal_world.h"
#include "../android/app/src/main/cpp/atmos_audio_engine.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>

using namespace abyssal;
using namespace abyssal::audio;

static void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << std::endl;
        std::exit(1);
    }
}

static void testMeshValid(const BuiltMesh& m, const char* name) {
    check(m.nv > 0, name);
    check(m.ib.size() >= 3 && (m.ib.size() % 3 == 0), name);
    check(m.vb.size() == static_cast<size_t>(m.nv) * 16, name);
    for (uint32_t idx : m.ib) {
        check(idx < m.nv, "mesh index out of bounds");
    }
    for (uint32_t k = 0; k < m.nv; ++k) {
        float px, py, pz;
        std::memcpy(&px, &m.vb[k * 16], 4);
        std::memcpy(&py, &m.vb[k * 16 + 4], 4);
        std::memcpy(&pz, &m.vb[k * 16 + 8], 4);
        check(std::isfinite(px) && std::isfinite(py) && std::isfinite(pz), "non-finite vertex pos");
        int8_t nx = static_cast<int8_t>(m.vb[k * 16 + 12]);
        int8_t ny = static_cast<int8_t>(m.vb[k * 16 + 13]);
        int8_t nz = static_cast<int8_t>(m.vb[k * 16 + 14]);
        float nlen = std::sqrt(float(nx * nx + ny * ny + nz * nz)) / 127.0f;
        check(nlen > 0.7f && nlen < 1.3f, "normal length sanity");
    }
    std::printf("[PASS] mesh %-10s nv=%6u tris=%6zu\n", name, m.nv, m.ib.size() / 3);
}

static void testWorld() {
    auto wc = getWorldConstants();
    check(wc.nMesas == 19 && wc.nArches == 3 && wc.nHoles == 2 && wc.nClears == 8, "primitive counts");
    check(wc.primBuffer.size() == (wc.nMesas + wc.nArches + wc.nHoles + wc.nClears) * 8, "primBuffer size");

    std::array<Pose6, 6> poses{};
    std::vector<float> flyData, flyLUT;
    std::vector<Vec3> flyPts;
    computeCameraTour(poses, flyData, flyLUT, flyPts);
    check(flyPts.size() > 500, "fly tour samples");
    Pose6 p0 = evalFlyTour(0.0f, flyData, flyLUT);
    Pose6 pMid = evalFlyTour(30.0f, flyData, flyLUT);
    check(std::isfinite(p0.x) && std::isfinite(pMid.z), "fly tour eval finite");

    testMeshValid(buildMeshChunk(1, 3, true, 1), "boulder");
    testMeshValid(buildMeshCoral(0, false), "coral_br");
    testMeshValid(buildMeshCoral(1, false), "coral_fan");
    testMeshValid(buildMeshFluke(), "fluke");
    testMeshValid(buildMeshShip(), "ship");
    testMeshValid(buildMeshManta(), "manta");
    testMeshValid(buildMeshFish(), "fish");

    // Verify collision SDF pushes camera out of solid rock cleanly
    CollisionGrid cg;
    cg.ci.assign(kCN * kCN * (kNY / 4), 0);
    // Mark a solid brick around world center
    int bx = 50, by = 5, bz = 50;
    cg.ci[bx + kCN * (by + (kNY / 4) * bz)] = 1; // all rock
    float cx = kOX + (kCO + bx * 4 + 2) * kVS;
    float cy = kOY + (by * 4 + 2) * kVS;
    float cz = kOZ + (kCO + bz * 4 + 2) * kVS;
    check(cg.signedDist(cx, cy, cz) > 0.5f, "collision inside solid brick");
    // Outside rock should be negative
    float outD = cg.signedDist(cx + 20.0f, cy, cz);
    check(outD < -0.5f, "collision outside brick");

    // Verify releaseTransientCpu preserves cached instance counts
    WorldData wd;
    wd.glints.resize(8 * 3, 1.0f);
    wd.bubbles.resize(8 * 5, 1.0f);
    wd.fish.resize(8 * 7, 1.0f);
    wd.mantas.resize(8 * 2, 1.0f);
    wd.snow.resize(4 * 11, 1.0f);
    wd.releaseTransientCpu();
    check(wd.glints.empty() && wd.bubbles.empty() && wd.fish.empty() && wd.mantas.empty() && wd.snow.empty(),
          "releaseTransientCpu frees CPU vectors");
    check(wd.nGlints() == 3 && wd.nBubbles() == 5 && wd.nFish() == 7 && wd.nMantas() == 2 && wd.nSnow() == 11,
          "releaseTransientCpu preserves instance counts");
    std::printf("[PASS] world constants, tour, meshes, collision SDF & releaseTransientCpu\n");
}

static void testSpatialAtmosAudio() {
    SpatialAtmosEngine engine(48000);
    // Feed deterministic harmonic stems to verify DSP panning, ITD, height response, & safety
    const size_t N = 48000;
    std::vector<float> mono(N), stereo(N * 2);
    for (size_t i = 0; i < N; ++i) {
        float t = static_cast<float>(i) / 48000.0f;
        float s = 0.35f * std::sin(2.0f * kPi * 330.0f * t) + 0.15f * std::sin(2.0f * kPi * 1100.0f * t);
        mono[i] = s;
        stereo[i * 2] = s;
        stereo[i * 2 + 1] = 0.9f * std::sin(2.0f * kPi * 260.0f * t);
    }
    engine.setStem("ocean_deep_bed", 2, 48000, stereo.data(), N);
    engine.setStem("ocean_surround_bed", 2, 48000, stereo.data(), N);
    engine.setStem("ocean_surface_waves", 2, 48000, stereo.data(), N);
    engine.setStem("bubbles_underwater", 1, 48000, mono.data(), N);
    engine.setStem("water_rush_swim", 1, 48000, mono.data(), N);
    engine.setStem("shipwreck_creak", 1, 48000, mono.data(), N);
    engine.setStem("reef_hydrophone", 1, 48000, mono.data(), N);
    engine.setStem("whale_humpback", 1, 48000, mono.data(), N);

    // 1. Verify binaural HRTF panning sign: right source -> louder/earlier right ear
    float gL, gR, dL, dR, cL, cR, el;
    SpatialAtmosEngine::computeBinauralParams({1.0f, 0.0f, 0.0f}, 48000, gL, gR, dL, dR, cL, cR, el);
    check(gR > gL * 2.0f, "right source louder in right ear");
    check(dL > dR + 10.0f, "right source arrives earlier in right ear (ITD)");
    check(cR > cL, "head shadowing muffles left ear for right source");

    SpatialAtmosEngine::computeBinauralParams({-1.0f, 0.0f, 0.0f}, 48000, gL, gR, dL, dR, cL, cR, el);
    check(gL > gR * 2.0f && dR > dL + 10.0f, "left source mirrored");

    // 2. Verify overhead vs below elevation cue
    float elUp, elDown;
    SpatialAtmosEngine::computeBinauralParams({0.0f, 1.0f, 0.0f}, 48000, gL, gR, dL, dR, cL, cR, elUp);
    SpatialAtmosEngine::computeBinauralParams({0.0f, -1.0f, 0.0f}, 48000, gL, gR, dL, dR, cL, cR, elDown);
    check(elUp > elDown, "overhead Atmos height channel brighter than floor");

    // 3. Verify worldToHead 90-degree yaw rotation
    // Yaw +90 deg around Y rotates +X -> -Z and +Z -> +X.
    // If listener faces -X (yaw = +90 deg), a world source at -Z is to listener's RIGHT (+X local).
    ListenerState lst;
    float half = kPi * 0.25f;
    lst.qy = std::sin(half);
    lst.qw = std::cos(half);
    Vec3 h = SpatialAtmosEngine::worldToHead({0.0f, 0.0f, -1.0f}, lst);
    check(h.x > 0.99f && std::fabs(h.z) < 0.01f, "worldToHead yaw sign");

    // 4. Verify depth reactivity on 7.1.4 overhead height channels (TFL/TFR/TBL/TBR = ch 8..11)
    engine.setLandmarks({{0.0f, -44.0f, -3.0f}}, {{0, -14, -80, 34, 0.3f, 0.06f, 5.2f, 0.7f}}, {{0, 0, 30, 0.7f}});
    auto measureTopRms = [&](float yPos) {
        ListenerState s;
        s.posX = 0.0f; s.posY = yPos; s.posZ = 0.0f;
        engine.updateListener(s);
        std::vector<float> buf(4096 * 12, 0.0f);
        // Warm up smoothers
        for (int k = 0; k < 20; ++k) engine.render714(buf.data(), 4096);
        double eTop = 0.0;
        for (int i = 0; i < 4096; ++i) {
            for (int c = 0; c < 12; ++c) {
                float v = buf[i * 12 + c];
                check(std::isfinite(v) && std::fabs(v) <= 1.0f, "7.1.4 sample valid & limited");
            }
            for (int c = 8; c < 12; ++c) {
                double v = buf[i * 12 + c];
                eTop += v * v;
            }
        }
        return std::sqrt(eTop / (4096.0 * 4.0));
    };
    double topSurface = measureTopRms(-2.0f);
    double topDeep = measureTopRms(-44.0f);
    check(topSurface > topDeep * 2.5, "Atmos overhead surface waves surge near surface vs seabed");

    // 5. Verify stereo binaural render has finite, non-silent, non-clipping output
    std::vector<float> stOut(4096 * 2, 0.0f);
    ListenerState s0;
    s0.posX = 10.0f; s0.posY = -20.0f; s0.posZ = 7.0f;
    engine.updateListener(s0);
    engine.setMode(AudioMode::Binaural714);
    for (int k = 0; k < 10; ++k) engine.renderStereo(stOut.data(), 4096);
    double eSt = 0.0;
    for (float v : stOut) {
        check(std::isfinite(v) && std::fabs(v) <= 1.0f, "stereo sample valid & limited");
        eSt += v * v;
    }
    check(std::sqrt(eSt / stOut.size()) > 0.02, "stereo output non-silent");
    std::printf("[PASS] SpatialAtmos 7.1.4 + HRTF (topSurf=%.3f > topDeep=%.3f, stRMS=%.3f)\n",
                topSurface, topDeep, std::sqrt(eSt / stOut.size()));
}

int main() {
    testWorld();
    testSpatialAtmosAudio();
    std::printf("ALL HOST C++20 TESTS PASSED\n");
    return 0;
}
