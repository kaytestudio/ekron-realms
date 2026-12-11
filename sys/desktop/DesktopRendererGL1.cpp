// The fixed-function renderer: DesktopRenderer on a legacy OpenGL context
// (ekron::gl::Api::loadLegacy), for GPUs and drivers without OpenGL 3.3.
// Everything here is OpenGL 1.1 - client arrays, display lists, one texture
// unit - plus the two things 1.2 adds that drivers had long before it
// (GL_CLAMP_TO_EDGE, GL_BGRA), used only when present.
//
// The scene is the shaders' one, computed in gamma space: the shaders work
// in linear space but only multiply colours, so vertex colour x texture x
// light gives the same picture without the sRGB round trip. The sun is GL
// lighting with its terms taken to gamma space at a few points, Quake 2
// lightmaps are a second pass that doubles the colour under it
// (glBlendFunc(GL_DST_COLOR, GL_SRC_COLOR), like gl_modulate 2 on the
// original ref_gl), and the fog is GL_EXP2. Not here: dynamic lights, water
// warp, specular highlights and vid_gamma.

#include "DesktopRenderer.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <numeric>
#include <tuple>

namespace ekron::desktop {

namespace {

constexpr int kMonitorW = 480;
constexpr int kMonitorH = 270;
constexpr int kMaterialLayers = 8;
constexpr int kGlassLayer = 7;

using Mat4 = std::array<float, 16>; // column-major

constexpr Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// the shaders' sky, sun and fog (kSkyFrag, applyCommonSceneUniforms, kWorldFrag)
constexpr float kHorizon[3] = {0.56f, 0.61f, 0.63f};
constexpr float kZenith[3] = {0.32f, 0.41f, 0.51f};
// towards the sun: -uLightDirection
constexpr float kSunDirection[4] = {0.45f, 1.0f, 0.25f, 0.0f};
// uAmbientColor * 0.78 (a wall) and uLightColor, taken to gamma space so that
// a wall in the shade and a floor in the sun come out as in the shaders
constexpr float kSunAmbient[4] = {0.680f, 0.703f, 0.734f, 1.0f};
constexpr float kSunDiffuse[4] = {0.379f, 0.360f, 0.338f, 1.0f};
// 1 - exp(-(d - 22)^2 * 0.00022) without the 22 m: alike at 100 m
constexpr float kFogDensity = 0.0118f;
constexpr float kPipBorder[3] = {0.12f, 0.65f, 0.58f};
constexpr float kGlassAlpha = 0.35f; // the shaders' screen door keeps a quarter

bool readFile(const std::string &path, std::vector<unsigned char> &out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto sz = f.tellg();
    if (sz <= 0) return false;
    out.resize(static_cast<size_t>(sz));
    f.seekg(0, std::ios::beg);
    return static_cast<bool>(f.read(reinterpret_cast<char *>(out.data()), sz));
}

Mat4 multiply(const Mat4 &a, const Mat4 &b) {
    Mat4 r{};
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++)
            for (int k = 0; k < 4; k++) r[size_t(c * 4 + row)] += a[size_t(k * 4 + row)] * b[size_t(c * 4 + k)];
    return r;
}

// kWorldVert's clip coordinates of a view-space point q:
// (q.x * f / aspect, q.y * f, -1.000533 * q.z - 0.160043, -q.z)
Mat4 projection(float focal, float aspect) {
    Mat4 m{};
    m[0] = focal / std::max(aspect, 0.001f);
    m[5] = focal;
    m[10] = -1.000533f;
    m[11] = -1.0f;
    m[14] = -0.160043f;
    return m;
}

// kWorldVert's view: yaw about Y, then pitch about X, then roll about Z, of
// the point minus the eye
Mat4 viewMatrix(physics::Vec3 eye, float yaw, float pitch, float roll, bool translate = true) {
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cr = std::cos(roll), sr = std::sin(roll);
    const float ry[3][3] = {{cy, 0, -sy}, {0, 1, 0}, {sy, 0, cy}};
    const float rx[3][3] = {{1, 0, 0}, {0, cp, sp}, {0, -sp, cp}};
    const float rz[3][3] = {{cr, -sr, 0}, {sr, cr, 0}, {0, 0, 1}};
    float a[3][3] = {}, r[3][3] = {};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) a[i][j] += rx[i][k] * ry[k][j];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            for (int k = 0; k < 3; k++) r[i][j] += rz[i][k] * a[k][j];
    Mat4 m = kIdentity;
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) m[size_t(col * 4 + row)] = r[row][col];
        if (translate) m[size_t(12 + row)] = -(r[row][0] * eye.x + r[row][1] * eye.y + r[row][2] * eye.z);
    }
    return m;
}

void loadMatrix(ekron::gl::Api &gl, GLenum mode, const Mat4 &m) {
    gl.MatrixMode(mode);
    gl.LoadMatrixf(m.data());
    gl.MatrixMode(GL_MODELVIEW);
}

void clientArrays(ekron::gl::Api &gl, bool vertex, bool normal, bool color, bool texcoord) {
    auto set = [&](GLenum array, bool on) {
        if (on)
            gl.EnableClientState(array);
        else
            gl.DisableClientState(array);
    };
    set(GL_VERTEX_ARRAY, vertex);
    set(GL_NORMAL_ARRAY, normal);
    set(GL_COLOR_ARRAY, color);
    set(GL_TEXTURE_COORD_ARRAY, texcoord);
}

void bindTexture(ekron::gl::Api &gl, GLuint tex) {
    if (tex) {
        gl.Enable(GL_TEXTURE_2D);
        gl.BindTexture(GL_TEXTURE_2D, tex);
    } else {
        gl.Disable(GL_TEXTURE_2D);
    }
}

// The 3D passes' common state: depth tested, no culling, sun and fog set
// up but off. The sun is placed with the view, as GL lights are.
void begin3d(ekron::gl::Api &gl, const Mat4 &proj, const Mat4 &view) {
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_ALPHA_TEST);
    gl.Disable(GL_LIGHTING);
    gl.Disable(GL_FOG);
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthFunc(GL_LEQUAL);
    gl.DepthMask(GL_TRUE);
    gl.ShadeModel(GL_SMOOTH);
    gl.TexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, static_cast<GLint>(GL_MODULATE));
    loadMatrix(gl, GL_TEXTURE, kIdentity);
    loadMatrix(gl, GL_PROJECTION, proj);
    gl.LoadMatrixf(view.data());
    const float none[4] = {0, 0, 0, 1};
    gl.Enable(GL_LIGHT0);
    gl.Lightfv(GL_LIGHT0, GL_POSITION, kSunDirection);
    gl.Lightfv(GL_LIGHT0, GL_AMBIENT, none);
    gl.Lightfv(GL_LIGHT0, GL_DIFFUSE, kSunDiffuse);
    gl.LightModelfv(GL_LIGHT_MODEL_AMBIENT, kSunAmbient);
    gl.LightModeli(GL_LIGHT_MODEL_TWO_SIDE, 0);
    gl.ColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    gl.Enable(GL_COLOR_MATERIAL);
    gl.Enable(GL_NORMALIZE);
    const float fog[4] = {kHorizon[0], kHorizon[1], kHorizon[2], 1.0f};
    gl.Fogi(GL_FOG_MODE, static_cast<GLint>(GL_EXP2));
    gl.Fogf(GL_FOG_DENSITY, kFogDensity);
    gl.Fogfv(GL_FOG_COLOR, fog);
}

