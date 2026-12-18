//
//  ShaderTypes.h
//  realms Shared
//

#ifndef ShaderTypes_h
#define ShaderTypes_h

#ifdef __METAL_VERSION__
#define NS_ENUM(_type, _name) enum _name : _type _name; enum _name : _type
typedef metal::int32_t EnumBackingType;
#else
#import <Foundation/Foundation.h>
typedef NSInteger EnumBackingType;
#endif

#include <simd/simd.h>

typedef NS_ENUM(EnumBackingType, BufferIndex)
{
    BufferIndexMeshPositions = 0,
    BufferIndexMeshGenerics  = 1,
    BufferIndexUniforms      = 2
};

typedef NS_ENUM(EnumBackingType, VertexAttribute)
{
    VertexAttributePosition  = 0,
    VertexAttributeTexcoord  = 1,
};

typedef NS_ENUM(EnumBackingType, TextureIndex)
{
    TextureIndexColor    = 0,
};

typedef struct
{
    matrix_float4x4 projectionMatrix;
    matrix_float4x4 modelViewMatrix;
} Uniforms;

typedef struct
{
    simd_float4 eyeAspect;      // xyz = camera eye, w = viewport aspect
    simd_float4 anglesRoll;     // x = yaw, y = pitch, z = roll, w = focal length
                                // (realms/ViewFov.h; 0 = the sandbox's 1.37638)
    simd_float4 lightDirection; // xyz = directional light vector, w = brightness:
                                // realms::gammaExponent(vid_gamma) (0 = 1)
    simd_float4 lightColor;     // xyz = directional light linear RGB
    simd_float4 ambientColor;   // xyz = sky hemisphere linear RGB
    simd_int4   flags;          // x = texturesReady (0/1)
} SandboxSceneUniforms;

typedef struct
{
    matrix_float4x4 objectTransform;
    simd_float4     baseColorFactor;
    simd_float4     materialParams; // x = roughness, y = alphaCutoff
    simd_int4       drawFlags;      // x = modelPass, y = previewPass, z = modelTextured, w = alphaMode
} SandboxDrawUniforms;

// Realms map mode with the Quake 2 stack (quakeMapFragment, buffer 3;
// quakeMapVertex, buffer 4): BSP lightmaps, Quake 2 entity light, the
// dynamic lights and the surface effects (mapview::kMapEffectShift).
#define SANDBOX_MAX_DLIGHTS 32 // Quake 2's MAX_DLIGHTS
typedef struct
{
    simd_float4 lights[SANDBOX_MAX_DLIGHTS];      // xyz = render-space position, w = radius (metres)
    simd_float4 lightColors[SANDBOX_MAX_DLIGHTS]; // xyz = linear RGB
    simd_int4   modeCount;      // x = mode (0 sandbox sun, 1 lightmapped world,
                                //      2 entity lit by `light`, 3 fullbright),
                                // y = dynamic lights in use (0...SANDBOX_MAX_DLIGHTS),
                                // z = 1: the map's textures are on texture(3),
                                // w = map pass: 0 opaque faces, 1 translucent ones
    simd_float4 light;          // xyz = Quake 2 light value at the entity (mode 2)
    simd_float4 surface;        // mapview::mapSurfaceMotion: warp phase, flowing
                                // scroll, flowing warp scroll
    simd_int4   animation[8];   // current layer of animation slots 0..31
                                // (mapview::Quake2View::animationLayers)
} SandboxQuakeUniforms;

typedef struct
{
    simd_float4 anglesRollAspect; // x = yaw, y = pitch, z = roll, w = aspect
    simd_int4   skyFlags;         // x = 1: the Quake 2 skybox on texture(0) (map mode)
    simd_float4 skyAxes[3];       // columns (xyz) of realms::MapSky::renderToSky
    simd_float4 focal;            // x = focal length (0 = the sandbox's 1.37638),
                                  // y = brightness, realms::gammaExponent(vid_gamma) (0 = 1)
} SandboxSkyUniforms;

typedef struct
{
    simd_float4 rectNdc;    // x = centerX, y = centerY, z = halfWidth, w = halfHeight
    simd_float4 borderSize; // x = borderU, y = borderV
} SandboxPipUniforms;

// Sun shadows (realms/SunShadows.h, r_shadows): sandboxFragment's buffer 4,
// the cascades in the depth texture array on texture(5). shadowVertex's
// buffer 1 is one cascade's matrix.
#define SANDBOX_MAX_SHADOW_CASCADES 4 // realms::kMaxShadowCascades
typedef struct
{
    matrix_float4x4 matrices[SANDBOX_MAX_SHADOW_CASCADES]; // realms::zeroToOneDepth of each cascade
    simd_float4 splits;  // view depth where each cascade ends
    simd_float4 texels;  // metres per texel of each cascade
    simd_float4 forward; // xyz = the camera's forward
    simd_int4   flags;   // x = cascades in use (0: no shadows), y = 1: 3x3 lookups
} SandboxShadowUniforms;

// r_quality's post pass (realms/GraphicsQuality.h)
typedef struct
{
    simd_float4 viewRect; // the viewport in drawable pixels: x, y (top-left), width, height
    simd_float4 params;   // x = r_exposure * kFilmicExposureBias, y = r_grade, z = r_vignette,
                          // w = realms::gammaExponent(vid_gamma)
} SandboxPostUniforms;

#ifndef __METAL_VERSION__
#include <TargetConditionals.h>
#if defined(__OBJC__) && TARGET_OS_IOS
#import "SandboxBridge.h"
#endif
#endif

#endif /* ShaderTypes_h */
