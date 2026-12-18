#pragma once
// Sun shadows in the city: cascaded shadow maps. Every client draws the
// world, the city model and the cars from the sun into a depth texture array
// (one layer per cascade) before the view, and the scene shaders look the
// pixel up in it to dim the sunlight (desktop kWorldFrag, Android fragment,
// iOS sandboxFragment). Quake 2 maps keep their lightmaps, which have the
// shadows in them already.
//
// r_quality picks the cascades, the size of a layer and how far shadows
// reach; the cvars default to -1, "what r_quality says":
//   r_shadows        0 off, 1 .. 4 cascades
//   r_shadowsize     the side of a layer in texels, 512 .. 4096
//   r_shadowdistance metres from the eye where shadows end, 10 .. 500
// Phones and tablets get layers of at most 1024 texels unless r_shadowsize
// says otherwise.
//
// The cascades are spheres around slices of the view frustum, of a size
// that only depends on the slice and the field of view, moved in whole
// shadow-map texels: turning or walking doesn't make the shadow edges crawl.

#include "realms/Engine.h"
#include "realms/GraphicsQuality.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace realms {

constexpr int kMaxShadowCascades = 4;

// The direction the city's sunlight travels (the shaders' uLightDirection).
constexpr std::array<float, 3> kSunDirection{-0.45f, -1.0f, -0.25f};

// How far behind a cascade (towards the sun) casters are still drawn, metres:
// tall buildings outside the view still throw their shadows into it.
constexpr float kShadowCasterReach = 120.0f;

struct ShadowSettings {
    int cascades = 0;      // 0: no shadows
    int size = 0;          // texels per side of a layer
    float distance = 0.0f; // metres from the eye where they end
    bool soft = false;     // 3x3 filtered lookups instead of one
    bool enabled() const { return cascades > 0 && size > 0 && distance > 0.0f; }
    bool operator==(const ShadowSettings &o) const {
        return cascades == o.cascades && size == o.size && distance == o.distance && soft == o.soft;
    }
};

inline bool mobilePlatform(const std::string &platform) { return platform == "android" || platform == "ios"; }

// The power of two nearest to v within 512 .. 4096.
inline int shadowMapSize(float v) {
    if (!std::isfinite(v)) return 2048;
    const float clamped = std::clamp(v, 512.0f, 4096.0f);
    int best = 512;
    for (int size = 1024; size <= 4096; size *= 2)
        if (std::fabs(float(size) - clamped) < std::fabs(float(best) - clamped)) best = size;
    return best;
}

// The preset, then the overrides (negative or not a number: the preset's).
inline ShadowSettings resolveShadows(float quality, float shadows, float size, float distance, bool mobile) {
    const auto set = [](float v) { return std::isfinite(v) && v >= 0.0f; };
    ShadowSettings s;
    switch (clampQuality(quality)) {
    case kQualityLow: break;
    case kQualityMedium: s = {2, 1024, 60.0f, false}; break;
    case kQualityHigh: s = {3, 2048, 100.0f, true}; break;
    default: s = {4, 2048, 160.0f, true}; break;
    }
    if (mobile) s.size = std::min(s.size, 1024);
    if (set(shadows)) {
        const int cascades = std::clamp(int(std::lround(shadows)), 0, kMaxShadowCascades);
        if (cascades == 0) return ShadowSettings{};
        if (!s.enabled()) s = {cascades, 1024, 60.0f, false}; // asked for on low: medium's size and reach
        s.cascades = cascades;
    }
    if (!s.enabled()) return ShadowSettings{};
    if (set(size) && size > 0.0f) s.size = shadowMapSize(size);
    if (set(distance) && distance > 0.0f) s.distance = std::clamp(distance, 10.0f, 500.0f);
    return s;
}

inline void registerShadowCvars(Engine &engine) {
    engine.registerCvar("r_shadows", "-1", REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_shadowsize", "-1", REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_shadowdistance", "-1", REALMS_CVAR_ARCHIVE);
}

inline ShadowSettings shadowsFromCvars(const Engine &engine, bool mobile) {
    return resolveShadows(engine.cvarFloat("r_quality", float(kQualityHigh)), engine.cvarFloat("r_shadows", -1.0f),
                          engine.cvarFloat("r_shadowsize", -1.0f), engine.cvarFloat("r_shadowdistance", -1.0f), mobile);
}

// Where each cascade ends (view depth, metres): between even and
// logarithmic steps from nearPlane to distance; the last one is distance.
inline std::array<float, kMaxShadowCascades> cascadeSplits(int cascades, float distance, float nearPlane = 0.15f,
                                                           float lambda = 0.8f) {
    std::array<float, kMaxShadowCascades> out{};
    const int n = std::clamp(cascades, 1, kMaxShadowCascades);
    const float nearZ = std::max(nearPlane, 0.01f), farZ = std::max(distance, nearZ * 2.0f);
    for (int i = 1; i <= n; i++) {
        const float t = float(i) / float(n);
        const float logSplit = nearZ * std::pow(farZ / nearZ, t);
        const float evenSplit = nearZ + (farZ - nearZ) * t;
        out[size_t(i - 1)] = lambda * logSplit + (1.0f - lambda) * evenSplit;
    }
    out[size_t(n - 1)] = farZ;
    for (int i = n; i < kMaxShadowCascades; i++) out[size_t(i)] = farZ;
    return out;
}