void end3d(ekron::gl::Api &gl) {
    clientArrays(gl, false, false, false, false);
    gl.Disable(GL_LIGHTING);
    gl.Disable(GL_FOG);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_ALPHA_TEST);
    gl.Disable(GL_TEXTURE_2D);
    gl.DepthMask(GL_TRUE);
    gl.DepthFunc(GL_LEQUAL);
    loadMatrix(gl, GL_TEXTURE, kIdentity);
    loadMatrix(gl, GL_PROJECTION, kIdentity);
    gl.LoadIdentity();
    gl.Color4f(1, 1, 1, 1);
}

uint8_t toByte(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

} // namespace

struct DesktopRenderer::Gl1 {
    GLuint font = 0;
    float fontV = 1.0f; // kAtlasH over the texture's height (padded to a power of two)
    std::array<GLuint, kMaterialLayers> materials{};
    GLuint particle = 0; // the round particle (kEffectFrag), alpha only
    GLuint monitor = 0;  // the FPV monitor, copied from the back buffer
    int monitorTexW = 0, monitorTexH = 0;
    int monitorW = 0, monitorH = 0; // the part of it in use
    bool monitorReady = false;
    std::vector<float> domePos, domeColor; // the sky gradient

    // map mode
    std::vector<sandbox::MeshVertex> mapVertices;
    std::vector<uint8_t> mapColors; // RGBA: the vertex colour, translucency and glass
    std::vector<float> lightUvs;    // per vertex; empty or u < 0: no lightmap
    GLuint lightmap = 0;
    int lightmapW = 0, lightmapH = 0;
    std::vector<GLuint> mapTextures;
    std::array<GLuint, 6> sky{};
    // The map's triangles by what they're drawn with.
    struct Group {
        int range = -1; // into mapRanges_; -1: no ranges
        int pass = 0;   // 1: translucent
        int slot = 0;   // animation slot + 1, or 0
        int layer = 0;  // the layer without an animation (and the fallback)
        int effects = 0;
        bool lightmapped = false;
        std::vector<GLuint> indices;
    };
    std::vector<Group> groups;
    std::vector<EntityVertex> entityVertices;
    std::vector<EffectVertex> effectVertices;

    // per frame
    std::vector<uint8_t> meshColors;
    std::array<std::vector<GLuint>, kMaterialLayers> layerIndices;
    std::vector<float> quadPos, quadUv;

    void buildGroups(const std::vector<MapDrawRange> &ranges) {
        groups.clear();
        std::map<std::tuple<int, int, int, int, int, int>, size_t> found;
        const size_t n = mapVertices.size();
        auto add = [&](int range, GLint first, GLsizei count) {
            const size_t end = std::min(n, size_t(first) + size_t(count));
            for (size_t i = size_t(first); i + 2 < end; i += 3) {
                const int bits = int(mapVertices[i].layer + 0.5f);
                const int slot = bits >> 16;
                const int layer = bits & 4095;
                const int effects = (bits >> 12) & 15;
                const int pass = (effects & 12) != 0 ? 1 : 0;
                const bool lm = lightUvs.size() == n * 2 && lightUvs[i * 2] >= 0.0f;
                const auto key = std::make_tuple(range, pass, slot, slot > 0 ? -1 : layer, effects, lm ? 1 : 0);
                auto it = found.find(key);
                if (it == found.end()) {
                    it = found.emplace(key, groups.size()).first;
                    Group g;
                    g.range = range;
                    g.pass = pass;
                    g.slot = slot;
                    g.layer = layer;
                    g.effects = effects;
                    g.lightmapped = lm;
                    groups.push_back(std::move(g));
                }
                auto &idx = groups[it->second].indices;
                idx.push_back(GLuint(i));
                idx.push_back(GLuint(i + 1));
                idx.push_back(GLuint(i + 2));
            }
        };
        if (ranges.empty()) {
            add(-1, 0, GLsizei(n));
        } else {
            for (size_t r = 0; r < ranges.size(); r++) {
                const MapDrawRange &range = ranges[r];
                if (range.count <= 0 || range.first < 0 || size_t(range.first) + size_t(range.count) > n) continue;
                add(int(r), range.first, range.count);
            }
        }
        // the lightmapped ones together: their second pass follows
        std::stable_sort(groups.begin(), groups.end(),
                         [](const Group &a, const Group &b) { return a.lightmapped < b.lightmapped; });
    }

    // the texture of a map / sandbox layer (kWorldFrag's choice)
    GLuint layerTexture(int layer) const {
        if (layer >= 8) {
            const size_t mapLayer = size_t((layer >> 3) - 1);
            if (mapLayer < mapTextures.size() && mapTextures[mapLayer]) return mapTextures[mapLayer];
            layer &= 7;
        }
        return materials[size_t(std::clamp(layer, 0, kMaterialLayers - 1))];
    }

    void releaseMap(ekron::gl::Api &gl) {
        if (lightmap) gl.DeleteTextures(1, &lightmap);
        lightmap = 0;
        lightmapW = lightmapH = 0;
        for (GLuint &t : mapTextures)
            if (t) gl.DeleteTextures(1, &t);
        mapTextures.clear();
        for (GLuint &t : sky)
            if (t) gl.DeleteTextures(1, &t);
        sky = {};
    }

    // Sandbox triangles (the procedural world, the placement preview): by
    // material layer, lit by the sun.
    void drawMeshes(ekron::gl::Api &gl, const std::vector<sandbox::MeshVertex> &vertices, bool preview) {
        if (vertices.empty()) return;
        meshColors.resize(vertices.size() * 4);
        for (auto &l : layerIndices) l.clear();
        // kWorldFrag's uPreviewPass: greener and see-through
        const float tint[3] = {preview ? 0.792f : 1.0f, preview ? 1.08f : 1.0f, preview ? 0.856f : 1.0f};
        for (size_t i = 0; i < vertices.size(); i++) {
            const sandbox::MeshVertex &v = vertices[i];
            const int layer = std::clamp(int(v.layer + 0.5f), 0, kMaterialLayers - 1);
            meshColors[i * 4] = toByte(v.r * tint[0]);
            meshColors[i * 4 + 1] = toByte(v.g * tint[1]);
            meshColors[i * 4 + 2] = toByte(v.b * tint[2]);
            meshColors[i * 4 + 3] = toByte((layer == kGlassLayer ? kGlassAlpha : 1.0f) * (preview ? 0.62f : 1.0f));
            if (i % 3 == 0 && i + 2 < vertices.size()) {
                auto &idx = layerIndices[size_t(layer)];
                idx.push_back(GLuint(i));
                idx.push_back(GLuint(i + 1));
                idx.push_back(GLuint(i + 2));
            }
        }
        constexpr GLsizei stride = sizeof(sandbox::MeshVertex);
        clientArrays(gl, true, true, true, true);
        gl.VertexPointer(3, GL_FLOAT, stride, &vertices[0].x);
        gl.NormalPointer(GL_FLOAT, stride, &vertices[0].nx);
        gl.TexCoordPointer(2, GL_FLOAT, stride, &vertices[0].u);
        gl.ColorPointer(4, GL_UNSIGNED_BYTE, 0, meshColors.data());
        gl.Enable(GL_LIGHTING);
        for (int layer = 0; layer < kMaterialLayers; layer++) {
            const auto &idx = layerIndices[size_t(layer)];
            if (idx.empty()) continue;
            const bool blend = preview || layer == kGlassLayer;
            if (blend) {
                gl.Enable(GL_BLEND);
                gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            } else {
                gl.Disable(GL_BLEND);
            }
            bindTexture(gl, materials[size_t(layer)]);
            gl.DrawElements(GL_TRIANGLES, GLsizei(idx.size()), GL_UNSIGNED_INT, idx.data());
        }
        gl.Disable(GL_BLEND);
        gl.Disable(GL_LIGHTING);
        clientArrays(gl, false, false, false, false);
    }

