#pragma once

#include "abyssal_math.h"
#include <array>
#include <cstdint>
#include <vector>

namespace abyssal {

// Exact world landmark definitions shared by Renderer & Spatial Atmos Audio Engine
constexpr std::array<float, 2> kPurpleCenter = {6.0f, 84.0f};
constexpr Vec3 kShipwreckPos = {59.5f, -23.0f, 6.0f};
constexpr Vec3 kWhaleFlukePos = {-5.0f, -43.0f, -4.0f};

struct Pose6 {
    float x, y, z, tx, ty, tz;
};

struct CellGroup {
    std::vector<float> data;       // packed instances (12 floats each)
    std::vector<uint32_t> start;   // kCells*kCells + 1
    std::vector<float> lo;         // kCells*kCells
    std::vector<float> hi;         // kCells*kCells
    uint32_t count = 0;
};

struct LeafGroup {
    std::vector<uint8_t> buf;      // packed instances (36 bytes each: 8 floats + 4 unorm8)
    std::vector<uint32_t> start;   // kCells*kCells + 1
    std::vector<float> lo;         // kCells*kCells
    std::vector<float> hi;         // kCells*kCells
    uint32_t count = 0;
};

struct TerrainData {
    std::vector<uint8_t> vb;
    std::vector<uint32_t> ib;
    std::vector<uint32_t> start;   // kCells*kCells + 1 (in quads)
    std::vector<float> lo;
    std::vector<float> hi;
    uint32_t nv = 0;
    // Temporary generation arrays (cleared after makeWorld)
    std::vector<float> wp;
    std::vector<float> wn;
};

struct CollisionGrid {
    std::vector<uint16_t> ci;      // kCN * kCN * (kNY/4)
    std::vector<int8_t> cg;        // 64 * numBricks

    float sampleVoxel(int x, int y, int z) const;
    float signedDist(float wx, float wy, float wz) const;
    void collide(float& cx, float& cy, float& cz,
                 float& vx, float& vy, float& vz,
                 float mx, float my, float mz, float radius = 0.5f) const;
};

struct MantaDef {
    float cx, cy, cz, radius;
    float phase, speed, size, seed;

    Vec3 positionAt(float t) const {
        float ta = t * speed + phase;
        return {
            cx + radius * std::cos(ta),
            cy + 2.5f * std::sin(2.0f * ta + seed),
            cz + radius * 0.75f * std::sin(ta),
        };
    }
};

struct SpongeGarden {
    float x, z, radius, weight;
};

struct WorldConstants {
    uint32_t nMesas, nArches, nHoles, nClears;
    std::vector<float> primBuffer;
};

struct WorldData {
    TerrainData terrain;
    CollisionGrid collision;
    std::vector<BuiltMesh> meshes;   // 26 meshes (0..25 matching main.js)
    std::vector<std::array<uint32_t, 2>> solidRanges; // 12 ranges [firstInstance, count]
    std::vector<float> solidData;    // (nSolid + 1) * 12 floats
    uint32_t nSolid = 0;

    std::array<CellGroup, kNChunk> chunks;
    std::array<CellGroup, 6> props;
    LeafGroup big;
    LeafGroup bigF;
    LeafGroup small;

    std::vector<float> glints;       // 8 floats per glint
    std::vector<float> bubbles;      // 8 floats per bubble
    std::vector<float> fish;         // 8 floats per fish
    std::vector<float> mantas;       // 8 floats per manta
    std::vector<float> snow;         // 4 floats per snow particle

    std::vector<uint8_t> volD;       // (kNX/2)*(kNY/2)*(kNZ/2)*2 (RG8)
    std::vector<uint8_t> gm;         // 512*512*4 (RGBA8)

    std::array<Pose6, 6> poses;      // Adjusted with gy() floor heights
    std::vector<Vec3> flyPts;
    std::vector<float> flyData;      // FLYN * 6
    std::vector<float> flyLUT;       // LUTN + 1
    std::vector<Vec3> vents;         // World coordinates of bubble vents (for Spatial Atmos audio!)
    std::vector<MantaDef> mantaDefs; // Manta orbit definitions (for Spatial Atmos audio!)
    std::vector<SpongeGarden> gardens;

    uint32_t glintsCount = 0;
    uint32_t bubblesCount = 0;
    uint32_t fishCount = 0;
    uint32_t mantasCount = 0;
    uint32_t snowCount = 0;

    uint32_t nGlints() const { return glintsCount ? glintsCount : static_cast<uint32_t>(glints.size() / 8); }
    uint32_t nBubbles() const { return bubblesCount ? bubblesCount : static_cast<uint32_t>(bubbles.size() / 8); }
    uint32_t nFish() const { return fishCount ? fishCount : static_cast<uint32_t>(fish.size() / 8); }
    uint32_t nMantas() const { return mantasCount ? mantasCount : static_cast<uint32_t>(mantas.size() / 8); }
    uint32_t nSnow() const { return snowCount ? snowCount : static_cast<uint32_t>(snow.size() / 4); }
    void releaseTransientCpu();
};

WorldConstants getWorldConstants();
void computeCameraTour(std::array<Pose6, 6>& poses, std::vector<float>& flyData,
                       std::vector<float>& flyLUT, std::vector<Vec3>& flyPts);
Pose6 evalFlyTour(float tSeconds, const std::vector<float>& flyData, const std::vector<float>& flyLUT);

// Removes floating rock noise specks unconnected to the seabed (matching main.js)
void pruneFloatingRock(std::vector<float>& D);

// Builds collision bricks + terrain mesh + world instances + procedural meshes
WorldData buildWorld(std::vector<float>& D, int qualityLevel,
                     const std::function<void(float, const char*)>& progressCb = nullptr);

// Pure CPU fallback density generator (small subset or full test grid) for host unit tests
std::vector<float> buildProceduralMesasTestField(int nx = kNX, int ny = kNY, int nz = kNZ);

// Individual mesh builders exposed for host testing
BuiltMesh buildMeshChunk(int sd, int sub, bool det, int qualityLevel);
BuiltMesh buildMeshCoral(int fan, bool lo);
BuiltMesh buildMeshFluke();
BuiltMesh buildMeshShip();
BuiltMesh buildMeshManta();
BuiltMesh buildMeshFish();

} // namespace abyssal
