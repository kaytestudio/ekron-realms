#pragma once
// Graphics quality: the r_quality preset and the post-process pass every
// client runs after the 3D view (desktop OpenGL 3.3 / ES 3.0, Android, iOS
// Metal). The scene is drawn into a half-float target in linear light, then
// one full-screen pass applies the exposure, a filmic tone curve, the colour
// grade, a vignette and the brightness (vid_gamma), and writes the screen.
// The HUD is drawn after it, untouched.
//
// r_quality: 0 low, 1 medium, 2 high (the default), 3 ultra. Low draws the
// view as before (no half-float target, colours clipped at 1). The other
// cvars default to -1, "what r_quality says"; set one to override it:
//   r_hdr      0 / 1  the half-float target and the tone curve
//   r_exposure        brightness before the tone curve (default 1)
//   r_grade    0 .. 1 strength of the colour grade (warm highlights, cool
//                     shadows, a little more saturation)
//   r_vignette 0 .. 1 darker corners
// Clients whose GPU can't render to half floats (OpenGL ES 3.0 without
// EXT_color_buffer_half_float) fall back to low.
//
// The tone curve and the grade below are the reference for the shaders:
// kPostFrag in sys/desktop/DesktopRenderer.cpp, postFragment in
// sys/android/app/src/main/cpp/Renderer.cpp and postFragment in
// sys/ios/realms/realms Shared/Shaders.metal compute the same thing.

#include "realms/Engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace realms {

constexpr int kQualityLow = 0;
constexpr int kQualityMedium = 1;
constexpr int kQualityHigh = 2;
constexpr int kQualityUltra = 3;

// The default preset for a client (SandboxBoot's platform tag): low on the
// handhelds (Mali-G31 class GPUs at 640x480), high everywhere else.
inline int defaultQuality(const std::string &platform) {
    return platform.rfind("handheld", 0) == 0 ? kQualityLow : kQualityHigh;
}

inline int clampQuality(float quality) {
    if (!std::isfinite(quality)) return kQualityHigh;
    return std::clamp(int(std::lround(quality)), kQualityLow, kQualityUltra);
}

// John Hable's filmic curve (Uncharted 2, GDC 2010) with his constants.
inline float filmicCurve(float x) {
    constexpr float A = 0.15f, B = 0.50f, C = 0.10f, D = 0.20f, E = 0.02f, F = 0.30f;
    return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
}
constexpr float kFilmicWhite = 11.2f;
// Scales the scene before the curve so that mid grey (0.18) stays 0.18: the
// view keeps its overall brightness, the highlights roll off instead of
// clipping (white at 3.8) and the shadows get a slight toe.
constexpr float kFilmicExposureBias = 2.9275f;

// Linear scene colour (one channel) to linear display colour, 0 .. 1.
inline float filmicTonemap(float linear, float exposure = 1.0f) {
    if (std::isnan(linear) || !std::isfinite(exposure) || exposure <= 0.0f || linear <= 0.0f) return 0.0f;
    if (std::isinf(linear)) return 1.0f;
    const float x = linear * exposure * kFilmicExposureBias;
    return std::clamp(filmicCurve(x) / filmicCurve(kFilmicWhite), 0.0f, 1.0f);
}

// The colour grade on tone-mapped (linear display) colour: a slightly warm
// white balance, 12% more saturation, shadows towards blue and highlights
// towards amber. strength 0 returns the colour as it is.
inline std::array<float, 3> gradeColor(std::array<float, 3> c, float strength) {
    const float k = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
    std::array<float, 3> g{c[0] * 1.035f, c[1], c[2] * 0.95f};
    const float luma = 0.2126f * g[0] + 0.7152f * g[1] + 0.0722f * g[2];
    for (float &v : g) v = luma + (v - luma) * 1.12f;
    float t = std::clamp(luma / 0.6f, 0.0f, 1.0f);
    t = t * t * (3.0f - 2.0f * t); // smoothstep(0, 0.6, luma)
    const std::array<float, 3> shadows{0.94f, 1.0f, 1.07f}, highlights{1.05f, 1.0f, 0.93f};
    std::array<float, 3> out{};
    for (int i = 0; i < 3; i++) {
        const float tinted = std::clamp(g[size_t(i)] * (shadows[size_t(i)] + (highlights[size_t(i)] - shadows[size_t(i)]) * t), 0.0f, 1.0f);
        out[size_t(i)] = c[size_t(i)] + (tinted - c[size_t(i)]) * k;
    }
    return out;
}