    // The sky gradient (kSkyFrag without a skybox) or the Quake 2 skybox,
    // around the eye; `rotation` is the view without the eye.
    void drawSky(ekron::gl::Api &gl, const Mat4 &rotation, const std::array<float, 9> &skyMatrix) {
        gl.DepthMask(GL_FALSE);
        gl.Disable(GL_DEPTH_TEST);
        gl.Disable(GL_LIGHTING);
        gl.Disable(GL_FOG);
        gl.Disable(GL_BLEND);
        gl.LoadMatrixf(rotation.data());
        constexpr float kRadius = 10.0f;
        if (sky[0]) {
            // MapSky::faceCoords: per face, the box direction d of the face
            // coordinates (s, t) in -1..1 (kSkyFrag inverted)
            auto direction = [](int face, float s, float t) -> std::array<float, 3> {
                switch (face) {
                case 0: return {1, -s, t};
                case 1: return {-1, s, t};
                case 2: return {s, 1, t};
                case 3: return {-s, -1, t};
                case 4: return {-t, -s, 1};
                default: return {t, -s, -1};
                }
            };
            const float corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
            gl.Color4f(1, 1, 1, 1);
            clientArrays(gl, true, false, false, true);
            for (int face = 0; face < 6; face++) {
                if (!sky[size_t(face)]) continue;
                quadPos.clear();
                quadUv.clear();
                for (const auto &c : corners) {
                    const auto d = direction(face, c[0], c[1]);
                    // render space: the transpose of uSkyMatrix (column-major)
                    for (int j = 0; j < 3; j++) {
                        quadPos.push_back(kRadius * (skyMatrix[size_t(j * 3)] * d[0] + skyMatrix[size_t(j * 3 + 1)] * d[1] +
                                                     skyMatrix[size_t(j * 3 + 2)] * d[2]));
                    }
                    quadUv.push_back((c[0] + 1.0f) * 0.5f);
                    quadUv.push_back((1.0f - c[1]) * 0.5f);
                }
                bindTexture(gl, sky[size_t(face)]);
                gl.VertexPointer(3, GL_FLOAT, 0, quadPos.data());
                gl.TexCoordPointer(2, GL_FLOAT, 0, quadUv.data());
                gl.DrawArrays(GL_TRIANGLES, 0, 6);
            }
        } else {
            if (domePos.empty()) buildDome(kRadius);
            gl.Disable(GL_TEXTURE_2D);
            clientArrays(gl, true, false, true, false);
            gl.VertexPointer(3, GL_FLOAT, 0, domePos.data());
            gl.ColorPointer(4, GL_FLOAT, 0, domeColor.data());
            gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(domePos.size() / 3));
        }
        clientArrays(gl, false, false, false, false);
        gl.Disable(GL_TEXTURE_2D);
        gl.Enable(GL_DEPTH_TEST);
        gl.DepthMask(GL_TRUE);
    }

    void buildDome(float radius) {
        // rings by elevation, coloured by kSkyFrag's smoothstep(0, 0.85, altitude)
        constexpr float kPi = 3.14159265f;
        const float elevations[] = {-90, 0, 6, 12, 20, 30, 40, 52, 66, 90};
        constexpr int kSegments = 16;
        auto color = [](float altitude, float *out) {
            const float t = std::clamp(altitude / 0.85f, 0.0f, 1.0f);
            const float blend = t * t * (3.0f - 2.0f * t);
            for (int c = 0; c < 3; c++) out[c] = kHorizon[c] + (kZenith[c] - kHorizon[c]) * blend;
            out[3] = 1.0f;
        };
        auto vertex = [&](float elevation, int segment) {
            const float e = elevation * kPi / 180.0f;
            const float a = float(segment) * 2.0f * kPi / float(kSegments);
            domePos.push_back(radius * std::cos(e) * std::cos(a));
            domePos.push_back(radius * std::sin(e));
            domePos.push_back(radius * std::cos(e) * std::sin(a));
            float c[4];
            color(std::sin(e), c);
            domeColor.insert(domeColor.end(), c, c + 4);
        };
        for (size_t ring = 0; ring + 1 < std::size(elevations); ring++) {
            for (int s = 0; s < kSegments; s++) {
                vertex(elevations[ring], s);
                vertex(elevations[ring], s + 1);
                vertex(elevations[ring + 1], s + 1);
                vertex(elevations[ring], s);
                vertex(elevations[ring + 1], s + 1);
                vertex(elevations[ring + 1], s);
            }
        }
    }
};

DesktopRenderer::DesktopRenderer() = default;
DesktopRenderer::~DesktopRenderer() = default;

