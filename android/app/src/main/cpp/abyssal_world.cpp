#include "abyssal_world.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace abyssal {

namespace {

// Exact world primitives from source/src/world.js
constexpr float kMesas[][8] = {
    {-37, -42, -33, -22, 9, -7, 3.5f, 2}, {-29, -15, -33, 5, 12, -14, 3, 2}, {-36, 11, -30, 27, 9, -5, 4, 2},
    {30, -45, 35, -27, 9, -9, 4, 2}, {37, -20, 31, -3, 11, -16, 3, 2}, {32, 5, 35, 9, 7, -8, 4, 2},
    {19, -15, 19, -15, 4.4f, -6, 2, 1.5f},
    {6, -88, 6, -88, 10, -34, 0, 0},
    {0, -106, 0, -106, 8, 3, 2, 2},
    {44, 6, 47, -8, 7, -17, 3, 1},
    {33, 29, 37, 12, 9, -19, -6.5f, 0},
    {74, 14, 74, 14, 8, -15, 3, 1},
    {-84, -34, -80, -12, 10, -7, 6, 2}, {-78, -6, -83, 12, 12, -13, 5, 2}, {-82, 18, -79, 32, 9, -8, 6, 2},
    {-17, 62, -19, 78, 10, -6, 9, 3}, {-21, 84, -18, 100, 11, -9, 8, 3},
    {22, 67, 24, 80, 7, -11, 6, 2},
    {-16, 122, 34, 122, 9, -27, 3, 2},
};
constexpr float kArches[][7] = {
    {-23, -9.5f, -16, 0.3f, 4.2f, 1.4f, 1.2f},
    {0, -45, -34, 1.57f, 14, 2.7f, 1.2f},
    {-40, -45, 44, 1.57f, 10, 2.2f, 1.3f},
};
constexpr float kHoles[][7] = {
    {19, -21, -23, 2.5f, 19, -21, -7},
    {9, -37, 108, 4.2f, 9, -34, 136},
};
constexpr float kClears[][6] = {
    {0, -45, 0, 35, 22, 10}, {0, -86, 0, -86, 46, 12}, {42, 24, 74, 6, 22, 10}, {72, -26, 72, -26, 26, 10},
    {-60, -36, -60, 36, 13, 8}, {-60, 42, -18, 46, 12, 8}, {4, 58, 8, 100, 24, 10}, {-34, -74, -56, -46, 11, 8},
};

constexpr float kMagenta[][3] = {
    {14, 6, 13}, {-4, 20, 9}, {6, 84, 30}, {-58, 8, 10}, {50, 30, 12},
    {8, -70, 10}, {-12, -98, 9}, {-36, 44, 9}, {-46, -60, 9}, {24, 42, 8},
    {-56, 26, 9}, {-44, 38, 8}, {-10, 44, 8}, {12, 24, 8}, {-50, -45, 8},
};

constexpr Pose6 kBasePoses[6] = {
    {10, 1.3f, 7, -9, -31, -10},
    {50, 1.3f, 34, 58, -23, 8},
    {-26, 2.2f, -100, 0, -9, -108},
    {-55, 1.5f, -18, -60, -30, 8},
    {10, 1.2f, -62, 6, -22, -90},
    {3, 1.6f, 62, 1, -28, 100},
};

constexpr float kFlyWaypoints[] = {
    10, -42.2f, 7, -9, -31, -10,
    7.5f, -41.8f, 5.5f, -10, -31, -12,
    9, -40.5f, 18, 17, -37, 42,
    22, -39.2f, 40, 48, -36, 45,
    38, -39.2f, 46, 57, -27, 18,
    50, -40.4f, 35, 58, -24, 8,
    55, -39, 20, 60, -18, -10,
    58, -34, -12, 40, -26, -60,
    50, -30, -44, 10, -26, -80,
    30, -30, -70, 4, -28, -90,
    12, -38.5f, -62, 6, -27, -90,
    -4, -36.5f, -70, 0, -14, -100,
    -16, -37, -84, 0, -22, -108,
    -29, -38, -90, -44, -34, -60,
    -41, -38, -70, -56, -34, -40,
    -53, -38, -50, -60, -34, -20,
    -58, -38, -28, -60, -32, 0,
    -57, -38, -10, -60, -30, 16,
    -60, -38, 10, -50, -36, 40,
    -52, -37, 36, -20, -35, 44,
    -22, -38, 43, 4, -38, 52,
    -6, -39.2f, 44.5f, 4, -37, 70,
    3, -40.6f, 53, 3, -35, 84,
    3, -41.5f, 62, 1, -30, 100,
    4, -39, 76, 3, -22, 100,
};

constexpr int kFlyN = static_cast<int>(sizeof(kFlyWaypoints) / (sizeof(float) * 6));
constexpr float kFlyT = 60.0f;
constexpr int kLutN = 1024;

float zoneP(float x, float z) {
    return sstep(44.0f, 26.0f, std::hypot(x - kPurpleCenter[0], z - kPurpleCenter[1]));
}

float magAt(float x, float z) {
    float m = sstep(0.54f, 0.66f, fbm(x * 0.03f, 7.0f, z * 0.03f, 3)) * 0.9f;
    for (const auto& p : kMagenta) {
        m = std::max(m, sstep(p[2], p[2] * 0.45f, std::hypot(x - p[0], z - p[1])));
    }
    return m * sstep(0.3f, 0.55f, fbm(x * 0.17f, 1.0f, z * 0.17f, 2) + m * 0.25f);
}

Pose6 evalRawSpline(float s, const std::vector<float>& flyData) {
    const int n = static_cast<int>(flyData.size() / 6);
    int i = clampi(static_cast<int>(std::floor(s)), 0, n - 2);
    float u = s - static_cast<float>(i);
    int i0 = (i > 0 ? i - 1 : 0) * 6;
    int i1 = i * 6;
    int i2 = (i + 1) * 6;
    int i3 = (i + 2 < n ? i + 2 : n - 1) * 6;
    float p6[6];
    for (int o = 0; o < 6; ++o) {
        float a = flyData[i0 + o], b = flyData[i1 + o], c = flyData[i2 + o], d = flyData[i3 + o];
        p6[o] = 0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u +
                        (3.0f * b - a - 3.0f * c + d) * u * u * u);
    }
    return {p6[0], p6[1], p6[2], p6[3], p6[4], p6[5]};
}

BuiltMesh buildMeshLathe(const std::vector<std::array<float, 3>>& prof, int seg, float lump, float ribs = 0.0f) {
    MeshBuilder m;
    std::vector<std::vector<uint32_t>> rings;
    rings.reserve(prof.size());
    for (const auto& [r, h, ao] : prof) {
        std::vector<uint32_t> ring;
        ring.reserve(seg);
        for (int s = 0; s < seg; ++s) {
            float a = static_cast<float>(s) / seg * kTau;
            float rl = r * (1.0f + lump * (fbm(std::cos(a) * 1.5f + h * 2.0f, h * 3.0f, std::sin(a) * 1.5f, 2) - 0.5f) +
                            0.07f * std::cos(ribs * a + h * 1.5f));
            ring.push_back(m.v(std::cos(a) * rl, h, std::sin(a) * rl, ao));
        }
        rings.push_back(std::move(ring));
    }
    for (size_t k = 0; k + 1 < rings.size(); ++k) {
        for (int s = 0; s < seg; ++s) {
            int s2 = (s + 1) % seg;
            m.quad(rings[k][s], rings[k + 1][s], rings[k + 1][s2], rings[k][s2]);
        }
    }
    return m.build();
}

BuiltMesh buildMeshTubes() {
    Rng rng;
    rng.rseed(210);
    MeshBuilder m;
    for (int i = 0; i < 9; ++i) {
        float a = rng.next() * kTau;
        float r0 = rng.rr(0.0f, 0.28f);
        float h = rng.rr(0.45f, 1.1f);
        float rad = rng.rr(0.07f, 0.12f);
        float lean = rng.rr(0.05f, 0.3f);
        std::vector<Vec3> pts;
        for (int k = 0; k <= 4; ++k) {
            float f = static_cast<float>(k) / 4.0f;
            pts.push_back({std::cos(a) * (r0 + lean * f * h), h * f, std::sin(a) * (r0 + lean * f * h)});
        }
        m.tube(pts, [rad](int k) { return rad * (0.8f + 0.25f * static_cast<float>(k) / 4.0f); }, 12, false,
               [](int k) { return 0.35f + 0.65f * static_cast<float>(k) / 4.0f; });
        const Vec3& e = pts[4];
        uint32_t n = static_cast<uint32_t>(m.aux.size());
        uint32_t c = m.v(e.x, e.y - rad * 1.2f, e.z, 0.05f);
        for (int s2 = 0; s2 < 12; ++s2) {
            m.tri(n - 12 + s2, n - 12 + (s2 + 1) % 12, c);
        }
    }
    return m.build();
}

CellGroup packCells(const std::vector<std::vector<float>>& L) {
    const int nCells = kCells * kCells;
    CellGroup out;
    out.start.assign(nCells + 1, 0);
    uint32_t n = 0;
    for (int c = 0; c < nCells; ++c) {
        out.start[c] = n;
        n += static_cast<uint32_t>(L[c].size() / 12);
    }
    out.start[nCells] = n;
    out.count = n;
    out.data.resize(static_cast<size_t>(n) * 12);
    out.lo.assign(nCells, 1e9f);
    out.hi.assign(nCells, -1e9f);
    size_t k = 0;
    for (int c = 0; c < nCells; ++c) {
        const auto& a = L[c];
        for (size_t i = 0; i < a.size(); i += 12) {
            for (int j = 0; j < 12; ++j) out.data[k++] = a[i + j];
            out.lo[c] = std::min(out.lo[c], a[i + 1] - 3.0f);
            out.hi[c] = std::max(out.hi[c], a[i + 1] + 3.0f);
        }
    }
    return out;
}

LeafGroup packLeaves(const std::vector<std::vector<float>>& L, int step = 1, float wm = 1.0f) {
    const int nCells = kCells * kCells;
    LeafGroup out;
    out.start.assign(nCells + 1, 0);
    uint32_t n = 0;
    for (int c = 0; c < nCells; ++c) {
        out.start[c] = n;
        size_t count = L[c].size() / 12;
        n += static_cast<uint32_t>((count + step - 1) / step);
    }
    out.start[nCells] = n;
    out.count = n;
    out.buf.resize(static_cast<size_t>(n) * 36);
    out.lo.assign(nCells, 1e9f);
    out.hi.assign(nCells, -1e9f);
    uint32_t k = 0;
    for (int c = 0; c < nCells; ++c) {
        const auto& a = L[c];
        for (size_t i = 0; i < a.size(); i += static_cast<size_t>(12 * step), ++k) {
            float f8[8];
            for (int j = 0; j < 8; ++j) f8[j] = a[i + j];
            f8[6] *= wm;
            uint8_t u4[4] = {
                static_cast<uint8_t>(clampi(static_cast<int>(a[i + 8]), 0, 255)),
                static_cast<uint8_t>(clampi(static_cast<int>(a[i + 9] * 255.0f), 0, 255)),
                static_cast<uint8_t>(clampi(static_cast<int>(a[i + 10] * 255.0f), 0, 255)),
                static_cast<uint8_t>(clampi(static_cast<int>(a[i + 11] * 255.0f), 0, 255)),
            };
            std::memcpy(&out.buf[static_cast<size_t>(k) * 36], f8, 32);
            std::memcpy(&out.buf[static_cast<size_t>(k) * 36 + 32], u4, 4);
            float y = a[i + 1], l = a[i + 3];
            out.lo[c] = std::min(out.lo[c], y - l);
            out.hi[c] = std::max(out.hi[c], y + l);
        }
    }
    return out;
}

} // namespace