// The direction the camera looks (the shaders' yaw / pitch; positive pitch is up).
inline std::array<float, 3> viewForward(float yaw, float pitch) {
    const float cp = std::cos(pitch);
    return {-std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
}

struct ShadowCascade {
    // world -> clip space of the cascade, column-major; depth -1 .. 1 as in
    // OpenGL (zeroToOneDepth() for Metal)
    std::array<float, 16> matrix{};
    float farDistance = 0.0f; // the view depth where the cascade ends
    float texelWorld = 0.0f;  // metres per shadow-map texel, for the normal offset
};

struct ShadowFrame {
    int count = 0; // 0: no shadows this frame
    std::array<ShadowCascade, kMaxShadowCascades> cascades{};
    std::array<float, 3> forward{0.0f, 0.0f, -1.0f}; // the camera's, for picking the cascade
};

namespace shadow_detail {
inline std::array<float, 3> normalize(std::array<float, 3> v) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return l > 1e-12f ? std::array<float, 3>{v[0] / l, v[1] / l, v[2] / l} : std::array<float, 3>{0.0f, -1.0f, 0.0f};
}
inline std::array<float, 3> cross(std::array<float, 3> a, std::array<float, 3> b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline float dot(std::array<float, 3> a, std::array<float, 3> b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
} // namespace shadow_detail

// The cascades for a camera at eye looking along yaw / pitch with the
// projection's focal length (realms/ViewFov.h) and aspect (width / height).
inline ShadowFrame fitShadowCascades(const std::array<float, 3> &eye, float yaw, float pitch, float focal, float aspect,
                                     const ShadowSettings &settings,
                                     const std::array<float, 3> &sunDirection = kSunDirection,
                                     float casterReach = kShadowCasterReach) {
    using namespace shadow_detail;
    ShadowFrame frame;
    if (!settings.enabled()) return frame;
    frame.count = std::clamp(settings.cascades, 1, kMaxShadowCascades);
    frame.forward = viewForward(yaw, pitch);
    const std::array<float, 3> fwd = normalize(sunDirection);
    const std::array<float, 3> upRef = std::fabs(fwd[1]) > 0.99f ? std::array<float, 3>{0.0f, 0.0f, 1.0f}
                                                                  : std::array<float, 3>{0.0f, 1.0f, 0.0f};
    const std::array<float, 3> right = normalize(cross(upRef, fwd));
    const std::array<float, 3> up = cross(fwd, right);
    const float f = std::isfinite(focal) && focal > 0.01f ? focal : 1.0f;
    const float a = std::isfinite(aspect) && aspect > 0.01f ? aspect : 1.0f;
    const float k2 = (a * a + 1.0f) / (f * f); // squared slope of the frustum's corners
    const std::array<float, kMaxShadowCascades> splits = cascadeSplits(frame.count, settings.distance);
    float nearZ = 0.0f;
    for (int i = 0; i < frame.count; i++) {
        const float farZ = splits[size_t(i)];
        // the smallest sphere around the slice whose centre is on the view axis
        const float centre = std::min(farZ, 0.5f * (nearZ + farZ) * (1.0f + k2));
        float radius = std::max(std::sqrt((farZ - centre) * (farZ - centre) + farZ * farZ * k2),
                                std::sqrt((centre - nearZ) * (centre - nearZ) + nearZ * nearZ * k2));
        radius = std::ceil(radius * 16.0f) / 16.0f;
        const float texel = 2.0f * radius / float(settings.size);
        const std::array<float, 3> c{eye[0] + frame.forward[0] * centre, eye[1] + frame.forward[1] * centre,
                                     eye[2] + frame.forward[2] * centre};
        const float cx = std::round(dot(right, c) / texel) * texel; // whole texels
        const float cy = std::round(dot(up, c) / texel) * texel;
        const float cz = dot(fwd, c);
        const float zMin = cz - radius - std::max(casterReach, 0.0f), zMax = cz + radius;
        const float zScale = 2.0f / (zMax - zMin);
        std::array<float, 16> &m = frame.cascades[size_t(i)].matrix;
        for (int col = 0; col < 3; col++) {
            m[size_t(col * 4 + 0)] = right[size_t(col)] / radius;
            m[size_t(col * 4 + 1)] = up[size_t(col)] / radius;
            m[size_t(col * 4 + 2)] = fwd[size_t(col)] * zScale;
            m[size_t(col * 4 + 3)] = 0.0f;
        }
        m[12] = -cx / radius;
        m[13] = -cy / radius;
        m[14] = -zMin * zScale - 1.0f;
        m[15] = 1.0f;
        frame.cascades[size_t(i)].farDistance = farZ;
        frame.cascades[size_t(i)].texelWorld = texel;
        nearZ = farZ;
    }
    return frame;
}

// The same matrix with depth 0 .. 1 (Metal) instead of -1 .. 1.
inline std::array<float, 16> zeroToOneDepth(const std::array<float, 16> &m) {
    std::array<float, 16> out = m;
    for (int col = 0; col < 4; col++) out[size_t(col * 4 + 2)] = 0.5f * m[size_t(col * 4 + 2)] + 0.5f * m[size_t(col * 4 + 3)];
    return out;
}

// m * (p, 1), for the tests and the clients' culling.
inline std::array<float, 4> transformPoint(const std::array<float, 16> &m, const std::array<float, 3> &p) {
    std::array<float, 4> out{};
    for (int row = 0; row < 4; row++)
        out[size_t(row)] = m[size_t(row)] * p[0] + m[size_t(4 + row)] * p[1] + m[size_t(8 + row)] * p[2] + m[size_t(12 + row)];
    return out;
}

// The shaders' constant depth bias (shadow-map depth, 0 .. 1) and how many
// texels the lookup moves along the normal.
constexpr float kShadowDepthBias = 0.0004f;
constexpr float kShadowNormalOffset = 1.5f;

} // namespace realms