bool DesktopRenderer::gl1Init(ekron::gl::Api &gl, const std::string &assetRoot, std::string &errorOut) {
    (void)errorOut;
    auto g = std::make_unique<Gl1>();
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);

    // the font atlas, padded (not scaled) to powers of two: the texture
    // matrix keeps drawText's coordinates
    {
        auto pow2 = [&](int v) {
            if (gl.npot) return v;
            int t = 1;
            while (t < v) t *= 2;
            return t;
        };
        const int w = pow2(ekron::font::kAtlasW), h = pow2(ekron::font::kAtlasH);
        const auto atlas = ekron::font::buildAtlasRgba();
        std::vector<unsigned char> padded(size_t(w) * size_t(h) * 4, 0);
        for (int y = 0; y < ekron::font::kAtlasH; y++) {
            std::copy_n(atlas.data() + size_t(y) * size_t(ekron::font::kAtlasW) * 4, size_t(ekron::font::kAtlasW) * 4,
                        padded.data() + size_t(y) * size_t(w) * 4);
        }
        gl.GenTextures(1, &g->font);
        gl.BindTexture(GL_TEXTURE_2D, g->font);
        gl.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA8), w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      padded.data());
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_NEAREST));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
        g->fontV = float(ekron::font::kAtlasH) / float(h);
    }

    // the material layers, one texture each
    const int materialSize = std::min(512, int(gl.maxTextureSize));
    for (int z = 0; z < kMaterialLayers; z++) {
        const auto rgba = materialLayerRgba(assetRoot, z, materialSize);
        gl.GenTextures(1, &g->materials[size_t(z)]);
        gl.BindTexture(GL_TEXTURE_2D, g->materials[size_t(z)]);
        ekron::gl::uploadTexture2D(gl, materialSize, materialSize, rgba.data(), true);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR_MIPMAP_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_REPEAT));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_REPEAT));
    }

    // kEffectFrag's round particle: white, fading out from r = 0.55 to 1
    {
        constexpr int n = 32;
        std::vector<unsigned char> disc(size_t(n) * n * 4, 255);
        for (int y = 0; y < n; y++) {
            for (int x = 0; x < n; x++) {
                const float u = (float(x) + 0.5f) / float(n) * 2.0f - 1.0f;
                const float v = (float(y) + 0.5f) / float(n) * 2.0f - 1.0f;
                const float r = std::sqrt(u * u + v * v);
                const float t = std::clamp((r - 0.55f) / 0.45f, 0.0f, 1.0f);
                const float a = r > 1.0f ? 0.0f : 1.0f - t * t * (3.0f - 2.0f * t);
                disc[(size_t(y) * n + size_t(x)) * 4 + 3] = toByte(a);
            }
        }
        gl.GenTextures(1, &g->particle);
        gl.BindTexture(GL_TEXTURE_2D, g->particle);
        gl.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA8), n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, disc.data());
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
    }

    // the FPV monitor: no framebuffer objects, so it is drawn in the back
    // buffer and copied (glCopyTexSubImage2D) before the main view
    g->monitorTexW = gl.npot ? kMonitorW : 512;
    g->monitorTexH = gl.npot ? kMonitorH : 512;
    if (g->monitorTexW <= gl.maxTextureSize && g->monitorTexH <= gl.maxTextureSize) {
        gl.GenTextures(1, &g->monitor);
        gl.BindTexture(GL_TEXTURE_2D, g->monitor);
        gl.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA8), g->monitorTexW, g->monitorTexH, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, nullptr);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
        g->monitorReady = gl.GetError() == GL_NO_ERROR;
    }
    gl.BindTexture(GL_TEXTURE_2D, 0);
    while (gl.GetError() != GL_NO_ERROR) {
    }

    texturesReady_ = true;
    gl1_ = std::move(g);
    return true;
}

void DesktopRenderer::gl1Shutdown(ekron::gl::Api &gl) {
    Gl1 &g = *gl1_;
    for (auto &kv : iconCache_)
        if (kv.second) gl.DeleteTextures(1, &kv.second);
    iconCache_.clear();
    g.releaseMap(gl);
    for (GLuint &t : g.materials)
        if (t) gl.DeleteTextures(1, &t);
    for (GLuint *t : {&g.font, &g.particle, &g.monitor})
        if (*t) gl.DeleteTextures(1, t);
    lightmapTex_ = mapTexturesTex_ = skyTex_ = 0;
    entityBatches_.clear();
    effectCount_ = 0;
    mapLights_.clear();
    texturesReady_ = false;
    gl1_.reset();
}

GLuint DesktopRenderer::gl1LoadCatalogIcon(ekron::gl::Api &gl, const std::string &assetRoot,
                                           const std::string &iconFile) {
    const auto it = iconCache_.find(iconFile);
    if (it != iconCache_.end()) return it->second;
    std::vector<unsigned char> png, rgba;
    GLuint tex = 0;
    int w = 0, h = 0;
    if (readFile(assetRoot + "/catalog/rendered/" + iconFile, png) &&
        decodeImageBytes(png.data(), png.size(), w, h, rgba) && w > 0 && h > 0) {
        gl.GenTextures(1, &tex);
        gl.BindTexture(GL_TEXTURE_2D, tex);
        ekron::gl::uploadTexture2D(gl, w, h, rgba.data(), true);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR_MIPMAP_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
        gl.BindTexture(GL_TEXTURE_2D, 0);
    }
    iconCache_[iconFile] = tex;
    return tex;
}

void DesktopRenderer::gl1DrawGltfModel(ekron::gl::Api &gl, const DesktopGltfModel &model, const Mat4 &view,
                                       const Mat4 &transform, float eyeX, float eyeZ, bool hologram,
                                       const std::vector<MapModelPose> *poses) {
    if (!model.ready()) return;
    const auto &meshes = model.meshes();
    const auto &scene = model.scene();
    const auto &textures = model.textures();
    auto blended = [&](const UploadedGlMesh &m) {
        return m.material >= 0 && size_t(m.material) < scene.materials.size() &&
               scene.materials[size_t(m.material)].alphaMode == 2;
    };
    std::vector<size_t> order(meshes.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const bool ba = blended(meshes[a]), bb = blended(meshes[b]);
        if (ba != bb) return !ba;
        return ba && std::hypot(meshes[a].x - eyeX, meshes[a].z - eyeZ) >
                         std::hypot(meshes[b].x - eyeX, meshes[b].z - eyeZ);
    });

    // double-sided like the shaders (back faces lit from behind)
    gl.LightModeli(GL_LIGHT_MODEL_TWO_SIDE, 1);
    gl.Enable(GL_LIGHTING);
    const Mat4 placed = multiply(view, transform);
    gl.LoadMatrixf(placed.data());
    for (size_t idx : order) {
        const auto &mesh = meshes[idx];
        if (!mesh.vao || mesh.count <= 0) continue;
        const MapModelPose *pose =
            poses && mesh.model > 0 && size_t(mesh.model) < poses->size() ? &(*poses)[size_t(mesh.model)] : nullptr;
        if (pose && !pose->visible) continue;
        if (poses) gl.LoadMatrixf(pose ? multiply(placed, pose->placed).data() : placed.data());
        city::Material fallback;
        const auto &mat = mesh.material >= 0 && size_t(mesh.material) < scene.materials.size()
                              ? scene.materials[size_t(mesh.material)]
                              : fallback;
        if (hologram || mat.alphaMode == 2) {
            gl.Enable(GL_BLEND);
            gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            gl.DepthMask(hologram ? GL_TRUE : GL_FALSE);
        } else {
            gl.Disable(GL_BLEND);
            gl.DepthMask(GL_TRUE);
        }
        if (mat.alphaMode == 1) {
            gl.Enable(GL_ALPHA_TEST);
            gl.AlphaFunc(GL_GEQUAL, mat.cutoff);
        } else {
            gl.Disable(GL_ALPHA_TEST);
        }
        const bool hasTex = mat.image >= 0 && mesh.material >= 0 && size_t(mesh.material) < textures.size() &&
                            textures[size_t(mesh.material)] != 0;
        bindTexture(gl, hasTex ? textures[size_t(mesh.material)] : 0);
        const float alpha = (mat.alphaMode == 0 ? 1.0f : mat.color[3]) * (hologram ? 0.62f : 1.0f);
        if (hologram)
            gl.Color4f(mat.color[0] * 0.792f, mat.color[1] * 1.08f, mat.color[2] * 0.856f, alpha);
        else
            gl.Color4f(mat.color[0], mat.color[1], mat.color[2], alpha);
        gl.CallList(mesh.vao);
    }
    gl.Disable(GL_ALPHA_TEST);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_LIGHTING);
    gl.Disable(GL_TEXTURE_2D);
    gl.DepthMask(GL_TRUE);
    gl.LightModeli(GL_LIGHT_MODEL_TWO_SIDE, 0);
    gl.LoadMatrixf(view.data());
    gl.Color4f(1, 1, 1, 1);
}