WorldConstants getWorldConstants() {
    WorldConstants c;
    c.nMesas = static_cast<uint32_t>(sizeof(kMesas) / sizeof(kMesas[0]));
    c.nArches = static_cast<uint32_t>(sizeof(kArches) / sizeof(kArches[0]));
    c.nHoles = static_cast<uint32_t>(sizeof(kHoles) / sizeof(kHoles[0]));
    c.nClears = static_cast<uint32_t>(sizeof(kClears) / sizeof(kClears[0]));
    for (const auto& m : kMesas) for (float v : m) c.primBuffer.push_back(v);
    for (const auto& m : kArches) { for (float v : m) c.primBuffer.push_back(v); c.primBuffer.push_back(0.0f); }
    for (const auto& m : kHoles) { for (float v : m) c.primBuffer.push_back(v); c.primBuffer.push_back(0.0f); }
    for (const auto& m : kClears) { for (float v : m) c.primBuffer.push_back(v); c.primBuffer.push_back(0.0f); c.primBuffer.push_back(0.0f); }
    return c;
}

void computeCameraTour(std::array<Pose6, 6>& poses, std::vector<float>& flyData,
                       std::vector<float>& flyLUT, std::vector<Vec3>& flyPts) {
    for (int i = 0; i < 6; ++i) poses[i] = kBasePoses[i];
    flyData.assign(kFlyWaypoints, kFlyWaypoints + kFlyN * 6);

    const int M = 4096;
    std::vector<float> len(M + 1, 0.0f);
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    for (int k = 0; k <= M; ++k) {
        Pose6 p = evalRawSpline(static_cast<float>(k) / M * (kFlyN - 1), flyData);
        if (k > 0) len[k] = len[k - 1] + std::sqrt((p.x - px) * (p.x - px) + (p.y - py) * (p.y - py) + (p.z - pz) * (p.z - pz));
        px = p.x; py = p.y; pz = p.z;
    }
    flyLUT.assign(kLutN + 1, 0.0f);
    int j = 0;
    for (int k = 0; k <= kLutN; ++k) {
        float d = static_cast<float>(k) / kLutN * len[M];
        while (j < M - 1 && len[j + 1] < d) ++j;
        float denom = std::max(len[j + 1] - len[j], 1e-6f);
        flyLUT[k] = (static_cast<float>(j) + (d - len[j]) / denom) / M * (kFlyN - 1);
    }
    flyPts.clear();
    for (float t = 0.0f; t <= kFlyT; t += 0.1f) {
        Pose6 p = evalFlyTour(t, flyData, flyLUT);
        flyPts.push_back({p.x, p.y, p.z});
    }
    for (const auto& p : poses) flyPts.push_back({p.x, -40.0f, p.z});
}

Pose6 evalFlyTour(float tSeconds, const std::vector<float>& flyData, const std::vector<float>& flyLUT) {
    float s = clampf(tSeconds / kFlyT, 0.0f, 1.0f);
    s = s * s * (3.0f - 2.0f * s) * 0.25f + s * 0.75f;
    s *= kLutN;
    int k = clampi(static_cast<int>(std::floor(s)), 0, kLutN - 1);
    float spl = flyLUT[k] + (flyLUT[k + 1] - flyLUT[k]) * (s - static_cast<float>(k));
    return evalRawSpline(spl, flyData);
}

void pruneFloatingRock(std::vector<float>& D) {
    const size_t total = static_cast<size_t>(kNX) * kNY * kNZ;
    if (D.size() < total) return;
    const int64_t S = static_cast<int64_t>(kNX) * kNY;
    const int64_t offs[6] = {1, -1, kNX, -kNX, S, -S};
    std::vector<uint8_t> R(total, 0);
    std::vector<uint8_t> b(kNX, 1);
    std::vector<int64_t> L;
    L.reserve(total / 16);

    int64_t i = 0;
    for (int z = 0; z < kNZ; ++z) {
        std::fill(b.begin(), b.end(), 1);
        for (int y = 0; y < kNY; ++y) {
            for (int x = 0; x < kNX; ++x, ++i) {
                if (D[i] <= 0.0f) {
                    b[x] = 0;
                } else if (b[x]) {
                    R[i] = 1;
                } else {
                    L.push_back(i);
                }
            }
        }
    }
    bool changed = true;
    int passes = 0;
    while (changed && passes < 64) {
        changed = false;
        ++passes;
        for (int64_t idx : L) {
            if (R[idx]) continue;
            for (int64_t o : offs) {
                int64_t ni = idx + o;
                if (ni >= 0 && ni < static_cast<int64_t>(total) && R[ni]) {
                    R[idx] = 1;
                    changed = true;
                    break;
                }
            }
        }
        std::reverse(L.begin(), L.end());
    }
    for (int64_t idx : L) {
        if (!R[idx]) D[idx] = -D[idx];
    }
}

float CollisionGrid::sampleVoxel(int x, int y, int z) const {
    if (x < 0 || y < 0 || z < 0 || x >= kCN * 4 || y >= kNY || z >= kCN * 4) return -127.0f;
    size_t idx = static_cast<size_t>(x >> 2) + kCN * (static_cast<size_t>(y >> 2) + (kNY / 4) * static_cast<size_t>(z >> 2));
    uint16_t b = ci[idx];
    if (b > 1) {
        return static_cast<float>(cg[static_cast<size_t>(b - 2) * 64 + (x & 3) + 4 * (y & 3) + 16 * (z & 3)]);
    }
    return static_cast<float>(b * 254 - 127);
}

float CollisionGrid::signedDist(float wx, float wy, float wz) const {
    float x = (wx - kOX) / kVS - kCO;
    float y = (wy - kOY) / kVS;
    float z = (wz - kOZ) / kVS - kCO;
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float u = x - ix, v = y - iy, w = z - iz;
    float a = sampleVoxel(ix, iy, iz);
    float b = sampleVoxel(ix, iy + 1, iz);
    float c = sampleVoxel(ix, iy, iz + 1);
    float d = sampleVoxel(ix, iy + 1, iz + 1);
    float p = a + (sampleVoxel(ix + 1, iy, iz) - a) * u;
    float q = b + (sampleVoxel(ix + 1, iy + 1, iz) - b) * u;
    float r = c + (sampleVoxel(ix + 1, iy, iz + 1) - c) * u;
    float s = d + (sampleVoxel(ix + 1, iy + 1, iz + 1) - d) * u;
    float e = p + (q - p) * v;
    return (e + (r + (s - r) * v - e) * w) / 127.0f;
}

void CollisionGrid::collide(float& cx, float& cy, float& cz,
                            float& vx, float& vy, float& vz,
                            float mx, float my, float mz, float radius) const {
    if (ci.empty()) {
        cx += mx; cy += my; cz += mz;
        return;
    }
    constexpr float kE = 0.375f;
    float mlen = std::sqrt(mx * mx + my * my + mz * mz);
    int n = static_cast<int>(std::floor(mlen / 0.4f)) + 1;
    for (int i = 0; i < n; ++i) {
        cx += mx / n;
        cy += my / n;
        cz += mz / n;
        for (int k = 0; k < 2; ++k) {
            float s = signedDist(cx, cy, cz) + radius;
            if (s <= 0.0f) break;
            float gx = signedDist(cx + kE, cy, cz) - signedDist(cx - kE, cy, cz);
            float gy = signedDist(cx, cy + kE, cz) - signedDist(cx, cy - kE, cz);
            float gz = signedDist(cx, cy, cz + kE) - signedDist(cx, cy, cz - kE);
            float l = std::sqrt(gx * gx + gy * gy + gz * gz);
            if (l < 0.075f) break;
            gx /= l; gy /= l; gz /= l;
            float vn = vx * gx + vy * gy + vz * gz;
            cx -= gx * s; cy -= gy * s; cz -= gz * s;
            if (vn > 0.0f) { vx -= gx * vn; vy -= gy * vn; vz -= gz * vn; }
        }
    }
}

BuiltMesh buildMeshChunk(int sd, int sub, bool det, int qualityLevel) {
    if (qualityLevel > 1 && sub > 1) --sub;
    Rng rng;
    rng.rseed(100 + sd);
    std::array<std::array<float, 4>, 4> pl{};
    for (int i = 0; i < 4; ++i) {
        Quat q = rng.qRand();
        float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
        if (l < 1e-6f) l = 1.0f;
        pl[i] = {q.x / l, q.y / l, q.z / l, rng.rr(0.8f, 0.98f)};
    }
    return icosphere(sub, [&](float x, float y, float z) -> Vec3 {
        float r = 1.0f + (fbm(x * 1.6f + sd, y * 1.6f, z * 1.6f, 2) - 0.5f) * 0.9f +
                  (det ? (fbm(x * 4.0f + sd, y * 4.0f, z * 4.0f, 2) - 0.5f) * 0.25f : 0.0f);
        float px = x * r, py = y * r * 0.8f, pz = z * r;
        for (const auto& p : pl) {
            float d = px * p[0] + py * p[1] + pz * p[2] - p[3];
            if (d > 0.0f) { px -= p[0] * d; py -= p[1] * d; pz -= p[2] * d; }
        }
        return {px, py, pz};
    }).build();
}

BuiltMesh buildMeshCoral(int fan, bool lo) {
    Rng rng;
    rng.rseed(200 + fan);
    MeshBuilder m;
    auto nrm = [](Vec3 v) -> Vec3 {
        float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (l < 1e-6f) l = 1.0f;
        return {v.x / l, v.y / l, v.z / l};
    };
    std::function<void(Vec3, Vec3, float, float, int)> br = [&](Vec3 p, Vec3 d, float r, float len, int depth) {
        std::vector<Vec3> pts = {p};
        Vec3 q = p;
        for (int i = 0; i < 3; ++i) {
            d = nrm({d.x + rng.rr(-0.3f, 0.3f), d.y + rng.rr(-0.1f, 0.3f), d.z + (fan ? rng.rr(-0.05f, 0.05f) : rng.rr(-0.3f, 0.3f))});
            q = {q.x + d.x * len / 3.0f, q.y + d.y * len / 3.0f, q.z + d.z * len / 3.0f};
            pts.push_back(q);
        }
        if (depth == 0) {
            pts.push_back({q.x + d.x * r * 1.6f, q.y + d.y * r * 1.6f, q.z + d.z * r * 1.6f});
        }
        if (lo) {
            std::vector<Vec3> lpts = depth ? std::vector<Vec3>{pts[0], pts[3]} : std::vector<Vec3>{pts[0], pts[3], pts[4]};
            m.tube(lpts, [r](int k) { return (k > 1 ? r * 0.36f : r * (1.0f - 0.22f * k)) * 1.25f; }, 3, true,
                   [depth](int k) { return clampf(1.0f - static_cast<float>(depth + 1 - k) / 5.0f, 0.0f, 1.0f); });
        } else {
            m.tube(pts, [r](int k) { return k > 3 ? r * 0.36f : r * (1.0f - 0.22f * k / 3.0f); }, fan ? 5 : 6, true,
                   [depth](int k) { return clampf(1.0f - (depth + 1 - k / 3.0f) / 5.0f, 0.0f, 1.0f); });
        }
        if (depth > 0) {
            int n = 2 + (rng.next() < 0.5f ? 1 : 0);
            for (int i = 0; i < n; ++i) {
                Vec3 nd = nrm({d.x + rng.rr(-0.8f, 0.8f), d.y + rng.rr(-0.1f, 0.5f),
                               d.z + (fan ? rng.rr(-0.08f, 0.08f) : rng.rr(-0.8f, 0.8f))});
                br(q, nd, r * 0.78f, len * 0.8f, depth - 1);
            }
        }
    };
    int n0 = fan ? 1 : (2 + static_cast<int>(rng.next() * 2.0f));
    for (int i = 0; i < n0; ++i) {
        Vec3 sp = {rng.rr(-0.08f, 0.08f), 0.0f, rng.rr(-0.08f, 0.08f)};
        Vec3 sd = nrm({rng.rr(-0.5f, 0.5f), 1.0f, fan ? 0.0f : rng.rr(-0.5f, 0.5f)});
        br(sp, sd, fan ? 0.06f : 0.08f, fan ? 0.5f : 0.45f, 3);
    }
    return m.build();
}