// The vignette's factor at a point of the view (u, v in 0 .. 1).
inline float vignetteFactor(float u, float v, float strength) {
    const float k = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
    const float du = u - 0.5f, dv = v - 0.5f;
    // r: 0 in the middle, 1 in the corners
    float t = std::clamp((std::sqrt(du * du + dv * dv) * 1.41421356f - 0.4f) / 0.6f, 0.0f, 1.0f);
    t = t * t * (3.0f - 2.0f * t); // smoothstep(0.4, 1.0, r)
    return 1.0f - 0.35f * k * t;
}

// What the post-process pass does this frame.
struct PostProcess {
    bool hdr = false;       // false: draw the view as before, no pass
    float exposure = 1.0f;  // r_exposure, times kFilmicExposureBias in the shaders
    float grade = 0.0f;     // 0 .. 1
    float vignette = 0.0f;  // 0 .. 1
    bool operator==(const PostProcess &o) const {
        return hdr == o.hdr && exposure == o.exposure && grade == o.grade && vignette == o.vignette;
    }
};

// The preset, then the overrides (negative or not a number: the preset's).
// hdrSupported false (no half-float render target) forces the low path.
inline PostProcess resolvePostProcess(float quality, float hdr, float exposure, float grade, float vignette,
                                      bool hdrSupported = true) {
    const int q = clampQuality(quality);
    const auto set = [](float v) { return std::isfinite(v) && v >= 0.0f; };
    PostProcess p;
    p.hdr = set(hdr) ? hdr >= 0.5f : q >= kQualityMedium;
    if (!hdrSupported || !p.hdr) return PostProcess{};
    p.exposure = std::isfinite(exposure) && exposure > 0.0f ? std::clamp(exposure, 0.125f, 8.0f) : 1.0f;
    p.grade = set(grade) ? std::min(grade, 1.0f) : (q >= kQualityMedium ? 1.0f : 0.0f);
    p.vignette = set(vignette) ? std::min(vignette, 1.0f) : (q >= kQualityHigh ? 1.0f : 0.0f);
    return p;
}

// The cvars, registered by sandbox::registerSharedCvars and saved.
inline void registerGraphicsCvars(Engine &engine, const std::string &platform) {
    engine.registerCvar("r_quality", std::to_string(defaultQuality(platform)), REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_hdr", "-1", REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_exposure", "1", REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_grade", "-1", REALMS_CVAR_ARCHIVE);
    engine.registerCvar("r_vignette", "-1", REALMS_CVAR_ARCHIVE);
}

inline PostProcess postProcessFromCvars(const Engine &engine, bool hdrSupported) {
    return resolvePostProcess(engine.cvarFloat("r_quality", float(kQualityHigh)), engine.cvarFloat("r_hdr", -1.0f),
                              engine.cvarFloat("r_exposure", 1.0f), engine.cvarFloat("r_grade", -1.0f),
                              engine.cvarFloat("r_vignette", -1.0f), hdrSupported);
}

// The gamma value the scene shaders get while drawing into the half-float
// target. Every scene shader ends with pow(colour, gamma / 2.2) on linear
// light or pow(colour, gamma) on sRGB-ish colours; 2.2 turns both into
// linear output, and the post pass applies the real vid_gamma exponent.
constexpr float kLinearSceneGamma = 2.2f;

} // namespace realms