void DesktopRenderer::gl1DrawWorldScene(ekron::gl::Api &gl, int x, int y, int viewW, int viewH,
                                        const std::vector<sandbox::MeshVertex> &worldVertices,
                                        const DesktopGltfModel &cityModel, const DesktopGltfModel &carModel,
                                        const std::vector<std::array<float, 16>> &carTransforms, physics::Vec3 eye,
                                        float yaw, float pitch, float roll) {
    Gl1 &g = *gl1_;
    const float aspect = float(std::max(viewW, 1)) / float(std::max(viewH, 1));
    gl.Viewport(x, y, viewW, viewH);
    gl.DepthMask(GL_TRUE);
    gl.ClearColor(kHorizon[0], kHorizon[1], kHorizon[2], 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const Mat4 view = viewMatrix(eye, yaw, pitch, roll);
    begin3d(gl, projection(focal_, aspect), view);
    g.drawSky(gl, viewMatrix(eye, yaw, pitch, roll, false), skyMatrix_);
    gl.LoadMatrixf(view.data());
    gl.Enable(GL_FOG);
    g.drawMeshes(gl, worldVertices, false);
    gl1DrawGltfModel(gl, cityModel, view, kIdentity, eye.x, eye.z, false);
    if (carModel.ready()) {
        for (const auto &car : carTransforms) gl1DrawGltfModel(gl, carModel, view, car, eye.x, eye.z, false);
    }
}

void DesktopRenderer::gl1RenderMonitorPass(ekron::gl::Api &gl, const std::vector<sandbox::MeshVertex> &worldVertices,
                                           const DesktopGltfModel &cityModel, const DesktopGltfModel &carModel,
                                           const std::vector<std::array<float, 16>> &carTransforms,
                                           physics::Vec3 eye, float yaw, float pitch, float roll) {
    Gl1 &g = *gl1_;
    if (!g.monitorReady) return;
    focal_ = realms::kSandboxFocalLength;
    // drawn in the corner of the back buffer (smaller when the window is)
    int dw = kMonitorW, dh = kMonitorH;
    if (SDL_Window *window = SDL_GL_GetCurrentWindow()) SDL_GL_GetDrawableSize(window, &dw, &dh);
    const float scale = std::min({1.0f, float(dw) / float(kMonitorW), float(dh) / float(kMonitorH)});
    const int w = std::max(1, int(float(kMonitorW) * scale));
    const int h = std::max(1, int(float(kMonitorH) * scale));
    gl1DrawWorldScene(gl, 0, 0, w, h, worldVertices, cityModel, carModel, carTransforms, eye, yaw, pitch, roll);
    end3d(gl);
    gl.BindTexture(GL_TEXTURE_2D, g.monitor);
    gl.CopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    gl.BindTexture(GL_TEXTURE_2D, 0);
    g.monitorW = w;
    g.monitorH = h;
}

void DesktopRenderer::gl1RenderMainWorld(ekron::gl::Api &gl, int drawableW, int drawableH,
                                         const std::vector<sandbox::MeshVertex> &worldVertices,
                                         const std::vector<sandbox::MeshVertex> &ghostVertices,
                                         const DesktopGltfModel &cityModel, const DesktopGltfModel &carModel,
                                         const std::vector<std::array<float, 16>> &carTransforms,
                                         const std::array<float, 16> *ghostCarTransform,
                                         const DesktopGltfModel *droneModel, const std::array<float, 16> *droneTransform,
                                         const DesktopGltfModel *remoteViewmodel, bool showMonitorOverlay,
                                         physics::Vec3 eye, float yaw, float pitch, float roll) {
    Gl1 &g = *gl1_;
    gl1DrawWorldScene(gl, 0, 0, drawableW, drawableH, worldVertices, cityModel, carModel, carTransforms, eye, yaw,
                      pitch, roll);
    const Mat4 view = viewMatrix(eye, yaw, pitch, roll);

    // placement hologram
    if (ghostCarTransform && carModel.ready()) {
        gl1DrawGltfModel(gl, carModel, view, *ghostCarTransform, eye.x, eye.z, true);
    } else if (!ghostVertices.empty()) {
        g.drawMeshes(gl, ghostVertices, true);
    }
    if (droneModel && droneTransform && droneModel->ready()) {
        gl1DrawGltfModel(gl, *droneModel, view, *droneTransform, eye.x, eye.z, false);
    }

    // the remote controller over a cleared depth buffer, and the monitor
    const bool remote = remoteViewmodel && remoteViewmodel->ready();
    const bool pip = showMonitorOverlay && g.monitorReady && g.monitorW > 0;
    if (remote || pip) {
        gl.Clear(GL_DEPTH_BUFFER_BIT);
        if (remote) {
            const auto &lo = remoteViewmodel->scene().minimum;
            const auto &hi = remoteViewmodel->scene().maximum;
            const Mat4 vm = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
                             -(lo[0] + hi[0]) * 0.5f, -0.18f - (lo[1] + hi[1]) * 0.5f, -0.55f - (lo[2] + hi[2]) * 0.5f,
                             1};
            gl.LoadIdentity();
            gl.Lightfv(GL_LIGHT0, GL_POSITION, kSunDirection);
            gl1DrawGltfModel(gl, *remoteViewmodel, kIdentity, vm, 0.0f, 0.0f, false);
        }
        if (pip) {
            const float w = float(std::max(drawableW, 1));
            const float h = float(std::max(drawableH, 1));
            const float monW = std::max(32.0f, std::min(w * 0.22f, h * 0.46f));
            const float monH = monW * (9.0f / 16.0f);
            const float pad = std::max(3.0f, monW * 0.018f);
            const float halfW = (monW + 2.0f * pad) / w, halfH = (monH + 2.0f * pad) / h;
            const float cy = -1.0f + 2.0f * ((h * 0.20f + (monH + 2.0f * pad) * 0.5f) / h);
            const float innerW = monW / w, innerH = monH / h;
            const float u1 = float(g.monitorW) / float(g.monitorTexW), v1 = float(g.monitorH) / float(g.monitorTexH);
            const float quad[2][12] = {
                {-halfW, cy - halfH, halfW, cy - halfH, halfW, cy + halfH, -halfW, cy - halfH, halfW, cy + halfH,
                 -halfW, cy + halfH},
                {-innerW, cy - innerH, innerW, cy - innerH, innerW, cy + innerH, -innerW, cy - innerH, innerW,
                 cy + innerH, -innerW, cy + innerH}};
            const float uv[12] = {0, 0, u1, 0, u1, v1, 0, 0, u1, v1, 0, v1};
            loadMatrix(gl, GL_PROJECTION, kIdentity);
            gl.LoadIdentity();
            gl.Disable(GL_DEPTH_TEST);
            gl.Disable(GL_FOG);
            gl.Disable(GL_LIGHTING);
            gl.Disable(GL_BLEND);
            clientArrays(gl, true, false, false, true);
            gl.TexCoordPointer(2, GL_FLOAT, 0, uv);
            gl.Disable(GL_TEXTURE_2D);
            gl.Color4f(kPipBorder[0], kPipBorder[1], kPipBorder[2], 1.0f);
            gl.VertexPointer(2, GL_FLOAT, 0, quad[0]);
            gl.DrawArrays(GL_TRIANGLES, 0, 6);
            gl.Color4f(1, 1, 1, 1);
            bindTexture(gl, g.monitor);
            gl.VertexPointer(2, GL_FLOAT, 0, quad[1]);
            gl.DrawArrays(GL_TRIANGLES, 0, 6);
            gl.Enable(GL_DEPTH_TEST);
        }
    }
    end3d(gl);
}