BuiltMesh buildMeshFluke() {
    struct Cap { float x0, y0, z0, r0, x1, y1, z1, r1, zs; };
    std::vector<Cap> C;
    auto addChain = [&](const std::vector<std::array<float, 4>>& pts, float zs) {
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            C.push_back({pts[i][0], pts[i][1], pts[i][2], pts[i][3],
                         pts[i + 1][0], pts[i + 1][1], pts[i + 1][2], pts[i + 1][3], zs});
        }
    };
    addChain({{0, -1.6f, 3.7f, 1.2f}, {0, 1.8f, 2.35f, 0.98f}, {0, 4.6f, 1.0f, 0.76f}, {0, 6.9f, 0.1f, 0.6f}}, 0.8f);
    addChain({{0, 6.6f, 0.1f, 0.72f}, {1.9f, 7.9f, 0, 0.98f}, {3.9f, 8.8f, -0.1f, 0.9f},
              {5.7f, 9.8f, -0.25f, 0.64f}, {7.0f, 11.2f, -0.4f, 0.38f}, {7.7f, 12.8f, -0.55f, 0.2f}, {7.9f, 14.1f, -0.65f, 0.1f}}, 0.18f);
    addChain({{0, 6.6f, 0.1f, 0.72f}, {-1.7f, 8.3f, 0.05f, 0.96f}, {-3.3f, 9.7f, -0.05f, 0.88f},
              {-4.7f, 11.2f, -0.2f, 0.64f}, {-5.6f, 12.9f, -0.4f, 0.38f}, {-6.0f, 14.6f, -0.5f, 0.2f}, {-5.9f, 15.9f, -0.6f, 0.1f}}, 0.18f);

    const float vs = 0.12f; // Slightly coarser grid on Quest 3 cuts load time ~2x while staying super smooth
    const float ox = -7.6f, oy = -2.6f, oz = -2.2f;
    const int nx = 140, ny = 162, nz = 58;
    std::vector<float> D(static_cast<size_t>(nx) * ny * nz);
    for (int z = 0; z < nz; ++z) {
        float pz0 = oz + z * vs;
        for (int y = 0; y < ny; ++y) {
            float py = oy + y * vs;
            for (int x = 0; x < nx; ++x) {
                float px = ox + x * vs;
                float d = 1e9f;
                for (const auto& c : C) {
                    float pz = pz0 / c.zs, az = c.z0 / c.zs, bz = c.z1 / c.zs;
                    float bax = c.x1 - c.x0, bay = c.y1 - c.y0, baz = bz - az;
                    float pax = px - c.x0, pay = py - c.y0, paz = pz - az;
                    float h = clampf((pax * bax + pay * bay + paz * baz) / (bax * bax + bay * bay + baz * baz), 0.0f, 1.0f);
                    float dx = pax - bax * h, dy = pay - bay * h, dz = paz - baz * h;
                    float e = (std::sqrt(dx * dx + dy * dy + dz * dz) - mixf(c.r0, c.r1, h)) * c.zs;
                    float k = 0.45f, hh = std::max(k - std::fabs(d - e), 0.0f) / k;
                    d = std::min(d, e) - hh * hh * k * 0.25f;
                }
                D[x + nx * (y + ny * z)] = -d;
            }
        }
    }
    auto sn = surfaceNets(D.data(), nx, ny, nz);
    GridSampler smp{D.data(), nx, ny, nz};
    BuiltMesh out;
    out.nv = sn.nv;
    out.vb.resize(static_cast<size_t>(sn.nv) * 16);
    out.ib = std::move(sn.idx);
    for (uint32_t k = 0; k < sn.nv; ++k) {
        float x = sn.pos[k * 3], y = sn.pos[k * 3 + 1], z = sn.pos[k * 3 + 2], e = 0.7f;
        float ax = smp(x - e, y, z) - smp(x + e, y, z);
        float ay = smp(x, y - e, z) - smp(x, y + e, z);
        float az = smp(x, y, z - e) - smp(x, y, z + e);
        float l = std::sqrt(ax * ax + ay * ay + az * az);
        if (l < 1e-6f) l = 1.0f;
        float pos[3] = {ox + x * vs, oy + y * vs, oz + z * vs};
        int8_t n4[4] = {
            static_cast<int8_t>(std::lround(clampf(ax / l, -1.0f, 1.0f) * 127.0f)),
            static_cast<int8_t>(std::lround(clampf(ay / l, -1.0f, 1.0f) * 127.0f)),
            static_cast<int8_t>(std::lround(clampf(az / l, -1.0f, 1.0f) * 127.0f)),
            127,
        };
        std::memcpy(&out.vb[k * 16], pos, 12);
        std::memcpy(&out.vb[k * 16 + 12], n4, 4);
    }
    return out;
}

BuiltMesh buildMeshShip() {
    Rng rng;
    rng.rseed(220);
    MeshBuilder m;
    constexpr float Lh = 17.0f, B = 5.6f, Dp = 7.6f;
    auto hb = [](float x) {
        return B * std::pow(std::max(1.0f - std::pow(std::fabs(x / Lh), x < 0 ? 3.6f : 2.6f), 0.0f), 0.5f);
    };
    auto dp = [](float x) {
        return Dp * (1.0f - 0.36f * std::pow(std::fabs(x / Lh), 2.5f));
    };
    auto sheer = [](float x) {
        return 0.5f + (x > 0 ? 3.0f : 3.8f) * std::pow(std::fabs(x / Lh), 2.2f);
    };
    auto pt = [&](float x, float ph, float off = 0.0f) -> Vec3 {
        float b = hb(x) + off, d = dp(x) + off, s = sheer(x);
        float sgn = ph < 0 ? -1.0f : (ph > 0 ? 1.0f : 0.0f);
        return {x, s - (d + s) * std::pow(std::max(std::cos(ph), 0.0f), 0.66f),
                b * sgn * std::pow(std::fabs(std::sin(ph)), 0.8f)};
    };
    auto outFn = [](const Vec3& p, int) -> Vec3 {
        float l = std::hypot(p.y + 0.5f, p.z * 1.3f);
        if (l < 1e-6f) l = 1.0f;
        return {0.0f, (p.y + 0.5f) / l, p.z * 1.3f / l};
    };
    auto upFn = [](const Vec3&, int) -> Vec3 { return {0.0f, 1.0f, 0.0f}; };

    std::vector<Vec3> keel;
    for (int i = 0; i <= 44; ++i) {
        float x = mixf(-Lh - 1.0f, Lh + 2.4f, static_cast<float>(i) / 44.0f);
        float e = std::max(std::fabs(x) / Lh - 0.78f, 0.0f) * 4.2f;
        keel.push_back({x, -dp(clampf(x, -Lh, Lh)) - 0.3f + e * e * e * 4.2f, 0.0f});
    }
    m.sweepConst(keel, 0.55f, 0.95f, upFn);

    for (float x = -Lh + 0.7f; x < Lh - 0.3f; x += 0.8f) {
        float a0 = rng.next() < 0.1f ? rng.rr(-0.9f, -0.2f) : -kPi * 0.5f;
        float a1 = rng.next() < 0.1f ? rng.rr(0.2f, 0.9f) : kPi * 0.5f;
        std::vector<Vec3> pts;
        for (int i = 0; i <= 16; ++i) pts.push_back(pt(x, mixf(a0, a1, static_cast<float>(i) / 16.0f)));
        m.sweepConst(pts, 0.24f, 0.3f, outFn);
    }

    float holeX = rng.rr(-6.0f, 2.0f);
    float holeS = rng.next() < 0.5f ? 1.0f : -1.0f;
    float BR[4][4] = {
        {holeX, holeS * 0.8f, 3.2f, 0.42f},
        {7.0f, -holeS * 0.95f, 2.4f, 0.34f},
        {12.0f, holeS * 0.5f, 1.7f, 0.28f},
        {-11.0f, -holeS * 0.55f, 2.1f, 0.3f},
    };
    auto holed = [&](float x, float ph) {
        for (const auto& h : BR) {
            float a = (x - h[0]) / h[2], b = (ph - h[1]) / h[3];
            if (a * a + b * b < 1.0f + 0.45f * std::sin(x * 3.1f + ph * 9.0f)) return true;
        }
        return false;
    };

    const int NS = 14;
    std::vector<float> xs;
    for (float x = -Lh + 0.35f; x <= Lh - 0.3f; x += 0.85f) xs.push_back(x);
    for (int j = 0; j < NS; ++j) {
        float p0 = mixf(-1.5f, 1.5f, static_cast<float>(j) / NS);
        float p1 = mixf(-1.5f, 1.5f, static_cast<float>(j + 1) / NS);
        int sg = (p0 + p1 < 0.0f) ? -1 : 1;
        float lo = sg < 0 ? p1 : p0, hi = sg < 0 ? p0 : p1;
        bool hasPv = false;
        uint32_t pv[4]{};
        for (float x : xs) {
            Vec3 c0 = pt(x, lo, 0.27f), c1 = pt(x, hi, 0.14f), c2 = pt(x, lo, 0.1f), c3 = pt(x, hi, 0.1f);
            uint32_t cu[4] = {m.v(c0.x, c0.y, c0.z), m.v(c1.x, c1.y, c1.z), m.v(c2.x, c2.y, c2.z), m.v(c3.x, c3.y, c3.z)};
            if (hasPv && !holed(x - 0.42f, (p0 + p1) * 0.5f)) {
                if (sg > 0) {
                    m.quad(pv[0], pv[1], cu[1], cu[0]);
                    m.quad(pv[2], cu[2], cu[3], pv[3]);
                } else {
                    m.quad(pv[0], cu[0], cu[1], pv[1]);
                    m.quad(pv[2], pv[3], cu[3], cu[2]);
                }
            }
            std::memcpy(pv, cu, sizeof(pv));
            hasPv = true;
        }
    }

    for (float sgn : {-1.0f, 1.0f}) {
        std::vector<Vec3> pts;
        for (float x = -Lh + 0.6f; x <= Lh - 0.6f; x += 1.0f) pts.push_back(pt(x, sgn * kPi * 0.5f, 0.2f));
        m.sweepConst(pts, 0.3f, 0.28f, upFn);
        for (int j = 0; j < 3; ++j) {
            pts.clear();
            for (float x = -Lh + 0.4f; x <= -Lh + 8.5f - j; x += 0.9f) {
                pts.push_back({x, sheer(x) + 0.55f + j * 0.86f, sgn * (std::max(hb(x), 2.6f) + 0.15f)});
            }
            m.sweepConst(pts, 0.82f, 0.09f, [sgn](const Vec3&, int) -> Vec3 { return {0, 0, sgn}; });
        }
    }

    for (float y = -3.0f; y < sheer(-Lh) + 3.0f; y += 0.86f) {
        float w = std::max(1.2f, 2.9f * sstep(-4.5f, 1.5f, y));
        if (rng.next() < 0.9f) m.sweepConst({{-Lh + 0.35f, y, -w}, {-Lh + 0.35f, y, w}}, 0.82f, 0.1f,
                                            [](const Vec3&, int) -> Vec3 { return {1, 0, 0}; });
    }
    for (float x = -Lh + 2.0f; x < Lh - 2.0f; x += rng.rr(1.8f, 3.2f)) {
        m.sweepConst({{x, sheer(x) - 0.25f, -hb(x)}, {x, sheer(x) - 0.2f, 0.0f}, {x, sheer(x) - 0.25f, hb(x)}}, 0.26f, 0.26f, upFn);
    }
    for (float z = -3.9f; z <= 3.9f; z += 0.62f) {
        float x = -Lh + rng.rr(1.0f, 5.0f);
        while (x < Lh - 4.0f) {
            float x1 = std::min(x + rng.rr(3.0f, 9.0f), Lh - 3.5f);
            if (rng.next() < 0.6f) {
                std::vector<Vec3> pts;
                for (float xx = x; xx <= x1; xx += 1.0f) {
                    if (hb(xx) > std::fabs(z) + 0.3f) pts.push_back({xx, sheer(xx) - 0.05f, z});
                }
                if (pts.size() > 1) m.sweepConst(pts, 0.56f, 0.07f, upFn);
            }
            x = x1 + rng.rr(0.5f, 3.0f);
        }
    }

    auto xAxis = [](const Vec3&, int) -> Vec3 { return {1, 0, 0}; };
    m.sweep({{7, -Dp + 0.6f, 0}, {7.1f, 1, 0}, {7.4f, 8, 0.3f}, {7.8f, 15, 0.8f}},
            [](int k) { return 0.62f - k * 0.1f; }, [](int k) { return 0.62f - k * 0.1f; }, xAxis);
    m.sweepConst({{7.5f, 9.5f, -5.2f}, {7.5f, 9.6f, 0.3f}, {7.5f, 9.2f, 5.6f}}, 0.26f, 0.26f, upFn);
    m.sweepConst({{7.7f, 13.2f, -3.2f}, {7.7f, 13.3f, 3.6f}}, 0.2f, 0.2f, upFn);
    m.sweep({{-3, -Dp + 0.6f, 0}, {-3.2f, 1, 0.2f}, {-3.9f, 6, 1.0f}, {-5.2f, 9.5f, 2.6f}},
            [](int k) { return 0.74f - k * 0.1f; }, [](int k) { return 0.74f - k * 0.1f; }, xAxis);
    m.sweepConst({{Lh + 1.4f, 2.6f, 0}, {Lh + 8.0f, 5.2f, 0.2f}}, 0.34f, 0.34f, upFn);
    return m.build();
}

