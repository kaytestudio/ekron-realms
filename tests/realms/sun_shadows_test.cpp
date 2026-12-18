// realms/SunShadows.h: r_shadows' presets and overrides, the cascade
// splits, and the cascades' fit: everything in a slice of the view lands
// inside its cascade, and moving the camera moves them in whole texels.
#include "realms/Engine.h"
#include "realms/SandboxBoot.h"
#include "realms/SunShadows.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {

int gFailures = 0;
int gChecks = 0;

#define CHECK(cond)                                                                     \
    do {                                                                                \
        ++gChecks;                                                                      \
        if (!(cond)) {                                                                  \
            ++gFailures;                                                                \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                               \
    } while (0)

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

// A point at view depth `depth` in the frustum, x and y in -1 .. 1 of its edges.
std::array<float, 3> frustumPoint(const std::array<float, 3> &eye, float yaw, float pitch, float focal, float aspect,
                                  float depth, float x, float y) {
    const std::array<float, 3> f = realms::viewForward(yaw, pitch);
    // the camera's right and up: yaw / pitch derivatives of the shader's rotation
    const std::array<float, 3> r{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const std::array<float, 3> u{r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    const float hx = depth * aspect / focal * x, hy = depth / focal * y;
    return {eye[0] + f[0] * depth + r[0] * hx + u[0] * hy, eye[1] + f[1] * depth + r[1] * hx + u[1] * hy,
            eye[2] + f[2] * depth + r[2] * hx + u[2] * hy};
}

bool insideClip(const std::array<float, 4> &c) {
    return c[0] >= -1.0f && c[0] <= 1.0f && c[1] >= -1.0f && c[1] <= 1.0f && c[2] >= -1.0f && c[2] <= 1.0f &&
           near(c[3], 1.0f);
}

} // namespace

int main() {
    using namespace realms;

    // presets
    CHECK(!resolveShadows(0, -1, -1, -1, false).enabled());
    CHECK((resolveShadows(1, -1, -1, -1, false) == ShadowSettings{2, 1024, 60.0f, false}));
    CHECK((resolveShadows(2, -1, -1, -1, false) == ShadowSettings{3, 2048, 100.0f, true}));
    CHECK((resolveShadows(3, -1, -1, -1, false) == ShadowSettings{4, 2048, 160.0f, true}));
    CHECK((resolveShadows(kNaN, -1, -1, -1, false) == resolveShadows(2, -1, -1, -1, false)));
    CHECK(resolveShadows(2, -1, -1, -1, true).size == 1024); // phones and tablets
    CHECK(resolveShadows(3, -1, -1, -1, true).size == 1024);
    CHECK(resolveShadows(2, -1, 4096, -1, true).size == 4096); // unless asked
    CHECK(mobilePlatform("android") && mobilePlatform("ios") && !mobilePlatform("desktop-linux"));
    // overrides
    CHECK(!resolveShadows(3, 0, -1, -1, false).enabled());
    CHECK(resolveShadows(2, 1, -1, -1, false).cascades == 1);
    CHECK(resolveShadows(2, 9, -1, -1, false).cascades == 4);
    CHECK((resolveShadows(0, 2, -1, -1, false) == ShadowSettings{2, 1024, 60.0f, false})); // on low
    CHECK(resolveShadows(2, -1, 3000, -1, false).size == 2048);
    CHECK(resolveShadows(2, -1, 3100, -1, false).size == 4096);
    CHECK(resolveShadows(2, -1, 100, -1, false).size == 512);
    CHECK(resolveShadows(2, -1, 1e9f, -1, false).size == 4096);
    CHECK(resolveShadows(2, -1, kNaN, kNaN, false) == resolveShadows(2, -1, -1, -1, false));
    CHECK(resolveShadows(2, -1, -1, 1, false).distance == 10.0f);
    CHECK(resolveShadows(2, -1, -1, 9999, false).distance == 500.0f);
    CHECK(resolveShadows(2, -1, -1, 75, false).distance == 75.0f);
    CHECK(!resolveShadows(0, -1, 2048, 50, false).enabled()); // the size alone doesn't turn them on

    // splits: rising, the last at the distance
    {
        const auto s = cascadeSplits(3, 100.0f);
        CHECK(s[0] > 0.15f && s[0] < s[1] && s[1] < s[2] && s[2] == 100.0f && s[3] == 100.0f);
        CHECK(s[0] < 20.0f); // the first cascade stays close for detail
        CHECK(cascadeSplits(1, 60.0f)[0] == 60.0f);
        const auto four = cascadeSplits(4, 160.0f);
        CHECK(four[0] < four[1] && four[1] < four[2] && four[2] < four[3] && four[3] == 160.0f);
    }

    // the camera's forward matches the shaders' rotation
    {
        const auto f = viewForward(0.0f, 0.0f);
        CHECK(near(f[0], 0.0f) && near(f[1], 0.0f) && near(f[2], -1.0f));
        const auto up = viewForward(0.3f, 1.2f);
        CHECK(up[1] > 0.9f);
        // the vertex shader: q = yaw then pitch rotation of p; the forward has q = (0, 0, -1)
        const float yaw = 0.7f, pitch = -0.4f;
        const auto g = viewForward(yaw, pitch);
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const float qx = cy * g[0] - sy * g[2], qy0 = g[1], qz0 = sy * g[0] + cy * g[2];
        const float qy = cp * qy0 + sp * qz0, qz = -sp * qy0 + cp * qz0;
        CHECK(near(qx, 0.0f) && near(qy, 0.0f) && near(qz, -1.0f));
    }

    // the fit: every point of each slice is inside its cascade, for any view
    {
        const ShadowSettings s = resolveShadows(3, -1, -1, -1, false);
        const float focal = 1.37638f, aspect = 16.0f / 9.0f;
        bool allInside = true;
        for (float yaw : {0.0f, 0.9f, 2.5f, -1.7f})
            for (float pitch : {0.0f, 0.6f, -1.3f}) {
                const std::array<float, 3> eye{12.0f, 1.7f, -30.0f};
                const ShadowFrame frame = fitShadowCascades(eye, yaw, pitch, focal, aspect, s);
                CHECK(frame.count == 4);
                float nearZ = 0.15f;
                for (int i = 0; i < frame.count; i++) {
                    const ShadowCascade &c = frame.cascades[size_t(i)];
                    for (float depth : {nearZ, 0.5f * (nearZ + c.farDistance), c.farDistance})
                        for (float x : {-1.0f, 0.0f, 1.0f})
                            for (float y : {-1.0f, 0.0f, 1.0f})
                                allInside = allInside &&
                                            insideClip(transformPoint(c.matrix, frustumPoint(eye, yaw, pitch, focal,
                                                                                             aspect, depth, x, y)));
                    nearZ = c.farDistance;
                }
                CHECK(near(frame.cascades[3].farDistance, 160.0f));
            }
        CHECK(allInside);
    }

    // casters towards the sun, outside the view, still land in the map
    {
        const ShadowSettings s = resolveShadows(2, -1, -1, -1, false);
        const std::array<float, 3> eye{0.0f, 1.7f, 0.0f};
        const ShadowFrame frame = fitShadowCascades(eye, 0.0f, 0.0f, 1.37638f, 1.5f, s);
        const std::array<float, 3> ground = frustumPoint(eye, 0.0f, 0.0f, 1.37638f, 1.5f, 30.0f, 0.0f, 0.0f);
        // 60 m up the sun's ray from that point: a rooftop between it and the sun
        const auto sun = shadow_detail::normalize(kSunDirection);
        const std::array<float, 3> roof{ground[0] - sun[0] * 60.0f, ground[1] - sun[1] * 60.0f,
                                        ground[2] - sun[2] * 60.0f};
        int cascade = 0;
        while (cascade < frame.count - 1 && 30.0f > frame.cascades[size_t(cascade)].farDistance) cascade++;
        const auto g = transformPoint(frame.cascades[size_t(cascade)].matrix, ground);
        const auto r = transformPoint(frame.cascades[size_t(cascade)].matrix, roof);
        CHECK(insideClip(g));
        CHECK(r[2] >= -1.0f && r[2] < g[2]);                     // in the depth range, nearer the sun
        CHECK(near(r[0], g[0], 1e-3f) && near(r[1], g[1], 1e-3f)); // on the same texel column
    }

    // stable: moving the camera moves the cascades by whole texels
    {
        const ShadowSettings s = resolveShadows(2, -1, -1, -1, false);
        const ShadowFrame a = fitShadowCascades({0.0f, 1.7f, 0.0f}, 0.4f, 0.1f, 1.37638f, 1.6f, s);
        const ShadowFrame b = fitShadowCascades({3.217f, 1.9f, -7.31f}, 0.4f, 0.1f, 1.37638f, 1.6f, s);
        const ShadowFrame turned = fitShadowCascades({0.0f, 1.7f, 0.0f}, 1.9f, -0.3f, 1.37638f, 1.6f, s);
        bool whole = true, sameSize = true;
        for (int i = 0; i < a.count; i++) {
            const auto &ma = a.cascades[size_t(i)].matrix, &mb = b.cascades[size_t(i)].matrix;
            // a texel is 2 / size in clip space
            for (int k : {12, 13}) {
                const float texels = (mb[size_t(k)] - ma[size_t(k)]) * float(s.size) / 2.0f;
                whole = whole && std::fabs(texels - std::round(texels)) < 2e-2f;
            }
            const float sa = a.cascades[size_t(i)].texelWorld, st = turned.cascades[size_t(i)].texelWorld;
            sameSize = sameSize && near(sa, st, sa * 1e-4f) &&
                       near(std::fabs(ma[0]), std::fabs(turned.cascades[size_t(i)].matrix[0]), 1e-2f);
        }
        CHECK(whole);
        CHECK(sameSize); // turning doesn't resize a cascade
        CHECK(a.cascades[0].texelWorld < a.cascades[1].texelWorld && a.cascades[1].texelWorld < a.cascades[2].texelWorld);
        CHECK(a.cascades[0].texelWorld < 0.03f); // a few centimetres near the camera
    }

    // off, and Metal's depth
    {
        CHECK(fitShadowCascades({0, 0, 0}, 0, 0, 1.4f, 1.0f, ShadowSettings{}).count == 0);
        const ShadowFrame f = fitShadowCascades({0, 1, 0}, 0.2f, 0.0f, 1.4f, 1.3f, resolveShadows(1, -1, -1, -1, false));
        const auto metal = zeroToOneDepth(f.cascades[0].matrix);
        const std::array<float, 3> p{1.0f, 0.5f, -4.0f};
        const auto gl = transformPoint(f.cascades[0].matrix, p), mt = transformPoint(metal, p);
        CHECK(near(mt[2], gl[2] * 0.5f + 0.5f) && near(mt[0], gl[0]) && near(mt[1], gl[1]));
    }

    // the cvars, on the shared list and saved
    {
        Engine engine;
        EngineConfig cfg;
        cfg.backend = BackendPreference::Native;
        CHECK(engine.init(cfg));
        sandbox::registerSharedCvars(engine, "desktop-linux");
        for (const char *name : {"r_shadows", "r_shadowsize", "r_shadowdistance"})
            CHECK(engine.hasCvar(name) && (engine.cvarFlags(name) & REALMS_CVAR_ARCHIVE));
        CHECK(shadowsFromCvars(engine, false) == resolveShadows(2, -1, -1, -1, false));
        engine.executeNow("r_quality 0");
        CHECK(!shadowsFromCvars(engine, false).enabled());
        engine.executeNow("r_shadows 1");
        engine.executeNow("r_shadowdistance 40");
        const ShadowSettings s = shadowsFromCvars(engine, false);
        CHECK(s.cascades == 1 && s.distance == 40.0f && s.size == 1024);
    }

    std::printf("[realms] sun shadows: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