void DesktopRenderer::gl1SetMapGeometry(ekron::gl::Api &gl, const std::vector<sandbox::MeshVertex> &vertices) {
    Gl1 &g = *gl1_;
    g.mapVertices = vertices;
    g.mapColors.resize(vertices.size() * 4);
    for (size_t i = 0; i < vertices.size(); i++) {
        const sandbox::MeshVertex &v = vertices[i];
        const int bits = int(v.layer + 0.5f);
        const int effects = (bits >> 12) & 15;
        const int layer = bits & 4095;
        const int cls = layer >= 8 ? (layer & 7) : layer;
        // SURF_TRANS33 / TRANS66, or glass (the shaders' screen door)
        const float alpha = (effects & 4) != 0 ? 0.33f
                          : (effects & 8) != 0 ? 0.66f
                          : cls == kGlassLayer  ? kGlassAlpha
                                                : 1.0f;
        g.mapColors[i * 4] = toByte(v.r);
        g.mapColors[i * 4 + 1] = toByte(v.g);
        g.mapColors[i * 4 + 2] = toByte(v.b);
        g.mapColors[i * 4 + 3] = toByte(alpha);
    }
    // no lightmap until setMapLightmap
    if (g.lightmap) gl.DeleteTextures(1, &g.lightmap);
    g.lightmap = 0;
    g.lightmapW = g.lightmapH = 0;
    lightmapTex_ = 0;
    g.lightUvs.clear();
    g.buildGroups(mapRanges_);
}

void DesktopRenderer::gl1SetMapLightmap(ekron::gl::Api &gl, const std::vector<float> &uvs, int width, int height,
                                        const std::vector<uint8_t> &rgba) {
    Gl1 &g = *gl1_;
    if (g.lightmap) gl.DeleteTextures(1, &g.lightmap);
    g.lightmap = 0;
    g.lightmapW = g.lightmapH = 0;
    lightmapTex_ = 0;
    g.lightUvs.clear();
    if (uvs.size() == g.mapVertices.size() * 2 && width > 0 && height > 0 &&
        rgba.size() == size_t(width) * size_t(height) * 4) {
        g.lightUvs = uvs;
        gl.GenTextures(1, &g.lightmap);
        gl.BindTexture(GL_TEXTURE_2D, g.lightmap);
        ekron::gl::uploadTexture2D(gl, width, height, rgba.data(), false);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
        gl.BindTexture(GL_TEXTURE_2D, 0);
        g.lightmapW = width;
        g.lightmapH = height;
        lightmapTex_ = g.lightmap;
    }
    g.buildGroups(mapRanges_);
}

void DesktopRenderer::gl1UpdateMapLightmap(ekron::gl::Api &gl, const std::vector<uint8_t> &rgba) {
    Gl1 &g = *gl1_;
    if (!g.lightmap || rgba.size() != size_t(g.lightmapW) * size_t(g.lightmapH) * 4) return;
    gl.BindTexture(GL_TEXTURE_2D, g.lightmap);
    ekron::gl::uploadTexture2D(gl, g.lightmapW, g.lightmapH, rgba.data(), false);
    gl.BindTexture(GL_TEXTURE_2D, 0);
}

bool DesktopRenderer::gl1SetMapTextures(ekron::gl::Api &gl, int size, int count, const std::vector<uint8_t> &rgba) {
    Gl1 &g = *gl1_;
    for (GLuint &t : g.mapTextures)
        if (t) gl.DeleteTextures(1, &t);
    g.mapTextures.clear();
    mapTexturesTex_ = 0;
    if (size <= 0 || count <= 0 || rgba.size() != size_t(size) * size_t(size) * 4 * size_t(count)) return false;
    while (gl.GetError() != GL_NO_ERROR) {
    }
    g.mapTextures.assign(size_t(count), 0);
    gl.GenTextures(GLsizei(count), g.mapTextures.data());
    for (int i = 0; i < count; i++) {
        gl.BindTexture(GL_TEXTURE_2D, g.mapTextures[size_t(i)]);
        ekron::gl::uploadTexture2D(gl, size, size, rgba.data() + size_t(i) * size_t(size) * size_t(size) * 4, true);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR_MIPMAP_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_REPEAT));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_REPEAT));
    }
    gl.BindTexture(GL_TEXTURE_2D, 0);
    if (gl.GetError() != GL_NO_ERROR) { // out of texture memory
        gl.DeleteTextures(GLsizei(count), g.mapTextures.data());
        g.mapTextures.clear();
        return false;
    }
    mapTexturesTex_ = g.mapTextures[0];
    return true;
}

void DesktopRenderer::gl1SetMapSky(ekron::gl::Api &gl, int size, const std::vector<uint8_t> &rgba) {
    Gl1 &g = *gl1_;
    for (GLuint &t : g.sky)
        if (t) gl.DeleteTextures(1, &t);
    g.sky = {};
    skyTex_ = 0;
    if (size <= 0 || rgba.size() != size_t(size) * size_t(size) * 4 * 6) return;
    gl.GenTextures(6, g.sky.data());
    for (size_t face = 0; face < 6; face++) {
        gl.BindTexture(GL_TEXTURE_2D, g.sky[face]);
        // no mipmaps: they would seam where the faces meet
        ekron::gl::uploadTexture2D(gl, size, size, rgba.data() + face * size_t(size) * size_t(size) * 4, false);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ekron::gl::clampToEdge(gl));
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ekron::gl::clampToEdge(gl));
    }
    gl.BindTexture(GL_TEXTURE_2D, 0);
    skyTex_ = g.sky[0];
}

void DesktopRenderer::gl1ClearMapGeometry(ekron::gl::Api &gl) {
    Gl1 &g = *gl1_;
    g.releaseMap(gl);
    std::vector<sandbox::MeshVertex>().swap(g.mapVertices);
    std::vector<uint8_t>().swap(g.mapColors);
    std::vector<float>().swap(g.lightUvs);
    g.groups.clear();
    g.entityVertices.clear();
    g.effectVertices.clear();
    lightmapTex_ = mapTexturesTex_ = skyTex_ = 0;
    mapRanges_.clear();
    mapPoses_.clear();
    entityBatches_.clear();
    effectCount_ = 0;
    mapLights_.clear();
}

void DesktopRenderer::gl1SetMapEntities(const std::vector<EntityVertex> &vertices, std::vector<EntityBatch> batches) {
    Gl1 &g = *gl1_;
    entityBatches_.clear();
    g.entityVertices.clear();
    if (vertices.empty() || batches.empty()) return;
    g.entityVertices = vertices;
    const GLsizei total = static_cast<GLsizei>(vertices.size());
    for (EntityBatch &b : batches)
        if (b.count > 0 && b.first >= 0 && b.first + b.count <= total) entityBatches_.push_back(b);
}