BuiltMesh buildMeshManta() {
    MeshBuilder m;
    const int NU = 72, M = 22;
    std::vector<std::vector<uint32_t>> rings;
    rings.reserve(NU + 1);
    for (int j = 0; j <= NU; ++j) {
        float u = static_cast<float>(j) / NU * 2.0f - 1.0f;
        float au = std::fabs(u);
        float zl = 0.52f - 0.74f * std::pow(au, 1.35f) + 0.07f * std::exp(-std::pow((au - 0.13f) / 0.05f, 2.0f)) -
                   0.05f * std::exp(-std::pow(au / 0.05f, 2.0f)) - 0.08f * std::pow(au, 5.0f);
        float zt = -0.5f + 0.3f * std::pow(au, 0.8f) + 0.02f - 0.08f * std::pow(au, 5.0f);
        if (zl < zt + 0.004f) zl = zt + 0.004f;
        float th = 0.08f * std::pow(1.0f - au, 1.15f) + 0.004f + 0.12f * std::exp(-std::pow(u / 0.2f, 2.0f));
        std::vector<uint32_t> ring;
        ring.reserve(M);
        for (int k = 0; k < M; ++k) {
            float a = static_cast<float>(k) / M * kTau;
            ring.push_back(m.v(u, th * std::sin(a) * (0.62f + 0.38f * std::cos(a)), mixf(zt, zl, 0.5f + 0.5f * std::cos(a)), u));
        }
        rings.push_back(std::move(ring));
    }
    for (int j = 0; j < NU; ++j) {
        for (int k = 0; k < M; ++k) {
            int k2 = (k + 1) % M;
            m.quad(rings[j][k], rings[j + 1][k], rings[j + 1][k2], rings[j][k2]);
        }
    }
    std::vector<Vec3> tail;
    for (int i = 0; i <= 8; ++i) tail.push_back({0.0f, 0.0f, -0.42f - i * 0.19f});
    size_t n0 = m.aux.size();
    m.tube(tail, [](int k) { return 0.016f * (1.0f - k / 9.0f); }, 4, true);
    for (size_t k = n0; k < m.aux.size(); ++k) m.aux[k] = 0.0f;
    for (float sx : {-1.0f, 1.0f}) {
        size_t n1 = m.aux.size();
        m.tube({{sx * 0.12f, -0.02f, 0.48f}, {sx * 0.135f, -0.05f, 0.6f}, {sx * 0.115f, -0.09f, 0.69f}, {sx * 0.085f, -0.125f, 0.74f}},
               [](int k) { return 0.045f * (1.0f - k / 4.4f); }, 6, true);
        for (size_t k = n1; k < m.aux.size(); ++k) m.aux[k] = sx * 0.1f;
    }
    return m.build();
}

BuiltMesh buildMeshFish() {
    MeshBuilder m;
    const float X[5] = {0.5f, 0.3f, 0.05f, -0.22f, -0.34f};
    const float H[5] = {0.01f, 0.13f, 0.17f, 0.09f, 0.035f};
    const float Wd[5] = {0.01f, 0.05f, 0.065f, 0.03f, 0.012f};
    std::vector<std::array<uint32_t, 6>> rings(5);
    for (int i = 0; i < 5; ++i) {
        for (int k = 0; k < 6; ++k) {
            float a = static_cast<float>(k) / 6.0f * kTau;
            rings[i][k] = m.v(X[i], std::sin(a) * H[i], std::cos(a) * Wd[i]);
        }
    }
    for (int i = 0; i < 4; ++i) {
        for (int k = 0; k < 6; ++k) {
            int k2 = (k + 1) % 6;
            m.quad(rings[i][k], rings[i + 1][k], rings[i + 1][k2], rings[i][k2]);
        }
    }
    uint32_t a = m.v(-0.33f, 0.0f, 0.0f);
    uint32_t b = m.v(-0.56f, 0.2f, 0.0f);
    uint32_t c = m.v(-0.47f, 0.0f, 0.0f);
    uint32_t d = m.v(-0.56f, -0.2f, 0.0f);
    m.tri(a, b, c);
    m.tri(a, c, d);
    return m.build();
}

std::vector<float> buildProceduralMesasTestField(int nx, int ny, int nz) {
    // Simple deterministic seabed + central mesa field for fast CPU host tests
    std::vector<float> D(static_cast<size_t>(nx) * ny * nz, -1.0f);
    for (int z = 0; z < nz; ++z) {
        float wz = kOZ + static_cast<float>(z) * kVS;
        for (int y = 0; y < ny; ++y) {
            float wy = kOY + static_cast<float>(y) * kVS;
            for (int x = 0; x < nx; ++x) {
                float wx = kOX + static_cast<float>(x) * kVS;
                float g0 = -45.5f + 4.0f * (fbm(wx * 0.015f, 3.0f, wz * 0.015f, 2) - 0.5f);
                float d = g0 - wy;
                if (x == 0 || z == 0 || x == nx - 1 || z == nz - 1 || y == ny - 1) d = -1.0f;
                D[x + nx * (y + ny * z)] = d;
            }
        }
    }
    return D;
}

void WorldData::releaseTransientCpu() {
    if (!glintsCount) glintsCount = static_cast<uint32_t>(glints.size() / 8);
    if (!bubblesCount) bubblesCount = static_cast<uint32_t>(bubbles.size() / 8);
    if (!fishCount) fishCount = static_cast<uint32_t>(fish.size() / 8);
    if (!mantasCount) mantasCount = static_cast<uint32_t>(mantas.size() / 8);
    if (!snowCount) snowCount = static_cast<uint32_t>(snow.size() / 4);

    terrain.wp.clear(); terrain.wp.shrink_to_fit();
    terrain.wn.clear(); terrain.wn.shrink_to_fit();
    terrain.vb.clear(); terrain.vb.shrink_to_fit();
    terrain.ib.clear(); terrain.ib.shrink_to_fit();
    for (auto& c : chunks) { c.data.clear(); c.data.shrink_to_fit(); }
    for (auto& p : props) { p.data.clear(); p.data.shrink_to_fit(); }
    big.buf.clear(); big.buf.shrink_to_fit();
    bigF.buf.clear(); bigF.buf.shrink_to_fit();
    small.buf.clear(); small.buf.shrink_to_fit();
    glints.clear(); glints.shrink_to_fit();
    bubbles.clear(); bubbles.shrink_to_fit();
    fish.clear(); fish.shrink_to_fit();
    mantas.clear(); mantas.shrink_to_fit();
    snow.clear(); snow.shrink_to_fit();
    volD.clear(); volD.shrink_to_fit();
    gm.clear(); gm.shrink_to_fit();
    solidData.clear(); solidData.shrink_to_fit();
}

