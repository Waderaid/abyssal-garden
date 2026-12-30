#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <vector>

namespace abyssal {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTau = 6.28318530717958647692f;

// World grid constants (matching source/src/math.js)
constexpr int kNX = 512;
constexpr int kNY = 80;
constexpr int kNZ = 512;
constexpr float kVS = 0.75f;
constexpr float kOX = -192.0f;
constexpr float kOY = -56.0f;
constexpr float kOZ = -192.0f;
constexpr int kCells = 16;
constexpr float kCellW = 24.0f;
constexpr int kNChunk = 7;

// Collision brick grid (matching source/src/main.js)
constexpr int kCO = 52;
constexpr int kCN = 102;

inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline int clampi(int x, int a, int b) { return x < a ? a : (x > b ? b : x); }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline float fractf(float x) { return x - std::floor(x); }
inline float sstep(float a, float b, float x) {
    float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};

// Exact mulberry32-style deterministic PRNG from math.js
class Rng {
public:
    explicit Rng(int32_t seed = 20261110) : state_(static_cast<uint32_t>(seed)) {}

    void rseed(int32_t s) {
        state_ = static_cast<uint32_t>(20261110u + static_cast<uint32_t>(s) * 7919u);
    }

    float next() {
        state_ = state_ + 0x6D2B79F5u;
        uint32_t t = (state_ ^ (state_ >> 15)) * (1u | state_);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return static_cast<float>(t ^ (t >> 14)) / 4294967296.0f;
    }

    float rr(float a, float b) { return a + (b - a) * next(); }