void DesktopRenderer::gl1SetMapEffects(const std::vector<EffectVertex> &vertices, std::vector<DynamicLight> lights) {
    Gl1 &g = *gl1_;
    // kept for mapLights(); not drawn here
    if (lights.size() > kMaxMapLights) lights.resize(kMaxMapLights);
    mapLights_ = std::move(lights);
    g.effectVertices = vertices;
    effectCount_ = static_cast<GLsizei>(vertices.size());
}

void DesktopRenderer::gl1DrawMapTriangles(ekron::gl::Api &gl, const Mat4 &view, int pass) {
    Gl1 &g = *gl1_;
    if (g.mapVertices.empty() || g.groups.empty() || (pass == 1 && !mapSurfaces_.translucent)) return;
    const auto &verts = g.mapVertices;
    constexpr GLsizei stride = sizeof(sandbox::MeshVertex);
    clientArrays(gl, true, true, true, true);
    gl.VertexPointer(3, GL_FLOAT, stride, &verts[0].x);
    gl.NormalPointer(GL_FLOAT, stride, &verts[0].nx);
    gl.TexCoordPointer(2, GL_FLOAT, stride, &verts[0].u);
    gl.ColorPointer(4, GL_UNSIGNED_BYTE, 0, g.mapColors.data());
    if (pass == 1) { // R_DrawAlphaSurfaces
        gl.Enable(GL_BLEND);
        gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl.DepthMask(GL_FALSE);
    }
    const bool lightmapOn = g.lightmap != 0 && lightmapEnabled_;
    // the pose of a group's model, or null when it is hidden
    auto place = [&](const Gl1::Group &grp) -> bool {
        const int model = grp.range >= 0 ? mapRanges_[size_t(grp.range)].model : 0;
        const MapModelPose *pose = model > 0 && size_t(model) < mapPoses_.size() ? &mapPoses_[size_t(model)] : nullptr;
        if (pose && !pose->visible) return false;
        gl.LoadMatrixf(pose ? multiply(view, pose->transform).data() : view.data());
        return true;
    };
    auto layerOf = [&](const Gl1::Group &grp) {
        if (grp.slot <= 0) return grp.layer;
        const int model = grp.range >= 0 ? mapRanges_[size_t(grp.range)].model : 0;
        const auto &a = mapSurfaces_.animations;
        if (model >= 0 && size_t(model) < a.size() && size_t(grp.slot - 1) < a[size_t(model)].size())
            return int(a[size_t(model)][size_t(grp.slot - 1)]);
        return grp.layer;
    };
    bool lightmapPass = false;
    for (const Gl1::Group &grp : g.groups) {
        if (grp.pass != pass || !place(grp)) continue;
        const int layer = layerOf(grp);
        const int cls = layer >= 8 ? (layer & 7) : layer;
        const bool baked = grp.lightmapped && lightmapOn;
        lightmapPass |= baked;
        // warp and translucent faces: as drawn (kWorldFrag's effects & 13)
        if ((grp.effects & 13) != 0 || baked)
            gl.Disable(GL_LIGHTING);
        else
            gl.Enable(GL_LIGHTING);
        if (pass == 0) {
            if (cls == kGlassLayer) {
                gl.Enable(GL_BLEND);
                gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            } else {
                gl.Disable(GL_BLEND);
            }
        }
        // SURF_FLOWING scrolls (the warp itself isn't drawn)
        const float scroll = (grp.effects & 2) == 0 ? 0.0f
                           : (grp.effects & 1) != 0 ? mapSurfaces_.motion[2]
                                                    : mapSurfaces_.motion[1];
        if (scroll != 0.0f) {
            Mat4 t = kIdentity;
            t[12] = scroll;
            loadMatrix(gl, GL_TEXTURE, t);
        }
        bindTexture(gl, g.layerTexture(layer));
        gl.DrawElements(GL_TRIANGLES, GLsizei(grp.indices.size()), GL_UNSIGNED_INT, grp.indices.data());
        if (scroll != 0.0f) loadMatrix(gl, GL_TEXTURE, kIdentity);
    }
    gl.Disable(GL_LIGHTING);

    // Quake 2 lightmaps: colour x 2 x lightmap over what is there, on the
    // same depth. The fog of this pass is grey (x 1), so fogged faces keep
    // their fog colour.
    if (lightmapPass) {
        gl.DisableClientState(GL_NORMAL_ARRAY);
        gl.DisableClientState(GL_COLOR_ARRAY);
        gl.TexCoordPointer(2, GL_FLOAT, 0, g.lightUvs.data());
        gl.Color4f(1, 1, 1, 1);
        gl.Enable(GL_BLEND);
        gl.BlendFunc(GL_DST_COLOR, GL_SRC_COLOR);
        gl.DepthMask(GL_FALSE);
        gl.DepthFunc(GL_EQUAL);
        const float grey[4] = {0.5f, 0.5f, 0.5f, 1.0f};
        gl.Fogfv(GL_FOG_COLOR, grey);
        bindTexture(gl, g.lightmap);
        for (const Gl1::Group &grp : g.groups) {
            if (grp.pass != pass || !grp.lightmapped || !place(grp)) continue;
            gl.DrawElements(GL_TRIANGLES, GLsizei(grp.indices.size()), GL_UNSIGNED_INT, grp.indices.data());
        }
        const float fog[4] = {kHorizon[0], kHorizon[1], kHorizon[2], 1.0f};
        gl.Fogfv(GL_FOG_COLOR, fog);
        gl.DepthFunc(GL_LEQUAL);
        gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    gl.Disable(GL_BLEND);
    gl.DepthMask(GL_TRUE);
    gl.Disable(GL_TEXTURE_2D);
    gl.LoadMatrixf(view.data());
    clientArrays(gl, false, false, false, false);
}

void DesktopRenderer::gl1RenderMapWorld(ekron::gl::Api &gl, int drawableW, int drawableH,
                                        const DesktopGltfModel *mapModel, physics::Vec3 eye, float yaw, float pitch,
                                        float roll, const realms::ViewRect *view) {
    Gl1 &g = *gl1_;
    const realms::ViewRect v = view && view->width > 0 && view->height > 0 ? *view
                                                                          : realms::ViewRect{0, 0, drawableW, drawableH};
    const float aspect = float(std::max(v.width, 1)) / float(std::max(v.height, 1));
    gl.Viewport(v.x, drawableH - v.y - v.height, v.width, v.height);
    gl.DepthMask(GL_TRUE);
    gl.ClearColor(kHorizon[0], kHorizon[1], kHorizon[2], 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const Mat4 viewMat = viewMatrix(eye, yaw, pitch, roll);
    begin3d(gl, projection(focal_, aspect), viewMat);
    g.drawSky(gl, viewMatrix(eye, yaw, pitch, roll, false), skyMatrix_);
    gl.LoadMatrixf(viewMat.data());
    gl.Enable(GL_FOG);

    gl1DrawMapTriangles(gl, viewMat, 0);
    if (mapModel && mapModel->ready()) gl1DrawGltfModel(gl, *mapModel, viewMat, kIdentity, eye.x, eye.z, false, &mapPoses_);

    // entities: opaque, translucent, then (after the water and the effects)
    // the view weapon over a cleared depth buffer
    auto drawEntities = [&](int pass) {
        if (entityBatches_.empty() || g.entityVertices.empty()) return;
        constexpr GLsizei stride = sizeof(EntityVertex);
        clientArrays(gl, true, true, false, true);
        gl.VertexPointer(3, GL_FLOAT, stride, &g.entityVertices[0].x);
        gl.NormalPointer(GL_FLOAT, stride, &g.entityVertices[0].nx);
        gl.TexCoordPointer(2, GL_FLOAT, stride, &g.entityVertices[0].u);
        gl.LightModeli(GL_LIGHT_MODEL_TWO_SIDE, 1);
        for (const EntityBatch &b : entityBatches_) {
            const bool translucent = b.color.a < 0.999f;
            if (b.viewWeapon != (pass == 2)) continue;
            if (pass < 2 && translucent != (pass == 1)) continue;
            if (translucent) {
                gl.Enable(GL_BLEND);
                gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                gl.DepthMask(GL_FALSE);
            } else {
                gl.Disable(GL_BLEND);
                gl.DepthMask(GL_TRUE);
            }
            bindTexture(gl, b.texture);
            if (b.fullbright) {
                gl.Disable(GL_LIGHTING);
                gl.Color4f(b.color.r, b.color.g, b.color.b, b.color.a);
            } else if (b.lit && lightmapEnabled_) {
                // R_LightPoint, doubled (gl_modulate); no overbright here
                gl.Disable(GL_LIGHTING);
                gl.Color4f(b.color.r * std::min(2.0f * b.light[0], 1.0f), b.color.g * std::min(2.0f * b.light[1], 1.0f),
                           b.color.b * std::min(2.0f * b.light[2], 1.0f), b.color.a);
            } else {
                gl.Enable(GL_LIGHTING);
                gl.Color4f(b.color.r, b.color.g, b.color.b, b.color.a);
            }
            gl.LoadMatrixf(multiply(viewMat, b.transform).data());
            gl.DrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        gl.LightModeli(GL_LIGHT_MODEL_TWO_SIDE, 0);
        gl.Disable(GL_LIGHTING);
        gl.Disable(GL_BLEND);
        gl.Disable(GL_TEXTURE_2D);
        gl.DepthMask(GL_TRUE);
        gl.LoadMatrixf(viewMat.data());
        gl.Color4f(1, 1, 1, 1);
        clientArrays(gl, false, false, false, false);
    };
    drawEntities(0);
    drawEntities(1);
    gl1DrawMapTriangles(gl, viewMat, 1); // water, glass

    // particles, glows and beams (kEffectFrag): blended, depth tested, not written
    if (!g.effectVertices.empty()) {
        const auto &fx = g.effectVertices;
        constexpr GLsizei stride = sizeof(EffectVertex);
        gl.Disable(GL_FOG);
        gl.Enable(GL_BLEND);
        gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl.DepthMask(GL_FALSE);
        clientArrays(gl, true, false, true, true);
        gl.VertexPointer(3, GL_FLOAT, stride, &fx[0].x);
        gl.ColorPointer(4, GL_FLOAT, stride, &fx[0].r);
        gl.TexCoordPointer(2, GL_FLOAT, stride, &fx[0].u);
        Mat4 half = kIdentity; // uv -1..1 -> 0..1
        half[0] = half[5] = half[12] = half[13] = 0.5f;
        loadMatrix(gl, GL_TEXTURE, half);
        for (size_t i = 0; i < fx.size();) {
            const bool round = fx[i].shape < 0.5f;
            size_t j = i;
            while (j < fx.size() && (fx[j].shape < 0.5f) == round) j++;
            bindTexture(gl, round ? g.particle : 0);
            gl.DrawArrays(GL_TRIANGLES, GLint(i), GLsizei(j - i));
            i = j;
        }
        loadMatrix(gl, GL_TEXTURE, kIdentity);
        gl.Disable(GL_TEXTURE_2D);
        gl.Disable(GL_BLEND);
        gl.DepthMask(GL_TRUE);
        clientArrays(gl, false, false, false, false);
        gl.Enable(GL_FOG);
    }

    bool weapon = false;
    for (const EntityBatch &b : entityBatches_) weapon |= b.viewWeapon;
    if (weapon) {
        gl.DepthMask(GL_TRUE);
        gl.Clear(GL_DEPTH_BUFFER_BIT);
        drawEntities(2);
    }
    end3d(gl);
}

void DesktopRenderer::gl1FlushUi(ekron::gl::Api &gl, int drawableW, int drawableH) {
    Gl1 &g = *gl1_;
    gl.Viewport(0, 0, drawableW, drawableH);
    gl.Disable(GL_DEPTH_TEST);
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_LIGHTING);
    gl.Disable(GL_FOG);
    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl.TexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, static_cast<GLint>(GL_MODULATE));
    // logical pixels, top-left origin (kUiVert)
    Mat4 ortho = kIdentity;
    ortho[0] = 2.0f / float(uiLogicalW_);
    ortho[5] = -2.0f / float(uiLogicalH_);
    ortho[12] = -1.0f;
    ortho[13] = 1.0f;
    loadMatrix(gl, GL_PROJECTION, ortho);
    gl.LoadIdentity();
    Mat4 fontScale = kIdentity;
    fontScale[5] = g.fontV;

    constexpr GLsizei stride = sizeof(UiVertex);
    clientArrays(gl, true, false, true, true);
    gl.VertexPointer(2, GL_FLOAT, stride, &uiVertices_[0].x);
    gl.TexCoordPointer(2, GL_FLOAT, stride, &uiVertices_[0].u);
    gl.ColorPointer(4, GL_FLOAT, stride, &uiVertices_[0].r);
    const GLint total = GLint(uiVertices_.size());
    for (const auto &cmd : uiCmds_) {
        const GLint end = std::min(cmd.first + cmd.count, total);
        // a command mixes solid quads and text (texture 0); split it by mode
        for (GLint i = cmd.first; i < end;) {
            const int mode = int(uiVertices_[size_t(i)].mode + 0.5f);
            GLint j = i;
            while (j < end && int(uiVertices_[size_t(j)].mode + 0.5f) == mode) j++;
            if (mode == 1) { // font alpha: discard below 0.1 like kUiFrag
                bindTexture(gl, g.font);
                loadMatrix(gl, GL_TEXTURE, fontScale);
                gl.Enable(GL_ALPHA_TEST);
                gl.AlphaFunc(GL_GEQUAL, 0.1f);
            } else {
                bindTexture(gl, mode == 2 ? cmd.texture : 0);
                loadMatrix(gl, GL_TEXTURE, kIdentity);
                gl.Disable(GL_ALPHA_TEST);
            }
            gl.DrawArrays(GL_TRIANGLES, i, j - i);
            i = j;
        }
    }
    clientArrays(gl, false, false, false, false);
    loadMatrix(gl, GL_TEXTURE, kIdentity);
    loadMatrix(gl, GL_PROJECTION, kIdentity);
    gl.Disable(GL_ALPHA_TEST);
    gl.Disable(GL_TEXTURE_2D);
    gl.Disable(GL_BLEND);
    gl.Enable(GL_DEPTH_TEST);
    gl.Color4f(1, 1, 1, 1);
}

} // namespace ekron::desktop