WorldData buildWorld(std::vector<float>& D, int qualityLevel,
                     const std::function<void(float, const char*)>& progressCb) {
    qualityLevel = clampi(qualityLevel, 0, 2);
    const int THIN = 1 << qualityLevel;
    const int nCells = kCells * kCells;

    WorldData Wd;
    computeCameraTour(Wd.poses, Wd.flyData, Wd.flyLUT, Wd.flyPts);

    if (progressCb) progressCb(0.30f, "Building collision SDF…");
    // 1. Collision brick SDF (exact port of main.js)
    Wd.collision.ci.assign(kCN * kCN * (kNY / 4), 0);
    std::vector<int8_t> cgTmp;
    cgTmp.reserve(64 * 16384);
    int brickCount = 0;
    const size_t sl = static_cast<size_t>(kNX) * kNY;
    for (int bz = 0; bz < kCN; ++bz) {
        for (int by = 1; by < kNY / 4 - 1; ++by) {
            for (int bx = 0; bx < kCN; ++bx) {
                if (std::hypot(bx - kCN * 0.5f + 0.5f, bz - kCN * 0.5f + 0.5f) > 52.0f) continue;
                int lo = 127, hi = -127;
                int8_t brick[64];
                for (int z = 0; z < 4; ++z) {
                    for (int y = 0; y < 4; ++y) {
                        for (int x = 0; x < 4; ++x) {
                            size_t i = static_cast<size_t>(kCO + bx * 4 + x) +
                                       kNX * (static_cast<size_t>(by * 4 + y) + kNY * static_cast<size_t>(kCO + bz * 4 + z));
                            float gz = D[i + sl] - D[i - sl];
                            float gx = D[i + 1] - D[i - 1];
                            float gy = D[i + kNX] - D[i - kNX];
                            float l = std::sqrt(gx * gx + gy * gy + gz * gz) / 1.5f;
                            int q = static_cast<int>(std::lround(clampf(D[i] / std::max(l, 0.05f), -1.0f, 1.0f) * 127.0f));
                            brick[x + 4 * y + 16 * z] = static_cast<int8_t>(q);
                            if (q < lo) lo = q;
                            if (q > hi) hi = q;
                        }
                    }
                }
                size_t ciIdx = static_cast<size_t>(bx) + kCN * (static_cast<size_t>(by) + (kNY / 4) * static_cast<size_t>(bz));
                if (lo == hi && lo * lo == 16129) {
                    Wd.collision.ci[ciIdx] = lo > 0 ? 1 : 0;
                } else {
                    cgTmp.insert(cgTmp.end(), brick, brick + 64);
                    Wd.collision.ci[ciIdx] = static_cast<uint16_t>(brickCount + 2);
                    ++brickCount;
                }
            }
        }
    }
    Wd.collision.cg = std::move(cgTmp);

    if (progressCb) progressCb(0.40f, "Carving canyons…");
    // 2. Build terrain mesh via Surface Nets
    auto sn = surfaceNets(D.data(), kNX, kNY, kNZ);
    GridSampler smp{D.data(), kNX, kNY, kNZ};
    auto& T = Wd.terrain;
    T.nv = sn.nv;
    T.vb.resize(static_cast<size_t>(sn.nv) * 16);
    T.wp.resize(static_cast<size_t>(sn.nv) * 3);
    T.wn.resize(static_cast<size_t>(sn.nv) * 3);
    for (uint32_t k = 0; k < sn.nv; ++k) {
        float x = sn.pos[k * 3], y = sn.pos[k * 3 + 1], z = sn.pos[k * 3 + 2], e = 0.8f;
        float nx = smp(x - e, y, z) - smp(x + e, y, z);
        float ny = smp(x, y - e, z) - smp(x, y + e, z);
        float nz = smp(x, y, z - e) - smp(x, y, z + e);
        float l = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (l < 1e-6f) l = 1.0f;
        nx /= l; ny /= l; nz /= l;
        float X = kOX + x * kVS, Y = kOY + y * kVS, Z = kOZ + z * kVS;
        T.wp[k * 3] = X; T.wp[k * 3 + 1] = Y; T.wp[k * 3 + 2] = Z;
        T.wn[k * 3] = nx; T.wn[k * 3 + 1] = ny; T.wn[k * 3 + 2] = nz;
        float pos[3] = {X, Y, Z};
        int8_t n4[4] = {
            static_cast<int8_t>(std::lround(clampf(nx, -1.0f, 1.0f) * 127.0f)),
            static_cast<int8_t>(std::lround(clampf(ny, -1.0f, 1.0f) * 127.0f)),
            static_cast<int8_t>(std::lround(clampf(nz, -1.0f, 1.0f) * 127.0f)),
            127,
        };
        std::memcpy(&T.vb[k * 16], pos, 12);
        std::memcpy(&T.vb[k * 16 + 12], n4, 4);
    }

    uint32_t nq = sn.ni / 6;
    std::vector<uint8_t> key(nq, 0);
    T.start.assign(nCells + 1, 0);
    T.lo.assign(nCells, 1e9f);
    T.hi.assign(nCells, -1e9f);
    for (uint32_t q = 0; q < nq; ++q) {
        size_t a = static_cast<size_t>(sn.idx[q * 6]) * 3;
        int c = clampi(static_cast<int>(std::floor((T.wp[a] - kOX) / kCellW)), 0, kCells - 1) +
                kCells * clampi(static_cast<int>(std::floor((T.wp[a + 2] - kOZ) / kCellW)), 0, kCells - 1);
        key[q] = static_cast<uint8_t>(c);
        T.start[c + 1]++;
        for (int j = 0; j < 6; ++j) {
            float y = T.wp[static_cast<size_t>(sn.idx[q * 6 + j]) * 3 + 1];
            if (y < T.lo[c]) T.lo[c] = y;
            if (y > T.hi[c]) T.hi[c] = y;
        }
    }
    for (int c = 0; c < nCells; ++c) T.start[c + 1] += T.start[c];
    T.ib.resize(sn.ni);
    std::vector<uint32_t> fill = T.start;
    for (uint32_t q = 0; q < nq; ++q) {
        uint32_t o = fill[key[q]]++ * 6;
        for (int j = 0; j < 6; ++j) T.ib[o + j] = sn.idx[q * 6 + j];
    }

    if (progressCb) progressCb(0.62f, "Growing kelp forests…");
    // 3. Populate world instances (kelp, carpets, sponges, corals, boulders, pebbles, vents, fish, mantas)
    auto gi = [](int x, int y, int z) -> size_t {
        return static_cast<size_t>(x) + kNX * (static_cast<size_t>(y) + kNY * static_cast<size_t>(z));
    };
    auto Dw = [&](float x, float y, float z) {
        return smp((x - kOX) / kVS, (y - kOY) / kVS, (z - kOZ) / kVS);
    };
    auto cellOf = [](float x, float z) -> int {
        return clampi(static_cast<int>(std::floor((x - kOX) / kCellW)), 0, kCells - 1) +
               kCells * clampi(static_cast<int>(std::floor((z - kOZ) / kCellW)), 0, kCells - 1);
    };

    std::vector<std::vector<float>> big(nCells), small(nCells);
    std::vector<std::vector<float>> solids(12);
    std::array<std::vector<std::vector<float>>, 6> props;
    for (auto& p : props) p.resize(nCells);
    std::array<std::vector<std::vector<float>>, kNChunk> chunks;
    for (auto& ch : chunks) ch.resize(nCells);
    std::vector<float> kelpAbs(static_cast<size_t>(kNX / 2) * (kNY / 2) * (kNZ / 2), 0.0f);

    int nth = 0;
    auto addLeaf = [&](std::vector<std::vector<float>>& L, float x, float y, float z, float len,
                       float yaw, float tilt, float wid, float hA, int type, float s1, float s2, float bend) {
        if (type == 1 || (nth++ % THIN) == 0) {
            auto& v = L[cellOf(x, z)];
            float w = (type == 1) ? wid : wid * (1.0f + qualityLevel * 0.5f);
            v.insert(v.end(), {x, y, z, len, yaw, tilt, w, hA, static_cast<float>(type), s1, s2, bend});
        }
    };
    auto addGlint = [&](float x, float y, float z, float a3, float b0, float b1, float b2, float b3) {
        if ((nth++ % THIN) == 0) {
            Wd.glints.insert(Wd.glints.end(), {x, y, z, a3, b0, b1, b2, b3});
        }
    };
    auto addSolid = [&](int mesh, float x, float y, float z, float sc, const Quat& q, float mat, float seed, float ts = 1.0f, float bob = 0.0f) {
        auto& dst = (mesh > 3 && mesh < 10) ? props[mesh - 4][cellOf(x, z)] : solids[mesh];
        dst.insert(dst.end(), {x, y, z, sc, q.x, q.y, q.z, q.w, mat, seed, ts, bob});
    };
    auto rel = [&](int i, float f, float r) -> std::array<float, 2> {
        const auto& p = Wd.poses[i];
        float fx = p.tx - p.x, fz = p.tz - p.z;
        float l = std::hypot(fx, fz);
        if (l < 1e-6f) l = 1.0f;
        fx /= l; fz /= l;
        return {p.x + fx * f - fz * r, p.z + fz * f + fx * r};
    };

    std::vector<float> fl;
    auto floorsAt = [&](float x, float z) -> const std::vector<float>& {
        int ix = clampi(static_cast<int>(std::lround((x - kOX) / kVS)), 1, kNX - 2);
        int iz = clampi(static_cast<int>(std::lround((z - kOZ) / kVS)), 1, kNZ - 2);
        fl.clear();
        float ceil = 3.0f;
        for (int gy = kNY - 2; gy >= 0; --gy) {
            float d = D[gi(ix, gy, iz)], da = D[gi(ix, gy + 1, iz)];
            if (da <= 0.0f && d > 0.0f) {
                float y = kOY + (gy + d / (d - da)) * kVS;
                fl.push_back(y);
                fl.push_back(std::min(ceil, 0.0f) - y);
            } else if (da > 0.0f && d <= 0.0f) {
                ceil = kOY + (gy + 0.5f) * kVS;
            }
        }
        return fl;
    };
    auto gyAt = [&](float x, float z) -> float {
        const auto& f = floorsAt(x, z);
        return f.size() >= 2 ? f[f.size() - 2] : -45.0f;
    };
    auto grad = [&](float x, float y, float z) -> Vec3 {
        float e = 0.6f;
        float nx = Dw(x - e, y, z) - Dw(x + e, y, z);
        float ny = Dw(x, y - e, z) - Dw(x, y + e, z);
        float nz = Dw(x, y, z - e) - Dw(x, y, z + e);
        float l = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (l < 1e-6f) l = 1.0f;
        return {nx / l, ny / l, nz / l};
    };
    auto snap = [&](float x, float y, float z, const Vec3& n, Vec3& outP, Vec3& outN) -> bool {
        float px = x + n.x * 2.5f, py = y + n.y * 2.5f, pz = z + n.z * 2.5f;
        float prev = Dw(px, py, pz);
        if (prev > 0.0f) return false;
        for (int i = 0; i < 24; ++i) {
            float qx = px - n.x * 0.25f, qy = py - n.y * 0.25f, qz = pz - n.z * 0.25f;
            float d = Dw(qx, qy, qz);
            if (d > 0.0f) {
                float t = prev / (prev - d);
                outP = {mixf(px, qx, t), mixf(py, qy, t), mixf(pz, qz, t)};
                outN = grad(outP.x, outP.y, outP.z);
                return true;
            }
            px = qx; py = qy; pz = qz; prev = d;
        }
        return false;
    };
    Rng rng;
    auto pickV = [&]() -> size_t {
        return static_cast<size_t>(static_cast<uint32_t>(rng.next() * T.nv)) * 3;
    };
    auto tangent = [](const Vec3& n, Vec3& t1, Vec3& t2) {
        Vec3 t = std::fabs(n.y) < 0.9f ? Vec3{n.z, 0.0f, -n.x} : Vec3{1.0f, 0.0f, 0.0f};
        float l = std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z);
        if (l < 1e-6f) l = 1.0f;
        t1 = {t.x / l, t.y / l, t.z / l};
        t2 = {n.y * t1.z - n.z * t1.y, n.z * t1.x - n.x * t1.z, n.x * t1.y - n.y * t1.x};
    };
    auto nearFly = [&](float x, float y, float z, float r) {
        for (const auto& p : Wd.flyPts) {
            if (std::hypot(x - p.x, z - p.z) < r && y < p.y + 3.0f && y > p.y - 13.0f) return true;
        }
        return false;
    };
    auto nearPose = [&](float x, float z, float r = 3.0f) {
        for (const auto& p : Wd.poses) {
            if (std::hypot(x - p.x, z - p.z) < r) return true;
        }
        return false;
    };

    // Kelp columns
    auto addColumn = [&](float x, float y, float z, float H, int kind, float dens = 1.0f) {
        int strands = 2 + (rng.next() < 0.6f ? 1 : 0) + (rng.next() < 0.3f ? 1 : 0);
        float ph = rng.next() * kTau, tw = rng.rr(0.1f, 0.28f), sr = rng.rr(0.2f, 0.55f), sc = rng.rr(0.75f, 1.25f);
        float la = rng.next() * kTau, lm = rng.rr(0.0f, 0.11f), full = rng.rr(0.55f, 1.3f) * dens;
        auto stem = [&](int s, float h) -> std::array<float, 3> {
            float a = ph + s * kTau / strands + h * tw;
            float r = sr * (1.0f - 0.6f * h / H);
            float ln = lm * h * h / H;
            return {x + std::cos(a) * r + std::cos(la) * ln, z + std::sin(a) * r + std::sin(la) * ln, a};
        };
        for (int s = 0; s < strands; ++s) {
            for (float h = 0.0f; h < H - 1.0f; h += 1.7f) {
                auto p = stem(s, h);
                addLeaf(big, p[0], y + h, p[1], 2.1f, p[2] + kPi * 0.5f, 0.1f, 0.17f, h, 1, rng.next(), rng.next(), 0.3f);
            }
        }
        int n = static_cast<int>(H * 30.0f * full);
        for (int i = 0; i < n; ++i) {
            float t = std::pow(rng.next(), 0.9f), h = t * H;
            auto p = stem(static_cast<int>(rng.next() * strands), h);
            float L = ((0.55f + 0.75f * rng.next() * rng.next()) * (1.0f - 0.5f * t * t) * sc + 0.25f) * (kind == 1 ? 1.25f : 1.15f);
            float tilt = mixf(rng.rr(0.4f, 1.0f), rng.rr(0.15f, 0.45f), t);
            int type = kind == 1 ? (rng.next() < 0.8f ? 3 : 4) : (kind == 2 ? (rng.next() < 0.5f ? 4 : 0) : 0);
            float w = L * (kind == 1 ? rng.rr(0.09f, 0.13f) : rng.rr(0.15f, 0.21f)) + 0.03f;
            addLeaf(big, p[0], y + h, p[1], L, rng.next() * kTau, tilt, w, h, type, rng.next(), rng.next(), rng.rr(0.38f, 0.95f));
        }
        for (int i = static_cast<int>(H * (kind == 1 ? 16 : 13)); i > 0; --i) {
            float h = rng.next() * H, a = rng.next() * kTau, r = rng.rr(0.15f, 0.8f) * (1.0f - 0.5f * h / H), ln = lm * h * h / H;
            addGlint(x + std::cos(a) * r + std::cos(la) * ln, y + h, z + std::sin(a) * r + std::sin(la) * ln,
                     h, rng.next(), kind == 1 ? rng.next() : rng.next() * 0.6f, rng.rr(0.018f, 0.05f), 0.0f);
        }
        int hx = static_cast<int>(std::lround((x - kOX) / kVS / 2.0f));
        int hz = static_cast<int>(std::lround((z - kOZ) / kVS / 2.0f));
        int hy0 = static_cast<int>(std::floor((y - kOY) / kVS / 2.0f));
        int hy1 = static_cast<int>(std::floor((y + H - kOY) / kVS / 2.0f));
        for (int hy = hy0; hy <= hy1; ++hy) {
            if (hy >= 0 && hy < kNY / 2 && hx > 0 && hx < kNX / 2 - 1 && hz > 0 && hz < kNZ / 2 - 1) {
                kelpAbs[hx + (kNX / 2) * (hy + (kNY / 2) * hz)] += 0.17f;
            }
        }
    };

    constexpr float kKelpZ[][4] = {
        {-32, -5, 13, 0.85f}, {0, -86, 46, 1}, {72, -26, 27, 0.9f}, {-60, -4, 11, 0.8f}, {0, -36, 12, 0.55f},
        {-17, -8, 6, 0.8f}, {15, -8, 6, 0.8f}, {-4, 120, 20, 0.4f}, {-45, -63, 15, 0.9f}, {62, -26, 12, 0.9f},
        {-100, 70, 30, 0.8f}, {100, 60, 30, 0.8f}, {-95, -90, 32, 0.8f}, {105, -85, 30, 0.7f},
    };
    constexpr float kNoKelp[][3] = {
        {-5, -106.5f, 8}, {4.6f, -109.4f, 10}, {14.2f, -112.3f, 12}, {-26, -100, 6}, {-20.5f, -101.7f, 4.5f},
        {-14.8f, -104.5f, 6}, {-7.5f, -107.8f, 7}, {4, 112, 11}, {2, 4, 15}, {42, 22, 12}, {6, 78, 19},
        {-58, -16, 8}, {9, -66, 9}, {8, -76, 8},
    };
    auto kelpDens = [&](float x, float z) {
        for (const auto& p : kNoKelp) if (std::hypot(x - p[0], z - p[1]) < p[2]) return 0.0f;
        float d = sstep(0.52f, 0.64f, fbm(x * 0.022f, 4.0f, z * 0.022f, 3)) * 0.5f;
        for (const auto& p : kKelpZ) d = std::max(d, p[3] * sstep(p[2], p[2] * 0.75f, std::hypot(x - p[0], z - p[1])));
        return d;
    };

    std::set<int64_t> occ;
    rng.rseed(1);
    auto tryColumn = [&](float x, float z, int kind, bool force, float dens = 1.0f) {
        int64_t key = static_cast<int64_t>(std::floor(x / 2.3f)) * 4096 + static_cast<int64_t>(std::floor(z / 2.3f));
        if (occ.count(key)) return;
        const auto& f = floorsAt(x, z);
        std::vector<int> c;
        for (size_t i = 0; i < f.size(); i += 2) if (f[i + 1] > 9.0f) c.push_back(static_cast<int>(i));
        if (c.empty()) return;
        int i = c[static_cast<int>(rng.next() * c.size())];
        float y = f[i];
        if (grad(x, y, z).y < 0.55f) return;
        if (!force) {
            for (const auto& p : Wd.flyPts) if (std::hypot(x - p.x, z - p.z) < 5.0f) return;
        }
        occ.insert(key);
        addColumn(x, y - 0.3f, z, std::min(f[i + 1] - rng.rr(0.8f, 5.0f), force ? rng.rr(30.0f, 42.0f) : rng.rr(15.0f, 40.0f)), kind, dens);
    };

    auto pushRel = [&](int poseIdx, float f, float r, int kind, float dens = 1.0f) {
        auto p = rel(poseIdx, f, r);
        tryColumn(p[0], p[1], kind, true, dens);
    };
    pushRel(0, 11, -8.5f, 0); pushRel(0, 16, -10.5f, 0); pushRel(0, 21, -9, 0); pushRel(0, 9, 7, 0);
    pushRel(0, 14, 9.5f, 0); pushRel(0, 19, 8, 0); pushRel(0, 26, 6, 0);
    pushRel(5, 6.5f, 5.2f, 1); pushRel(5, 12, 7, 1); pushRel(5, 15, -8, 0); pushRel(5, 22, -5, 1);
    pushRel(3, 12, -5.5f, 0); pushRel(3, 16, 5.5f, 0); pushRel(3, 20, -4.5f, 0); pushRel(3, 25, 6, 0);
    pushRel(3, 13, 8, 0); pushRel(3, 30, -7, 0);
    tryColumn(24, 62, 1, true); tryColumn(-6, 96, 1, true); tryColumn(20, 96, 2, true);
    tryColumn(-10, 70, 0, true); tryColumn(16, 52, 1, true);
    pushRel(4, 15, -9, 0, 1.2f); pushRel(4, 19, -13, 0, 1.2f); pushRel(4, 23, -8.5f, 0, 1.2f); pushRel(4, 25, -15, 0, 1.2f);
    pushRel(4, 25, 0.5f, 2, 1.2f); pushRel(4, 27, -3, 2, 1.2f); pushRel(4, 28, 3.5f, 2, 1.2f);
    pushRel(4, 31, 0, 0, 1.3f); pushRel(4, 33, -5, 0, 1.3f); pushRel(4, 33, 5, 0, 1.3f);
    pushRel(4, 21, 9, 0, 1.2f); pushRel(4, 27, 11, 0, 1.2f);
    pushRel(2, 6.5f, -5.5f, 0, 1.5f); pushRel(2, 9.5f, -8, 0, 1.3f); pushRel(2, 8, 6, 0, 1.4f); pushRel(2, 12, 3.6f, 0, 1.3f);
    pushRel(2, 17, -2.5f, 0, 1.2f); pushRel(2, 21, 4, 0, 1.2f); pushRel(2, 12, -4.5f, 2, 1.2f);
    pushRel(2, 27, -9, 0, 1.2f); pushRel(2, 30, 8.5f, 0, 1.2f); pushRel(2, 37, -3, 0, 1.1f);
    pushRel(2, 13.5f, 6.5f, 0, 1.3f); pushRel(2, 14.5f, -7, 0, 1.3f); pushRel(2, 6.5f, 6.5f, 0, 1.3f); pushRel(2, 9, -8, 2, 1.3f);

    rng.rseed(2);
    for (int i = 0; i < 15000; ++i) {
        float a = rng.next() * kTau, r = std::sqrt(rng.next()) * 170.0f;
        float x = std::cos(a) * r, z = std::sin(a) * r;
        if (rng.next() < kelpDens(x, z)) {
            int kind = (zoneP(x, z) > 0.5f && rng.next() < 0.5f) ? 1 : (rng.next() < 0.03f ? 2 : 0);
            tryColumn(x, z, kind, false);
        }
    }

    // Ribbon leaves & ground carpets
    auto cluster = [&](float x, float y, float z, int n, int type, float lmin, float lmax, float wmin, float wmax, float tmax, float sway) {
        for (int i = 0; i < n; ++i) {
            float a = rng.next() * kTau, r = rng.next() * 0.5f, L = rng.rr(lmin, lmax);
            addLeaf(big, x + std::cos(a) * r, y - 0.15f, z + std::sin(a) * r, L, a, rng.rr(0.05f, tmax), rng.rr(wmin, wmax), sway, type, rng.next(), rng.next(), rng.rr(0.3f, 0.8f));
        }
    };
    constexpr float kHot[][3] = {{0, 5, 30}, {42, 30, 24}, {6, 82, 34}, {-58, 10, 24}, {4, -88, 30}, {-36, 44, 18}, {-46, -60, 20}};
    auto hotAt = [&](float x, float z) {
        float h = 0.4f;
        for (const auto& p : kHot) h = std::max(h, sstep(p[2], p[2] * 0.4f, std::hypot(x - p[0], z - p[1])));
        return h;
    };
    rng.rseed(3);
    for (int i = 0; i < 40000 && T.nv > 0; ++i) {
        size_t k = pickV();
        float x = T.wp[k], y = T.wp[k + 1], z = T.wp[k + 2], ny = T.wn[k + 1];
        if (std::hypot(x, z) > 172.0f || y > -6.0f) continue;
        float h = hotAt(x, z), zp = zoneP(x, z), u = rng.next();
        if (nearFly(x, y, z, 4.0f) || std::hypot(x + 1.0f, z - 2.0f) < 9.0f || nearPose(x, z, 8.0f)) continue;
        if (ny > 0.75f && u < 0.10f * h) cluster(x, y, z, 8 + static_cast<int>(rng.next() * 14), 2, 1.0f, 3.0f, 0.13f, 0.26f, 0.6f, 2.5f);
        else if (ny > 0.6f && u < 0.10f * h + 0.07f * std::max(zp, h * 0.4f)) cluster(x, y, z, 10 + static_cast<int>(rng.next() * 18), rng.next() < 0.8f ? 3 : 4, 0.9f, 2.6f, 0.14f, 0.28f, 0.9f, 1.5f);
        else if (ny < -0.35f && u < 0.5f * std::max(zp, 0.2f)) {
            int n = 12 + static_cast<int>(rng.next() * 20);
            for (int j = 0; j < n; ++j) {
                addLeaf(big, x + rng.rr(-0.6f, 0.6f), y + 0.2f, z + rng.rr(-0.6f, 0.6f), rng.rr(0.8f, 3.2f), rng.next() * kTau, kPi - rng.rr(0.0f, 0.4f), rng.rr(0.08f, 0.18f), 0, (zp > 0.3f || rng.next() < 0.5f) ? 6 : 0, rng.next(), rng.next(), rng.rr(0.3f, 0.6f));
            }
        } else if (ny > -0.2f && ny < 0.8f && u < 0.07f) {
            float yaw = std::atan2(T.wn[k + 2], T.wn[k]);
            int n = 5 + static_cast<int>(rng.next() * 7);
            for (int j = 0; j < n; ++j) {
                addLeaf(big, x, y, z, rng.rr(0.5f, 1.4f), yaw + rng.rr(-0.9f, 0.9f), rng.rr(0.3f, 1.1f), rng.rr(0.06f, 0.12f), 0.5f, (zp > 0.4f && rng.next() < 0.6f) ? 3 : 0, rng.next(), rng.next(), rng.rr(0.2f, 0.6f));
            }
        }
    }

    rng.rseed(4);
    for (const auto& p : kMagenta) {
        int cnt = static_cast<int>(p[2] * p[2] * kPi * (qualityLevel > 0 ? 22.0f : 45.0f));
        for (int i = cnt; i > 0; --i) {
            float a = rng.next() * kTau, r = std::sqrt(rng.next()) * p[2];
            float x = p[0] + std::cos(a) * r, z = p[1] + std::sin(a) * r;
            if (rng.next() > magAt(x, z) + 0.12f || nearPose(x, z)) continue;
            const auto& f = floorsAt(x, z);
            if (f.size() < 2) continue;
            float y = f[f.size() - 2];
            if (grad(x, y, z).y < 0.7f) continue;
            int nl = 2 + static_cast<int>(rng.next() * 3);
            float yw = rng.next() * kTau;
            for (int j = 0; j < nl; ++j) {
                addLeaf(small, x, y - 0.03f, z, rng.rr(0.08f, 0.26f), yw + j * kTau / nl + rng.rr(-0.4f, 0.4f), rng.rr(0.15f, 0.85f), rng.rr(0.035f, 0.07f), 0, 5, rng.next(), rng.next(), rng.rr(0.3f, 0.7f));
            }
            if (rng.next() < 0.3f) {
                for (int j = 0; j < 2; ++j) addLeaf(small, x + rng.rr(-0.2f, 0.2f), y - 0.04f, z + rng.rr(-0.2f, 0.2f), rng.rr(0.2f, 0.55f), rng.next() * kTau, rng.rr(0.05f, 0.6f), rng.rr(0.03f, 0.06f), 0, 7, rng.next(), rng.next(), rng.rr(0.3f, 0.8f));
            }
            if (rng.next() < 0.3f) addGlint(x, y + rng.rr(0.08f, 0.22f), z, 0, rng.next(), 0.82f + rng.next() * 0.18f, rng.rr(0.01f, 0.02f), 0);
        }
    }

    rng.rseed(5);
    int carpetSteps = qualityLevel > 1 ? 160000 : (qualityLevel > 0 ? 300000 : 620000);
    for (int i = 0; i < carpetSteps && T.nv > 0; ++i) {
        size_t k = pickV();
        float ny = T.wn[k + 1];
        if (ny < 0.72f) continue;
        float x = T.wp[k] + rng.rr(-0.45f, 0.45f), z = T.wp[k + 2] + rng.rr(-0.45f, 0.45f), y = T.wp[k + 1];
        if (std::hypot(x, z) > 170.0f || nearPose(x, z)) continue;
        float m = magAt(x, z), zp = zoneP(x, z), u = rng.next();
        if (m > 0.3f && u < m * 0.9f) {
            for (int j = 0; j < 4; ++j) addLeaf(small, x + rng.rr(-0.1f, 0.1f), y - 0.05f, z + rng.rr(-0.1f, 0.1f), rng.rr(0.12f, 0.34f), rng.next() * kTau, rng.rr(0.05f, 0.75f), rng.rr(0.04f, 0.08f), 0, 5, rng.next(), rng.next(), rng.rr(0.3f, 0.7f));
        } else if (u < m * 0.9f + 0.5f * std::max(zp, hotAt(x, z)) * sstep(0.42f, 0.6f, fbm(x * 0.09f, 9.0f, z * 0.09f, 2))) {
            for (int j = 0; j < 3; ++j) addLeaf(small, x + rng.rr(-0.1f, 0.1f), y - 0.05f, z + rng.rr(-0.1f, 0.1f), rng.rr(0.25f, 0.7f), rng.next() * kTau, rng.rr(0.1f, 0.8f), rng.rr(0.05f, 0.1f), 0, 7, rng.next(), rng.next(), rng.rr(0.3f, 0.8f));
        }
    }

    // Sponges & coral gardens
    Wd.gardens = {
        {-58, 8, 30, 1.0f}, {0, 0, 30, 0.7f}, {6, 84, 36, 0.9f}, {4, -88, 22, 0.6f}, {44, 20, 24, 0.5f},
    };
    auto zw = [&](float x, float z) {
        float h = 0.45f;
        for (const auto& p : Wd.gardens) h = std::max(h, p.weight * sstep(p.radius, p.radius * 0.4f, std::hypot(x - p.x, z - p.z)));
        return h;
    };
    std::vector<Vec3> spots;
    rng.rseed(6);
    for (int i = 0; i < 13000 && T.nv > 0; ++i) {
        size_t k = pickV();
        float x = T.wp[k], y = T.wp[k + 1], z = T.wp[k + 2];
        if (std::hypot(x, z) > 170.0f || y > -8.0f || T.wn[k + 1] < -0.15f || rng.next() > zw(x, z) || nearFly(x, y, z, 3.0f)) continue;
        Vec3 n0 = {T.wn[k], T.wn[k + 1], T.wn[k + 2]}, t1, t2;
        tangent(n0, t1, t2);
        bool coral = T.wn[k + 1] > 0.85f || rng.next() < 0.35f;
        int cnt = coral ? (2 + static_cast<int>(rng.next() * 5)) : (3 + static_cast<int>(rng.next() * 9));
        float sd = rng.next();
        for (int j = 0; j < cnt; ++j) {
            float a = rng.rr(-1.0f, 1.0f) * (0.5f + cnt * 0.13f);
            float b = rng.rr(-1.0f, 1.0f) * (0.5f + cnt * 0.13f);
            Vec3 sp, sn2;
            if (!snap(x + t1.x * a + t2.x * b, y + t1.y * a + t2.y * b, z + t1.z * a + t2.z * b, n0, sp, sn2)) continue;
            float ux = sn2.x, uy = sn2.y + (coral ? 0.9f : 1.1f), uz = sn2.z;
            float l = std::sqrt(ux * ux + uy * uy + uz * uz);
            ux /= l; uy /= l; uz /= l;
            Quat q = qMul(qFromY(ux, uy, uz), qAxis(0, 1, 0, rng.next() * kTau));
            float sc = coral ? rng.rr(0.5f, 1.5f) : rng.rr(0.35f, 0.9f) * (rng.next() < 0.1f ? 1.6f : 1.0f);
            addSolid(coral ? 7 + static_cast<int>(rng.next() * 3) : 4 + static_cast<int>(rng.next() * 3),
                     sp.x - ux * 0.12f * sc, sp.y - uy * 0.12f * sc, sp.z - uz * 0.12f * sc,
                     sc, q, coral ? 5.0f : 4.0f, fractf(sd + rng.rr(-0.03f, 0.03f)));
        }
        if (!coral && rng.next() < 0.3f) spots.push_back({x + n0.x, y + n0.y + 0.5f, z + n0.z});
    }

    constexpr float kDenseG[][4] = {
        {-68, -6, 9, 260}, {-66, 6, 7, 160}, {16, 72, 7, 200}, {-6, 74, 6, 120}, {-13, -2, 6, 80},
        {8, -88, 8, 160}, {44, 12, 7, 120}, {-62, 22, 6, 140}, {-47, 40, 6, 140}, {-30, 47, 6, 120},
        {-12, 48, 5, 100}, {14, 28, 6, 140}, {28, 45, 6, 120}, {-36, -76, 6, 130}, {-49, -58, 6, 130}, {-58, -38, 6, 120},
    };
    rng.rseed(7);
    for (const auto& g : kDenseG) {
        int made = 0;
        int target = static_cast<int>(g[3] / (qualityLevel > 1 ? 2.0f : 1.0f));
        for (int i = 0; i < 160000 && made < target && T.nv > 0; ++i) {
            size_t k = pickV();
            float x = T.wp[k], y = T.wp[k + 1], z = T.wp[k + 2];
            if (std::hypot(x - g[0], z - g[1]) > g[2] || y > -14.0f || T.wn[k + 1] < -0.1f || nearFly(x, y, z, 2.2f)) continue;
            ++made;
            bool coral = T.wn[k + 1] > 0.85f || rng.next() < 0.3f;
            float nx = T.wn[k], ny = T.wn[k + 1] + (coral ? 0.9f : 1.1f), nz = T.wn[k + 2];
            float l = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= l; ny /= l; nz /= l;
            float sc = coral ? rng.rr(0.5f, 1.4f) : rng.rr(0.35f, 0.9f) * (rng.next() < 0.15f ? 1.7f : 1.0f);
            addSolid(coral ? 7 + static_cast<int>(rng.next() * 3) : 4 + static_cast<int>(rng.next() * 3),
                     x - nx * 0.1f * sc, y - ny * 0.1f * sc, z - nz * 0.1f * sc,
                     sc, qMul(qFromY(nx, ny, nz), qAxis(0, 1, 0, rng.next() * kTau)), coral ? 5.0f : 4.0f, rng.next());
        }
    }

    // Floating boulders & scattered rocks
    std::vector<std::array<float, 5>> bould = {
        {-11, -11, -105, 14, 5}, {-56, -19, -18, 18, 6}, {10, -13, -88, 22, 7}, {24, -15, -24, 22, 7},
        {-18, -12, 4, 14, 6}, {30, -14, 30, 16, 6}, {36, -12, -70, 22, 8}, {-30, -13, -84, 16, 7},
        {-58, -14, 0, 14, 6}, {19, -13, 98, 18, 6}, {62, -9, 34, 14, 6},
    };
    rng.rseed(8);
    for (int i = 0; i < 9; ++i) {
        float a = rng.next() * kTau, r = rng.rr(60.0f, 150.0f);
        bould.push_back({std::cos(a) * r, rng.rr(-20.0f, -9.0f), std::sin(a) * r, static_cast<float>(10 + static_cast<int>(rng.next() * 12)), rng.rr(5.0f, 9.0f)});
    }
    for (const auto& b : bould) {
        for (int i = 0; i < static_cast<int>(b[3]); ++i) {
            float sc = rng.next() < 0.12f ? rng.rr(1.8f, 3.2f) : rng.rr(0.35f, 1.5f);
            float x = b[0] + rng.rr(-1.0f, 1.0f) * b[4];
            float y = b[1] + rng.rr(-1.0f, 1.0f) * b[4] * 0.6f;
            float z = b[2] + rng.rr(-1.0f, 1.0f) * b[4];
            if (Dw(x, y, z) > -sc) continue;
            float bob = rng.rr(0.12f, 0.4f), sd = rng.next();
            addSolid(static_cast<int>(rng.next() * 4), x, std::min(y, -2.0f - sc), z, sc, rng.qRand(), 1.0f, sd, 1.0f, bob);
            if (sc > 1.1f) {
                for (int j = 0; j < 7; ++j) {
                    addSolid(static_cast<int>(rng.next() * 4), x + rng.rr(-1.6f, 1.6f) * sc, std::min(y, -2.0f - sc) + rng.rr(-1.4f, 1.0f) * sc,
                             z + rng.rr(-1.6f, 1.6f) * sc, rng.rr(0.1f, 0.35f), rng.qRand(), 1.0f, sd, 1.0f, bob);
                }
            }
        }
    }
    rng.rseed(9);
    for (int i = 0; i < 2600 && T.nv > 0; ++i) {
        size_t k = pickV();
        if (T.wn[k + 1] < 0.7f || std::hypot(T.wp[k], T.wp[k + 2]) > 170.0f || nearFly(T.wp[k], T.wp[k + 1], T.wp[k + 2], 6.0f)) continue;
        float sc = rng.rr(0.25f, 1.3f) * (rng.next() < 0.1f ? 2.0f : 1.0f);
        addSolid(static_cast<int>(rng.next() * 4), T.wp[k], T.wp[k + 1] + sc * 0.2f, T.wp[k + 2], sc, rng.qRand(), 1.0f, rng.next());
    }
    rng.rseed(10);
    int chunkSteps = qualityLevel > 1 ? 22000 : (qualityLevel > 0 ? 40000 : 60000);
    for (int i = 0; i < chunkSteps && T.nv > 0; ++i) {
        size_t k = pickV();
        float x = T.wp[k], y = T.wp[k + 1], z = T.wp[k + 2], ny = T.wn[k + 1];
        if (std::hypot(x, z) > 172.0f || y > -3.0f || (ny > 0.8f && rng.next() < 0.6f) || nearFly(x, y, z, 3.5f)) continue;
        float sc = (0.35f + 2.1f * std::pow(rng.next(), 2.6f)) * (ny > 0.8f ? 0.5f : 1.0f);
        Quat q = rng.qRand();
        int ci = (sc > 1.15f ? 3 : 0) + static_cast<int>(rng.next() * 3);
        chunks[ci][cellOf(x, z)].insert(chunks[ci][cellOf(x, z)].end(),
            {x - T.wn[k] * sc * 0.3f, y - ny * sc * 0.3f, z - T.wn[k + 2] * sc * 0.3f, sc, q.x, q.y, q.z, q.w, 1.0f, rng.next(), sc > 1.15f ? 0.0f : 96.0f, 0.0f});
    }
    rng.rseed(11);
    int pebSteps = qualityLevel > 1 ? 45000 : (qualityLevel > 0 ? 100000 : 170000);
    for (int i = 0; i < pebSteps && T.nv > 0; ++i) {
        size_t k = pickV();
        float x = T.wp[k] + rng.rr(-0.4f, 0.4f), z = T.wp[k + 2] + rng.rr(-0.4f, 0.4f), y = T.wp[k + 1];
        if (T.wn[k + 1] < 0.8f || std::hypot(x, z) > 170.0f || nearFly(x, y, z, 1.3f)) continue;
        float sc = 0.05f + 0.3f * std::pow(rng.next(), 2.0f);
        Quat q = rng.qRand();
        if ((nth++ % THIN) == 0) {
            chunks[6][cellOf(x, z)].insert(chunks[6][cellOf(x, z)].end(),
                {x, y - sc * 0.25f, z, sc, q.x, q.y, q.z, q.w, 1.0f, rng.next(), 44.0f, 0.0f});
        }
    }

    // Set pieces: whale fluke (mesh 10) and sunken ship (mesh 11)
    addSolid(10, -5.0f, gyAt(-5.0f, -4.0f) - 0.6f, -4.0f, 1.0f,
             qMul(qAxis(0, 1, 0, 1.2f), qMul(qAxis(0, 0, 1, 0.16f), qAxis(1, 0, 0, -0.3f))), 2.0f, 0.3f);
    addSolid(11, kShipwreckPos.x, kShipwreckPos.y, kShipwreckPos.z, 1.0f,
             qMul(qAxis(0, 1, 0, -kPi * 0.5f), qMul(qAxis(0, 0, 1, -0.1f), qAxis(1, 0, 0, 0.32f))), 3.0f, 0.5f);

    rng.rseed(12);
    constexpr float kBarrel[][4] = {{7, 3.2f, 1.3f, 4}, {8.4f, 4.6f, 1.0f, 6}, {9.6f, 2.6f, 1.5f, 4}, {11, 5, 1.1f, 5}, {8, -3.6f, 1.2f, 4}, {12.5f, 2, 1.2f, 6}, {9, 3.9f, 0.8f, 4}};
    for (const auto& b : kBarrel) {
        auto p = rel(3, b[0], b[1]);
        const auto& c = Wd.poses[3];
        float ux = (c.x - p[0]) * 0.07f, uz = (c.z - p[1]) * 0.07f;
        float l = std::sqrt(ux * ux + 1.0f + uz * uz);
        addSolid(static_cast<int>(b[3]), p[0], gyAt(p[0], p[1]) - 0.1f, p[1], b[2], qFromY(ux / l, 1.0f / l, uz / l), 4.0f, rng.next());
    }
    for (int i = 0; i < 9; ++i) {
        float a = rng.next() * kTau;
        float x = -5.0f + std::cos(a) * rng.rr(1.2f, 2.6f), z = -4.0f + std::sin(a) * rng.rr(1.5f, 4.0f);
        addSolid(6, x, gyAt(x, z) + 0.05f, z, rng.rr(0.4f, 0.9f), qAxis(0, 1, 0, rng.next() * 6.0f), 4.0f, rng.next());
    }

    // Bubbles + exported vent coordinates for Spatial Atmos audio!
    std::vector<Vec3> vents = {
        {4, -44, -3}, {4.5f, -44, -3.5f}, {-1, -44, 2}, {2, -44, -1}, {5.5f, -44, -7}, {3, -44, -9},
        {6, -44, -90}, {8, -44, -84}, {4, -44, -93}, {-9, -44, 3}, {5, -35, -86}, {9, -37, -92},
        {40, -44, 20}, {-56, -44, 12}, {10, -44, 80}, {-2, -44, 30}, {0, -44, -30}, {12, -44, 2},
        {6, -44, -2}, {46, -44, 30}, {-20, -44, -103}, {-52, -44, -12}, {4, -44, 70}, {9, -44, -74},
        {4, -44, -78}, {14, -44, 26}, {26, -44, 40}, {-45, -44, -64}, {-55, -44, -40}, {-58, -44, 22},
        {-40, -44, 40}, {-14, -44, 45}, {-1, -44, -9}, {-7, -44, -6},
    };
    rng.rseed(13);
    for (const auto& s : spots) if (rng.next() < 0.28f) vents.push_back(s);
    for (const auto& v : vents) {
        int n = 60 + static_cast<int>(rng.next() * 55);
        float y0 = (v.y == -44.0f) ? gyAt(v.x, v.z) : v.y;
        Wd.vents.push_back({v.x, y0, v.z});
        for (int i = 0; i < n; ++i) {
            float sz = rng.next() < 0.24f ? rng.rr(0.1f, 0.3f) : rng.rr(0.025f, 0.08f);
            Wd.bubbles.insert(Wd.bubbles.end(), {v.x + rng.rr(-0.3f, 0.3f), y0, v.z + rng.rr(-0.3f, 0.3f), sz,
                                                 rng.next(), rng.rr(1.1f, 2.4f) * (0.6f + sz * 3.0f), -y0 - 0.2f, rng.rr(0.05f, 0.16f)});
        }
    }

    // Half-res 3D volume: r = openness, g = skylight
    const int hx = kNX / 2, hy = kNY / 2, hz = kNZ / 2;
    Wd.volD.assign(static_cast<size_t>(hx) * hy * hz * 2, 0);
    std::vector<float> Lp(static_cast<size_t>(hx) * hz, 1.0f), Ln(static_cast<size_t>(hx) * hz, 0.0f), tmp(static_cast<size_t>(hx) * hz, 0.0f);
    for (int y = hy - 1; y >= 0; --y) {
        for (int z = 0; z < hz; ++z) for (int x = 0; x < hx; ++x) {
            int i = x + hx * z;
            tmp[i] = (Lp[x > 0 ? i - 1 : i] + 2.0f * Lp[i] + Lp[x < hx - 1 ? i + 1 : i]) * 0.25f;
        }
        for (int z = 0; z < hz; ++z) for (int x = 0; x < hx; ++x) {
            int i = x + hx * z;
            float b = (tmp[z > 0 ? i - hx : i] + 2.0f * tmp[i] + tmp[z < hz - 1 ? i + hx : i]) * 0.25f;
            size_t g0 = gi(x * 2, y * 2, z * 2);
            float d = (D[g0] + D[g0 + 1] + D[g0 + kNX] + D[g0 + kNX + 1] +
                       D[g0 + sl] + D[g0 + sl + 1] + D[g0 + sl + kNX] + D[g0 + sl + kNX + 1]) * 0.125f;
            size_t o = static_cast<size_t>(x) + hx * (static_cast<size_t>(y) + hy * static_cast<size_t>(z));
            float l = b * clampf(0.5f - d / 1.5f, 0.0f, 1.0f) * (1.0f - std::min(kelpAbs[o], 0.5f));
            Ln[i] = l;
            Wd.volD[o * 2] = static_cast<uint8_t>(clampf(0.5f - d / 12.0f, 0.0f, 1.0f) * 255.0f);
            Wd.volD[o * 2 + 1] = static_cast<uint8_t>(std::min(1.0f, b) * 255.0f);
        }
        Lp.swap(Ln);
    }

    // 512x512 ground map: r magenta cover, b purple zone, a sand
    Wd.gm.assign(512 * 512 * 4, 0);
    for (int j = 0; j < 512; ++j) for (int i = 0; i < 512; ++i) {
        float x = (i + 0.5f) / 512.0f * 384.0f - 192.0f;
        float z = (j + 0.5f) / 512.0f * 384.0f - 192.0f;
        size_t o = static_cast<size_t>(i + 512 * j) * 4;
        Wd.gm[o] = static_cast<uint8_t>(magAt(x, z) * 255.0f);
        Wd.gm[o + 2] = static_cast<uint8_t>(zoneP(x, z) * 255.0f);
        Wd.gm[o + 3] = static_cast<uint8_t>(sstep(0.42f, 0.6f, fbm(x * 0.04f, 3.0f, z * 0.04f, 3)) * 255.0f);
    }

    // Fish schools + mantas
    rng.rseed(14);
    struct Sch { float x, y, z, r; int n; float sz, dir, seed; };
    constexpr Sch kSch[] = {
        {-2, -36, -10, 15, 520, 0.3f, 1, 0.945f}, {8, -30, -70, 22, 420, 0.32f, -1, -1},
        {48, -30, 14, 18, 360, 0.3f, 1, -1}, {-58, -30, -8, 11, 420, 0.28f, -1, 0.3f},
        {8, -36, 84, 16, 320, 0.28f, 1, -1}, {-90, -28, -70, 25, 300, 0.3f, 1, -1},
        {95, -30, 70, 25, 300, 0.3f, -1, -1}, {0, -22, 20, 30, 380, 0.34f, -1, -1},
        {-30, -30, -100, 18, 300, 0.3f, 1, -1}, {16, -36, 30, 12, 300, 0.3f, 1, -1},
        {-48, -34, -58, 12, 300, 0.3f, -1, -1}, {-45, -35, 38, 14, 320, 0.3f, 1, -1},
    };
    for (const auto& s : kSch) {
        float ss = (s.seed < 0.0f) ? rng.next() : s.seed;
        int nFish = qualityLevel > 1 ? s.n / 2 : s.n;
        for (int i = 0; i < nFish; ++i) {
            Wd.fish.insert(Wd.fish.end(), {s.x, s.y, s.z, s.r, rng.next(), s.dir * 1.9f / s.r, s.sz, ss});
        }
    }
    Wd.mantaDefs = {
        {1, -28, 3.5f, 14, 3.012f, 0.085f, 3.6f, 0.1f},
        {49, -31, 24.5f, 5, 0.029f, -0.08f, 3.7f, 0.4f},
        {0, -14, -80, 34, 0.3f, 0.06f, 5.2f, 0.7f},
        {-50, -18, 20, 26, 5.0f, -0.075f, 3.8f, 0.55f},
        {10, -16, 86, 26, 2.2f, 0.07f, 4.4f, 0.85f},
        {20, -11, -20, 46, 4.2f, -0.045f, 5.6f, 0.25f},
    };
    for (const auto& md : Wd.mantaDefs) {
        Wd.mantas.insert(Wd.mantas.end(), {md.cx, md.cy, md.cz, md.radius, md.phase, md.speed, md.size, md.seed});
    }

    // Marine snow particles
    int snowCount = qualityLevel > 1 ? 4500 : 9000;
    Wd.snow.resize(snowCount * 4);
    for (float& v : Wd.snow) v = rng.next();

    // Adjust viewpoint heights relative to seafloor
    for (auto& p : Wd.poses) p.y += gyAt(p.x, p.z);

    // Pack solids & sentinel for terrain
    uint32_t si = 0;
    for (int m = 0; m < 12; ++m) {
        uint32_t cnt = static_cast<uint32_t>(solids[m].size() / 12);
        Wd.solidRanges.push_back({si, cnt});
        si += cnt;
        Wd.solidData.insert(Wd.solidData.end(), solids[m].begin(), solids[m].end());
    }
    Wd.nSolid = si;
    Wd.solidData.insert(Wd.solidData.end(), {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0});

    for (int i = 0; i < kNChunk; ++i) Wd.chunks[i] = packCells(chunks[i]);
    for (int i = 0; i < 6; ++i) Wd.props[i] = packCells(props[i]);
    Wd.big = packLeaves(big, 1, 1.0f);
    Wd.bigF = packLeaves(big, 2, 1.5f);
    Wd.small = packLeaves(small, 1, 1.0f);

    if (progressCb) progressCb(0.84f, "Building set pieces…");
    // 4. Build all 26 procedural meshes (matching main.js indices 0..25)
    Wd.meshes.push_back(buildMeshChunk(1, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(7, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(13, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(22, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshLathe({{0, 0, 0.5f}, {0.34f, 0, 0.6f}, {0.5f, 0.2f, 0.85f}, {0.6f, 0.6f, 1}, {0.55f, 0.95f, 1}, {0.47f, 1.08f, 1}, {0.38f, 1.1f, 0.9f}, {0.3f, 1.0f, 0.45f}, {0.26f, 0.6f, 0.15f}, {0, 0.35f, 0.05f}}, 18, 0.3f, 9));
    Wd.meshes.push_back(buildMeshLathe({{0, 0, 0.5f}, {0.2f, 0, 0.6f}, {0.26f, 0.5f, 0.85f}, {0.4f, 1.25f, 1}, {0.4f, 1.42f, 1}, {0.33f, 1.48f, 0.9f}, {0.26f, 1.38f, 0.4f}, {0.18f, 0.8f, 0.12f}, {0, 0.5f, 0.05f}}, 16, 0.35f, 8));
    Wd.meshes.push_back(buildMeshLathe({{0, 0, 0.5f}, {0.5f, 0, 0.7f}, {0.72f, 0.18f, 1}, {0.74f, 0.38f, 1}, {0.62f, 0.5f, 0.9f}, {0.48f, 0.42f, 0.45f}, {0.4f, 0.2f, 0.15f}, {0, 0.14f, 0.06f}}, 18, 0.25f, 10));
    Wd.meshes.push_back(buildMeshCoral(0, qualityLevel > 1));
    Wd.meshes.push_back(buildMeshCoral(1, qualityLevel > 1));
    Wd.meshes.push_back(buildMeshTubes());
    Wd.meshes.push_back(buildMeshFluke());
    Wd.meshes.push_back(buildMeshShip());
    Wd.meshes.push_back(buildMeshManta());
    Wd.meshes.push_back(buildMeshFish());
    Wd.meshes.push_back(buildMeshChunk(3, 2, false, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(11, 2, false, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(29, 2, false, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(5, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(17, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(41, 3, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(9, 1, false, qualityLevel));
    Wd.meshes.push_back(buildMeshCoral(0, true));
    Wd.meshes.push_back(buildMeshCoral(1, true));
    Wd.meshes.push_back(buildMeshChunk(5, 2, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(17, 2, true, qualityLevel));
    Wd.meshes.push_back(buildMeshChunk(41, 2, true, qualityLevel));

    uint32_t v0 = 0, i0 = 0;
    for (auto& m : Wd.meshes) {
        m.v0 = v0;
        m.i0 = i0;
        v0 += m.nv;
        i0 += static_cast<uint32_t>(m.ib.size());
    }

    Wd.glintsCount = static_cast<uint32_t>(Wd.glints.size() / 8);
    Wd.bubblesCount = static_cast<uint32_t>(Wd.bubbles.size() / 8);
    Wd.fishCount = static_cast<uint32_t>(Wd.fish.size() / 8);
    Wd.mantasCount = static_cast<uint32_t>(Wd.mantas.size() / 8);
    Wd.snowCount = static_cast<uint32_t>(Wd.snow.size() / 4);

    return Wd;
}

} // namespace abyssal