    Quat qRand() {
        float x = rr(-1.0f, 1.0f), y = rr(-1.0f, 1.0f), z = rr(-1.0f, 1.0f), w = rr(-1.0f, 1.0f);
        float l = std::sqrt(x * x + y * y + z * z + w * w);
        if (l < 1e-6f) l = 1.0f;
        return {x / l, y / l, z / l, w / l};
    }

private:
    uint32_t state_;
};

inline float ihash(int32_t x, int32_t y, int32_t z) {
    uint32_t ux = static_cast<uint32_t>(x);
    uint32_t uy = static_cast<uint32_t>(y);
    uint32_t uz = static_cast<uint32_t>(z);
    uint32_t h = ux * 374761393u + uy * 668265263u + uz * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>(h ^ (h >> 16)) / 4294967296.0f;
}

inline float vnoise(float x, float y, float z) {
    int32_t ix = static_cast<int32_t>(std::floor(x));
    int32_t iy = static_cast<int32_t>(std::floor(y));
    int32_t iz = static_cast<int32_t>(std::floor(z));
    float fx = x - ix, fy = y - iy, fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = mixf(
        mixf(ihash(ix, iy, iz), ihash(ix + 1, iy, iz), fx),
        mixf(ihash(ix, iy + 1, iz), ihash(ix + 1, iy + 1, iz), fx),
        fy);
    float b = mixf(
        mixf(ihash(ix, iy, iz + 1), ihash(ix + 1, iy, iz + 1), fx),
        mixf(ihash(ix, iy + 1, iz + 1), ihash(ix + 1, iy + 1, iz + 1), fx),
        fy);
    return mixf(a, b, fz);
}

inline float fbm(float x, float y, float z, int o = 4) {
    float a = 0.5f, s = 0.0f;
    for (int i = 0; i < o; ++i) {
        s += a * vnoise(x, y, z);
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 31.7f;
        z = z * 2.03f + 5.3f;
        a *= 0.5f;
    }
    return s / (1.0f - 2.0f * a);
}

inline Quat qAxis(float x, float y, float z, float a) {
    float l = std::sqrt(x * x + y * y + z * z);
    if (l < 1e-6f) l = 1.0f;
    float s = std::sin(a * 0.5f) / l;
    return {x * s, y * s, z * s, std::cos(a * 0.5f)};
}

inline Quat qMul(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

inline Quat qFromY(float nx, float ny, float nz) {
    if (ny < -0.9999f) return {1.0f, 0.0f, 0.0f, 0.0f};
    float qx = nz, qy = 0.0f, qz = -nx, qw = 1.0f + ny;
    float l = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (l < 1e-6f) l = 1.0f;
    return {qx / l, qy / l, qz / l, qw / l};
}

// Trilinear sampler over a scalar grid
struct GridSampler {
    const float* D = nullptr;
    int nx = 0, ny = 0, nz = 0;

    float operator()(float x, float y, float z) const {
        x = clampf(x, 0.0f, static_cast<float>(nx) - 1.001f);
        y = clampf(y, 0.0f, static_cast<float>(ny) - 1.001f);
        z = clampf(z, 0.0f, static_cast<float>(nz) - 1.001f);
        int ix = static_cast<int>(x);
        int iy = static_cast<int>(y);
        int iz = static_cast<int>(z);
        float fx = x - ix, fy = y - iy, fz = z - iz;
        size_t sl = static_cast<size_t>(nx) * static_cast<size_t>(ny);
        size_t i = static_cast<size_t>(ix) + static_cast<size_t>(nx) * static_cast<size_t>(iy) + sl * static_cast<size_t>(iz);
        float a = mixf(
            mixf(D[i], D[i + 1], fx),
            mixf(D[i + nx], D[i + nx + 1], fx),
            fy);
        float b = mixf(
            mixf(D[i + sl], D[i + sl + 1], fx),
            mixf(D[i + sl + nx], D[i + sl + nx + 1], fx),
            fy);
        return mixf(a, b, fz);
    }
};

struct SurfaceNetsResult {
    std::vector<float> pos;     // 3 * nv
    std::vector<uint32_t> idx;  // ni
    uint32_t nv = 0;
    uint32_t ni = 0;
};

// Naive surface nets (exact port from math.js)
inline SurfaceNetsResult surfaceNets(const float* D, int nx, int ny, int nz) {
    SurfaceNetsResult out;
    out.pos.reserve(1u << 18);
    out.idx.reserve(1u << 19);
    const size_t sl = static_cast<size_t>(nx) * static_cast<size_t>(ny);
    std::vector<int32_t> cur(sl, 0), prev(sl, 0);

    for (int z = 0; z < nz - 1; ++z) {
        for (int y = 0; y < ny - 1; ++y) {
            size_t i0 = static_cast<size_t>(nx) * (static_cast<size_t>(y) + static_cast<size_t>(ny) * static_cast<size_t>(z));
            for (int x = 0; x < nx - 1; ++x, ++i0) {
                float d0 = D[i0];
                float d1 = D[i0 + 1];
                float d2 = D[i0 + nx];
                float d3 = D[i0 + nx + 1];
                float d4 = D[i0 + sl];
                float d5 = D[i0 + sl + 1];
                float d6 = D[i0 + sl + nx];
                float d7 = D[i0 + sl + nx + 1];
                uint32_t m = (d0 > 0) | ((d1 > 0) << 1) | ((d2 > 0) << 2) | ((d3 > 0) << 3) |
                             ((d4 > 0) << 4) | ((d5 > 0) << 5) | ((d6 > 0) << 6) | ((d7 > 0) << 7);
                if (m == 0 || m == 255) continue;

                float sx = 0.0f, sy = 0.0f, sz = 0.0f;
                int n = 0;
                if ((d0 > 0) != (d1 > 0)) { sx += d0 / (d0 - d1); ++n; }
                if ((d2 > 0) != (d3 > 0)) { sx += d2 / (d2 - d3); sy += 1.0f; ++n; }
                if ((d4 > 0) != (d5 > 0)) { sx += d4 / (d4 - d5); sz += 1.0f; ++n; }
                if ((d6 > 0) != (d7 > 0)) { sx += d6 / (d6 - d7); sy += 1.0f; sz += 1.0f; ++n; }

                if ((d0 > 0) != (d2 > 0)) { sy += d0 / (d0 - d2); ++n; }
                if ((d1 > 0) != (d3 > 0)) { sy += d1 / (d1 - d3); sx += 1.0f; ++n; }
                if ((d4 > 0) != (d6 > 0)) { sy += d4 / (d4 - d6); sz += 1.0f; ++n; }
                if ((d5 > 0) != (d7 > 0)) { sy += d5 / (d5 - d7); sx += 1.0f; sz += 1.0f; ++n; }

                if ((d0 > 0) != (d4 > 0)) { sz += d0 / (d0 - d4); ++n; }
                if ((d1 > 0) != (d5 > 0)) { sz += d1 / (d1 - d5); sx += 1.0f; ++n; }
                if ((d2 > 0) != (d6 > 0)) { sz += d2 / (d2 - d6); sy += 1.0f; ++n; }
                if ((d3 > 0) != (d7 > 0)) { sz += d3 / (d3 - d7); sx += 1.0f; sy += 1.0f; ++n; }

                uint32_t vi = out.nv++;
                float invN = n > 0 ? 1.0f / static_cast<float>(n) : 0.0f;
                out.pos.push_back(static_cast<float>(x) + sx * invN);
                out.pos.push_back(static_cast<float>(y) + sy * invN);
                out.pos.push_back(static_cast<float>(z) + sz * invN);

                int ci = x + nx * y;
                cur[ci] = static_cast<int32_t>(vi);
                bool s0 = d0 > 0.0f;

                if ((d1 > 0.0f) != s0 && y > 0 && z > 0) {
                    uint32_t a = vi, b = static_cast<uint32_t>(cur[ci - nx]),
                             c = static_cast<uint32_t>(prev[ci - nx]), d = static_cast<uint32_t>(prev[ci]);
                    if (s0) {
                        out.idx.push_back(a); out.idx.push_back(b); out.idx.push_back(c);
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(d);
                    } else {
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(b);
                        out.idx.push_back(a); out.idx.push_back(d); out.idx.push_back(c);
                    }
                }
                if ((d2 > 0.0f) != s0 && x > 0 && z > 0) {
                    uint32_t a = vi, b = static_cast<uint32_t>(prev[ci]),
                             c = static_cast<uint32_t>(prev[ci - 1]), d = static_cast<uint32_t>(cur[ci - 1]);
                    if (s0) {
                        out.idx.push_back(a); out.idx.push_back(b); out.idx.push_back(c);
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(d);
                    } else {
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(b);
                        out.idx.push_back(a); out.idx.push_back(d); out.idx.push_back(c);
                    }
                }
                if ((d4 > 0.0f) != s0 && x > 0 && y > 0) {
                    uint32_t a = vi, b = static_cast<uint32_t>(cur[ci - 1]),
                             c = static_cast<uint32_t>(cur[ci - 1 - nx]), d = static_cast<uint32_t>(cur[ci - nx]);
                    if (s0) {
                        out.idx.push_back(a); out.idx.push_back(b); out.idx.push_back(c);
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(d);
                    } else {
                        out.idx.push_back(a); out.idx.push_back(c); out.idx.push_back(b);
                        out.idx.push_back(a); out.idx.push_back(d); out.idx.push_back(c);
                    }
                }
            }
        }
        cur.swap(prev);
    }
    out.ni = static_cast<uint32_t>(out.idx.size());
    return out;
}

// Solid vertex format: float3 pos (12 bytes) + snorm8x4 normal+aux (4 bytes) = 16 bytes
struct BuiltMesh {
    std::vector<uint8_t> vb;
    std::vector<uint32_t> ib;
    uint32_t nv = 0;
    uint32_t v0 = 0;
    uint32_t i0 = 0;
};

class MeshBuilder {
public:
    std::vector<float> p;
    std::vector<uint32_t> idx;
    std::vector<float> aux;

    uint32_t v(float x, float y, float z, float a = 1.0f) {
        p.push_back(x);
        p.push_back(y);
        p.push_back(z);
        aux.push_back(a);
        return static_cast<uint32_t>(aux.size() - 1);
    }

    void tri(uint32_t a, uint32_t b, uint32_t c) {
        idx.push_back(a);
        idx.push_back(b);
        idx.push_back(c);
    }

    void quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        idx.push_back(a);
        idx.push_back(b);
        idx.push_back(c);
        idx.push_back(a);
        idx.push_back(c);
        idx.push_back(d);
    }

    void sweep(const std::vector<Vec3>& pts,
               const std::function<float(int)>& wFn,
               const std::function<float(int)>& hFn,
               const std::function<Vec3(const Vec3&, int)>& upFn,
               bool caps = true) {
        std::vector<std::array<uint32_t, 8>> rings;
        rings.reserve(pts.size());
        const int nPts = static_cast<int>(pts.size());
        for (int k = 0; k < nPts; ++k) {
            const Vec3& pt = pts[k];
            const Vec3& a = pts[std::max(k - 1, 0)];
            const Vec3& b = pts[std::min(k + 1, nPts - 1)];
            float tx = b.x - a.x, ty = b.y - a.y, tz = b.z - a.z;
            float tl = std::sqrt(tx * tx + ty * ty + tz * tz);
            if (tl < 1e-6f) tl = 1.0f;
            tx /= tl; ty /= tl; tz /= tl;
            Vec3 u0 = upFn ? upFn(pt, k) : Vec3{0.0f, 1.0f, 0.0f};
            float sx = u0.y * tz - u0.z * ty;
            float sy = u0.z * tx - u0.x * tz;
            float sz = u0.x * ty - u0.y * tx;
            float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
            if (sl < 1e-6f) sl = 1.0f;
            sx /= sl; sy /= sl; sz /= sl;
            float ux = ty * sz - tz * sy;
            float uy = tz * sx - tx * sz;
            float uz = tx * sy - ty * sx;
            float ww = wFn(k) * 0.5f;
            float hh = hFn(k) * 0.5f;
            constexpr float signs[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            std::array<Vec3, 4> c;
            for (int s = 0; s < 4; ++s) {
                float e = signs[s][0], f = signs[s][1];
                c[s] = {
                    pt.x + sx * e * ww + ux * f * hh,
                    pt.y + sy * e * ww + uy * f * hh,
                    pt.z + sz * e * ww + uz * f * hh,
                };
            }
            std::array<uint32_t, 8> r{};
            for (int s = 0; s < 4; ++s) {
                r[s * 2] = v(c[s].x, c[s].y, c[s].z);
                r[s * 2 + 1] = v(c[(s + 1) % 4].x, c[(s + 1) % 4].y, c[(s + 1) % 4].z);
            }
            rings.push_back(r);
            if (caps && (k == 0 || k == nPts - 1)) {
                uint32_t q[4];
                for (int s = 0; s < 4; ++s) q[s] = v(c[s].x, c[s].y, c[s].z);
                if (k == 0) quad(q[0], q[1], q[2], q[3]);
                else quad(q[3], q[2], q[1], q[0]);
            }
        }
        for (int k = 0; k < nPts - 1; ++k) {
            for (int s = 0; s < 4; ++s) {
                quad(rings[k][s * 2], rings[k + 1][s * 2], rings[k + 1][s * 2 + 1], rings[k][s * 2 + 1]);
            }
        }
    }

    void sweepConst(const std::vector<Vec3>& pts, float w, float h,
                    const std::function<Vec3(const Vec3&, int)>& upFn, bool caps = true) {
        sweep(pts, [w](int) { return w; }, [h](int) { return h; }, upFn, caps);
    }

    void tube(const std::vector<Vec3>& pts,
              const std::function<float(int)>& radFn,
              int sides = 6, bool capEnd = true,
              const std::function<float(int)>& auxFn = nullptr) {
        const int nPts = static_cast<int>(pts.size());
        std::vector<std::vector<uint32_t>> rings;
        rings.reserve(nPts);
        float ux = 0.31f, uy = 0.9f, uz = 0.3f;
        for (int k = 0; k < nPts; ++k) {
            const Vec3& pt = pts[k];
            const Vec3& a = pts[std::max(k - 1, 0)];
            const Vec3& b = pts[std::min(k + 1, nPts - 1)];
            float tx = b.x - a.x, ty = b.y - a.y, tz = b.z - a.z;
            float tl = std::sqrt(tx * tx + ty * ty + tz * tz);
            if (tl < 1e-6f) tl = 1.0f;
            tx /= tl; ty /= tl; tz /= tl;
            float sx = uy * tz - uz * ty;
            float sy = uz * tx - ux * tz;
            float sz = ux * ty - uy * tx;
            float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
            if (sl < 1e-6f) sl = 1.0f;
            sx /= sl; sy /= sl; sz /= sl;
            ux = ty * sz - tz * sy;
            uy = tz * sx - tx * sz;
            uz = tx * sy - ty * sx;
            float r = radFn(k);
            float av = auxFn ? auxFn(k) : std::min(1.0f, 0.35f + 0.65f * k / std::max(nPts - 1, 1));
            std::vector<uint32_t> ring;
            ring.reserve(sides);
            for (int s = 0; s < sides; ++s) {
                float an = static_cast<float>(s) / sides * kTau;
                float ca = std::cos(an), sa = std::sin(an);
                ring.push_back(v(
                    pt.x + (sx * ca + ux * sa) * r,
                    pt.y + (sy * ca + uy * sa) * r,
                    pt.z + (sz * ca + uz * sa) * r,
                    av));
            }
            rings.push_back(std::move(ring));
        }
        for (int k = 0; k < nPts - 1; ++k) {
            for (int s = 0; s < sides; ++s) {
                int s2 = (s + 1) % sides;
                quad(rings[k][s], rings[k][s2], rings[k + 1][s2], rings[k + 1][s]);
            }
        }
        if (capEnd && nPts > 0) {
            const Vec3& e = pts[nPts - 1];
            float av = auxFn ? auxFn(nPts - 1) : 1.0f;
            uint32_t c = v(e.x, e.y, e.z, av);
            const auto& r = rings[nPts - 1];
            for (int s = 0; s < sides; ++s) {
                tri(r[s], r[(s + 1) % sides], c);
            }
        }
    }

    BuiltMesh build() const {
        const uint32_t n = static_cast<uint32_t>(aux.size());
        std::vector<float> N(n * 3, 0.0f);
        for (size_t t = 0; t + 2 < idx.size(); t += 3) {
            uint32_t a = idx[t] * 3, b = idx[t + 1] * 3, c = idx[t + 2] * 3;
            float ux = p[b] - p[a], uy = p[b + 1] - p[a + 1], uz = p[b + 2] - p[a + 2];
            float vx = p[c] - p[a], vy = p[c + 1] - p[a + 1], vz = p[c + 2] - p[a + 2];
            float nx = uy * vz - uz * vy;
            float ny = uz * vx - ux * vz;
            float nz = ux * vy - uy * vx;
            for (uint32_t k : {a, b, c}) {
                N[k] += nx;
                N[k + 1] += ny;
                N[k + 2] += nz;
            }
        }
        BuiltMesh out;
        out.nv = n;
        out.vb.resize(static_cast<size_t>(n) * 16);
        out.ib = idx;
        for (uint32_t k = 0; k < n; ++k) {
            float nx = N[k * 3], ny = N[k * 3 + 1], nz = N[k * 3 + 2];
            float l = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (l < 1e-6f) {
                nx = 0.0f; ny = 1.0f; nz = 0.0f; l = 1.0f;
            }
            float pos[3] = {p[k * 3], p[k * 3 + 1], p[k * 3 + 2]};
            int8_t snorm[4] = {
                static_cast<int8_t>(std::lround(clampf(nx / l, -1.0f, 1.0f) * 127.0f)),
                static_cast<int8_t>(std::lround(clampf(ny / l, -1.0f, 1.0f) * 127.0f)),
                static_cast<int8_t>(std::lround(clampf(nz / l, -1.0f, 1.0f) * 127.0f)),
                static_cast<int8_t>(std::lround(clampf(aux[k], -1.0f, 1.0f) * 127.0f)),
            };
            std::memcpy(&out.vb[k * 16], pos, 12);
            std::memcpy(&out.vb[k * 16 + 12], snorm, 4);
        }
        return out;
    }
};

inline MeshBuilder icosphere(int sub, const std::function<Vec3(float, float, float)>& fn) {
    MeshBuilder m;
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<Vec3> V = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1},
    };
    for (auto& v : V) {
        float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        v.x /= l; v.y /= l; v.z /= l;
    }
    std::vector<std::array<uint32_t, 3>> F = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1},
    };
    for (int s = 0; s < sub; ++s) {
        std::unordered_map<uint64_t, uint32_t> cache;
        std::vector<std::array<uint32_t, 3>> F2;
        F2.reserve(F.size() * 4);
        auto mid = [&](uint32_t a, uint32_t b) -> uint32_t {
            uint64_t key = a < b ? (static_cast<uint64_t>(a) << 16) | b : (static_cast<uint64_t>(b) << 16) | a;
            auto it = cache.find(key);
            if (it != cache.end()) return it->second;
            Vec3 p = {V[a].x + V[b].x, V[a].y + V[b].y, V[a].z + V[b].z};
            float l = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            p.x /= l; p.y /= l; p.z /= l;
            uint32_t r = static_cast<uint32_t>(V.size());
            V.push_back(p);
            cache[key] = r;
            return r;
        };
        for (const auto& f : F) {
            uint32_t ab = mid(f[0], f[1]), bc = mid(f[1], f[2]), ca = mid(f[2], f[0]);
            F2.push_back({f[0], ab, ca});
            F2.push_back({f[1], bc, ab});
            F2.push_back({f[2], ca, bc});
            F2.push_back({ab, bc, ca});
        }
        F.swap(F2);
    }
    for (const auto& v : V) {
        Vec3 p = fn ? fn(v.x, v.y, v.z) : v;
        m.v(p.x, p.y, p.z);
    }
    for (const auto& f : F) m.tri(f[0], f[1], f[2]);
    return m;
}

} // namespace abyssal
