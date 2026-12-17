// realms/GraphicsQuality.h: r_quality's presets, the r_hdr / r_exposure /
// r_grade / r_vignette overrides, and the tone curve, grade and vignette the
// post-process shaders compute.
#include "realms/Engine.h"
#include "realms/GraphicsQuality.h"
#include "realms/SandboxBoot.h"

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
// x87 (the Windows 98 build) keeps extra precision, so two equal-looking
// computations can differ in the last bits
bool near3(const std::array<float, 3> &a, const std::array<float, 3> &b) {
    return near(a[0], b[0], 1e-5f) && near(a[1], b[1], 1e-5f) && near(a[2], b[2], 1e-5f);
}
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

} // namespace

int main() {
    using namespace realms;

    // presets
    CHECK(defaultQuality("handheld-linux") == kQualityLow);
    CHECK(defaultQuality("desktop-linux") == kQualityHigh);
    CHECK(defaultQuality("desktop-windows") == kQualityHigh);
    CHECK(defaultQuality("android") == kQualityHigh && defaultQuality("ios") == kQualityHigh);
    CHECK(clampQuality(kNaN) == kQualityHigh);
    CHECK(clampQuality(-3.0f) == kQualityLow && clampQuality(9.0f) == kQualityUltra);
    CHECK(clampQuality(1.4f) == kQualityMedium && clampQuality(2.6f) == kQualityUltra);

    // the tone curve: black stays black, mid grey stays mid grey, it only
    // rises, stays within 0 .. 1 and rolls the highlights off
    CHECK(filmicTonemap(0.0f) == 0.0f);
    CHECK(filmicTonemap(-1.0f) == 0.0f && filmicTonemap(kNaN) == 0.0f && filmicTonemap(0.18f, kNaN) == 0.0f);
    CHECK(filmicTonemap(std::numeric_limits<float>::infinity()) == 1.0f);
    CHECK(near(filmicTonemap(0.18f), 0.18f, 1e-3f));
    float last = -1.0f;
    bool rising = true, bounded = true;
    for (float x = 0.0f; x < 3.5f; x += 0.01f) {
        const float y = filmicTonemap(x);
        rising = rising && y > last;
        bounded = bounded && y >= 0.0f && y <= 1.0f;
        last = y;
    }
    CHECK(rising && bounded);
    CHECK(filmicTonemap(1.0f) > 0.55f && filmicTonemap(1.0f) < 0.7f); // white surfaces under the sun
    CHECK(filmicTonemap(2.0f) > 0.8f && filmicTonemap(2.0f) < 0.9f);  // Quake 2's overbright lightmaps
    CHECK(filmicTonemap(4.0f) == 1.0f && filmicTonemap(100.0f) == 1.0f);
    CHECK(filmicTonemap(0.01f) > 0.0095f && filmicTonemap(0.01f) < 0.0125f); // a slight toe only
    CHECK(filmicTonemap(0.18f, 2.0f) > filmicTonemap(0.18f) && filmicTonemap(0.18f, 0.5f) < filmicTonemap(0.18f));
    CHECK(filmicTonemap(0.18f, -1.0f) == 0.0f);

    // the grade: off returns the colour, on warms the light and cools the dark
    {
        const std::array<float, 3> grey{0.5f, 0.5f, 0.5f}, dark{0.03f, 0.03f, 0.03f};
        CHECK(gradeColor(grey, 0.0f) == grey);
        CHECK(gradeColor(grey, kNaN) == grey);
        const auto warm = gradeColor(grey, 1.0f);
        CHECK(warm[0] > warm[1] && warm[1] > warm[2]);
        const auto cool = gradeColor(dark, 1.0f);
        CHECK(cool[2] > cool[1] && cool[2] > cool[0]);
        const auto half = gradeColor(grey, 0.5f);
        CHECK(near(half[0], (grey[0] + warm[0]) * 0.5f) && near(half[2], (grey[2] + warm[2]) * 0.5f));
        CHECK(near3(gradeColor(grey, 7.0f), warm));
        const auto red = gradeColor({0.6f, 0.2f, 0.1f}, 1.0f); // more saturated
        CHECK(red[0] - red[2] > 0.6f - 0.1f);
        bool inside = true;
        for (float r = 0.0f; r <= 1.0f; r += 0.125f)
            for (float g = 0.0f; g <= 1.0f; g += 0.125f)
                for (float b = 0.0f; b <= 1.0f; b += 0.125f) {
                    const auto c = gradeColor({r, g, b}, 1.0f);
                    for (float v : c) inside = inside && v >= 0.0f && v <= 1.0f;
                }
        CHECK(inside);
    }

    // the vignette: nothing in the middle, 35% darker in the corners at full strength
    CHECK(vignetteFactor(0.5f, 0.5f, 1.0f) == 1.0f);
    CHECK(near(vignetteFactor(0.0f, 0.0f, 1.0f), 0.65f, 1e-3f) && near(vignetteFactor(1.0f, 1.0f, 1.0f), 0.65f, 1e-3f));
    CHECK(vignetteFactor(0.0f, 0.0f, 0.0f) == 1.0f && vignetteFactor(0.0f, 0.0f, kNaN) == 1.0f);
    CHECK(vignetteFactor(0.5f, 0.25f, 1.0f) == 1.0f); // the inner circle is left alone
    CHECK(vignetteFactor(0.0f, 0.5f, 1.0f) < 1.0f && vignetteFactor(0.0f, 0.5f, 1.0f) > 0.65f);

    // presets and overrides (-1: the preset's)
    {
        const PostProcess low = resolvePostProcess(0, -1, 1, -1, -1);
        CHECK(low == PostProcess{} && !low.hdr);
        const PostProcess medium = resolvePostProcess(1, -1, 1, -1, -1);
        CHECK(medium.hdr && medium.grade == 1.0f && medium.vignette == 0.0f && medium.exposure == 1.0f);
        const PostProcess high = resolvePostProcess(2, -1, 1, -1, -1);
        CHECK(high.hdr && high.grade == 1.0f && high.vignette == 1.0f);
        CHECK(resolvePostProcess(3, -1, 1, -1, -1) == high);
        CHECK(resolvePostProcess(kNaN, -1, 1, -1, -1) == high);
        CHECK(!resolvePostProcess(2, 0, 1, -1, -1).hdr); // r_hdr 0
        const PostProcess forced = resolvePostProcess(0, 1, 1, -1, -1); // r_hdr 1 on low
        CHECK(forced.hdr && forced.grade == 0.0f && forced.vignette == 0.0f);
        const PostProcess tuned = resolvePostProcess(2, -1, 1.5f, 0.4f, 0.0f);
        CHECK(tuned.hdr && tuned.exposure == 1.5f && near(tuned.grade, 0.4f) && tuned.vignette == 0.0f);
        CHECK(resolvePostProcess(2, -1, 100.0f, 3.0f, 3.0f).exposure == 8.0f);
        CHECK(resolvePostProcess(2, -1, 100.0f, 3.0f, 3.0f).grade == 1.0f);
        CHECK(resolvePostProcess(2, -1, 0.0f, -1, -1).exposure == 1.0f);
        CHECK(resolvePostProcess(2, -1, kNaN, kNaN, kNaN) == high);
        CHECK(resolvePostProcess(2, 1, 1, -1, -1, false) == PostProcess{}); // no half-float target
    }

    // the cvars, on the shared list and saved
    {
        Engine engine;
        EngineConfig cfg;
        cfg.backend = BackendPreference::Native;
        CHECK(engine.init(cfg));
        sandbox::registerSharedCvars(engine, "desktop-linux");
        for (const char *name : {"r_quality", "r_hdr", "r_exposure", "r_grade", "r_vignette"})
            CHECK(engine.hasCvar(name) && (engine.cvarFlags(name) & REALMS_CVAR_ARCHIVE));
        CHECK(engine.cvarFloat("r_quality", -9.0f) == float(kQualityHigh));
        CHECK(postProcessFromCvars(engine, true) == resolvePostProcess(2, -1, 1, -1, -1));
        CHECK(postProcessFromCvars(engine, false) == PostProcess{});
        engine.executeNow("r_quality 0");
        CHECK(!postProcessFromCvars(engine, true).hdr);
        engine.executeNow("r_hdr 1");
        CHECK(postProcessFromCvars(engine, true).hdr);
        engine.executeNow("r_quality 1");
        engine.executeNow("r_hdr -1");
        engine.executeNow("r_exposure 2");
        engine.executeNow("r_vignette 0.25");
        const PostProcess p = postProcessFromCvars(engine, true);
        CHECK(p.hdr && p.exposure == 2.0f && p.grade == 1.0f && near(p.vignette, 0.25f));
    }

    std::printf("[realms] graphics quality: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
