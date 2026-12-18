#pragma once
// Self-contained OpenGL 3.3 Core / OpenGL ES 3.0 loader backed by
// SDL_GL_GetProcAddress. Avoids platform-specific OpenGL header differences
// and deprecation warnings on macOS & Linux. Every entry point of Api::load
// is in both APIs, so one renderer runs on desktop GL and on GLES-only GPUs
// (handhelds such as the Anbernic RG40XXH, Mali-G31).
//
// Api::loadLegacy is the other path: an OpenGL 1.1 context or newer
// (compatibility profile) for the fixed-function renderer
// (DesktopRendererGL1.cpp, vid_renderer gl1) on GPUs and drivers without
// OpenGL 3.3, down to Windows' own software OpenGL 1.1.

#if defined(__has_include)
#if __has_include(<SDL.h>)
#include <SDL.h>
#elif __has_include(<SDL2/SDL.h>)
#include <SDL2/SDL.h>
#else
#include <SDL.h>
#endif
#else
#include <SDL.h>
#endif
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <vector>

using GLenum     = unsigned int;
using GLboolean  = unsigned char;
using GLbitfield = unsigned int;
using GLvoid     = void;
using GLbyte     = int8_t;
using GLshort    = int16_t;
using GLint      = int32_t;
using GLubyte    = uint8_t;
using GLushort   = uint16_t;
using GLuint     = uint32_t;
using GLsizei    = int32_t;
using GLfloat    = float;
using GLclampf   = float;
using GLdouble   = double;
using GLchar     = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr   = std::ptrdiff_t;

#ifndef APIENTRY
#if defined(_WIN32)
#define APIENTRY __stdcall
#else
#define APIENTRY
#endif
#endif
#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

constexpr GLboolean GL_FALSE = 0;
constexpr GLboolean GL_TRUE  = 1;

constexpr GLbitfield GL_DEPTH_BUFFER_BIT   = 0x00000100;
constexpr GLbitfield GL_COLOR_BUFFER_BIT   = 0x00004000;

constexpr GLenum GL_TRIANGLES              = 0x0004;
constexpr GLenum GL_LEQUAL                 = 0x0203;
constexpr GLenum GL_SRC_ALPHA              = 0x0302;
constexpr GLenum GL_ONE_MINUS_SRC_ALPHA    = 0x0303;
constexpr GLenum GL_FRONT_AND_BACK         = 0x0408;
constexpr GLenum GL_CULL_FACE              = 0x0B44;
constexpr GLenum GL_DEPTH_TEST             = 0x0B71;
constexpr GLenum GL_BLEND                  = 0x0BE2;
constexpr GLenum GL_UNPACK_ALIGNMENT       = 0x0CF5;
constexpr GLenum GL_PACK_ALIGNMENT         = 0x0D05;
constexpr GLenum GL_UNPACK_ROW_LENGTH      = 0x0CF2;
constexpr GLenum GL_TEXTURE_2D             = 0x0DE1;
constexpr GLenum GL_UNSIGNED_BYTE          = 0x1401;
constexpr GLenum GL_FLOAT                  = 0x1406;
constexpr GLenum GL_RGBA                   = 0x1908;
constexpr GLenum GL_BGRA                   = 0x80E1;
constexpr GLenum GL_NEAREST                = 0x2600;
constexpr GLenum GL_LINEAR                 = 0x2601;
constexpr GLenum GL_NEAREST_MIPMAP_NEAREST = 0x2700;
constexpr GLenum GL_LINEAR_MIPMAP_NEAREST  = 0x2701;
constexpr GLenum GL_NEAREST_MIPMAP_LINEAR  = 0x2702;
constexpr GLenum GL_LINEAR_MIPMAP_LINEAR   = 0x2703;
constexpr GLenum GL_TEXTURE_MAG_FILTER     = 0x2800;
constexpr GLenum GL_TEXTURE_MIN_FILTER     = 0x2801;
constexpr GLenum GL_TEXTURE_WRAP_S         = 0x2802;
constexpr GLenum GL_TEXTURE_WRAP_T         = 0x2803;
constexpr GLenum GL_REPEAT                 = 0x2901;
constexpr GLenum GL_RGBA8                  = 0x8058;
constexpr GLenum GL_CLAMP_TO_EDGE          = 0x812F;
constexpr GLenum GL_DEPTH_COMPONENT24      = 0x81A6;
constexpr GLenum GL_MIRRORED_REPEAT        = 0x8370;
constexpr GLenum GL_TEXTURE0               = 0x84C0;
constexpr GLenum GL_TEXTURE1               = 0x84C1;
constexpr GLenum GL_TEXTURE2               = 0x84C2;
constexpr GLenum GL_TEXTURE3               = 0x84C3;
constexpr GLenum GL_TEXTURE4               = 0x84C4;
constexpr GLenum GL_TEXTURE5               = 0x84C5;
constexpr GLenum GL_NO_ERROR               = 0;
constexpr GLenum GL_ARRAY_BUFFER           = 0x8892;
constexpr GLenum GL_STATIC_DRAW            = 0x88E4;
constexpr GLenum GL_DYNAMIC_DRAW           = 0x88E8;
constexpr GLenum GL_FRAGMENT_SHADER        = 0x8B30;
constexpr GLenum GL_VERTEX_SHADER          = 0x8B31;
constexpr GLenum GL_COMPILE_STATUS         = 0x8B81;
constexpr GLenum GL_LINK_STATUS            = 0x8B82;
constexpr GLenum GL_SRGB8_ALPHA8           = 0x8C43;
constexpr GLenum GL_RGBA16F                = 0x881A; // the half-float scene target (realms/GraphicsQuality.h)
constexpr GLenum GL_HALF_FLOAT             = 0x140B;
// sun shadows (realms/SunShadows.h): a depth texture array with compare mode
constexpr GLenum GL_NONE                   = 0;
constexpr GLenum GL_DEPTH_COMPONENT        = 0x1902;
constexpr GLenum GL_POLYGON_OFFSET_FILL    = 0x8037;
constexpr GLenum GL_TEXTURE_COMPARE_MODE   = 0x884C;
constexpr GLenum GL_TEXTURE_COMPARE_FUNC   = 0x884D;
constexpr GLenum GL_COMPARE_REF_TO_TEXTURE = 0x884E;
constexpr GLenum GL_TEXTURE_2D_ARRAY       = 0x8C1A;
constexpr GLenum GL_FRAMEBUFFER_COMPLETE   = 0x8CD5;
constexpr GLenum GL_COLOR_ATTACHMENT0      = 0x8CE0;
constexpr GLenum GL_DEPTH_ATTACHMENT       = 0x8D00;
constexpr GLenum GL_FRAMEBUFFER            = 0x8D40;
constexpr GLenum GL_RENDERBUFFER           = 0x8D41;

// OpenGL 1.x fixed function (legacy contexts only)
constexpr GLenum GL_ZERO                   = 0;
constexpr GLenum GL_ONE                    = 1;
constexpr GLenum GL_SRC_COLOR              = 0x0300;
constexpr GLenum GL_DST_COLOR              = 0x0306;
constexpr GLenum GL_EQUAL                  = 0x0202;
constexpr GLenum GL_GREATER                = 0x0204;
constexpr GLenum GL_GEQUAL                 = 0x0206;
constexpr GLenum GL_COMPILE                = 0x1300;
constexpr GLenum GL_UNSIGNED_INT           = 0x1405;
constexpr GLenum GL_MODELVIEW              = 0x1700;
constexpr GLenum GL_PROJECTION             = 0x1701;
constexpr GLenum GL_TEXTURE                = 0x1702;
constexpr GLenum GL_RGB                    = 0x1907;
constexpr GLenum GL_SMOOTH                 = 0x1D01;
constexpr GLenum GL_REPLACE                = 0x1E01;
constexpr GLenum GL_VENDOR                 = 0x1F00;
constexpr GLenum GL_RENDERER               = 0x1F01;
constexpr GLenum GL_VERSION                = 0x1F02;
constexpr GLenum GL_EXTENSIONS             = 0x1F03;
constexpr GLenum GL_MODULATE               = 0x2100;
constexpr GLenum GL_TEXTURE_ENV_MODE       = 0x2200;
constexpr GLenum GL_TEXTURE_ENV            = 0x2300;
constexpr GLenum GL_CLAMP                  = 0x2900;
constexpr GLenum GL_LIGHT_MODEL_TWO_SIDE   = 0x0B52;
constexpr GLenum GL_LIGHT_MODEL_AMBIENT    = 0x0B53;
constexpr GLenum GL_LIGHTING               = 0x0B50;
constexpr GLenum GL_COLOR_MATERIAL         = 0x0B57;
constexpr GLenum GL_FOG                    = 0x0B60;
constexpr GLenum GL_FOG_DENSITY            = 0x0B62;
constexpr GLenum GL_FOG_MODE               = 0x0B65;
constexpr GLenum GL_FOG_COLOR              = 0x0B66;
constexpr GLenum GL_NORMALIZE              = 0x0BA1;
constexpr GLenum GL_ALPHA_TEST             = 0x0BC0;
constexpr GLenum GL_MAX_TEXTURE_SIZE       = 0x0D33;
constexpr GLenum GL_EXP2                   = 0x0801;
constexpr GLenum GL_AMBIENT                = 0x1200;
constexpr GLenum GL_DIFFUSE                = 0x1201;
constexpr GLenum GL_POSITION               = 0x1203;
constexpr GLenum GL_AMBIENT_AND_DIFFUSE    = 0x1602;
constexpr GLenum GL_LIGHT0                 = 0x4000;
constexpr GLenum GL_VERTEX_ARRAY           = 0x8074;
constexpr GLenum GL_NORMAL_ARRAY           = 0x8075;
constexpr GLenum GL_COLOR_ARRAY            = 0x8076;
constexpr GLenum GL_TEXTURE_COORD_ARRAY    = 0x8078;

namespace ekron::gl {

using PFN_glViewport               = void (APIENTRYP)(GLint, GLint, GLsizei, GLsizei);
using PFN_glClearColor             = void (APIENTRYP)(GLfloat, GLfloat, GLfloat, GLfloat);
using PFN_glClear                  = void (APIENTRYP)(GLbitfield);
using PFN_glEnable                 = void (APIENTRYP)(GLenum);
using PFN_glDisable                = void (APIENTRYP)(GLenum);
using PFN_glDepthMask              = void (APIENTRYP)(GLboolean);
using PFN_glDepthFunc              = void (APIENTRYP)(GLenum);
using PFN_glBlendFunc              = void (APIENTRYP)(GLenum, GLenum);
using PFN_glPixelStorei            = void (APIENTRYP)(GLenum, GLint);
using PFN_glReadPixels             = void (APIENTRYP)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
using PFN_glDrawArrays             = void (APIENTRYP)(GLenum, GLint, GLsizei);
using PFN_glGenTextures            = void (APIENTRYP)(GLsizei, GLuint *);
using PFN_glDeleteTextures         = void (APIENTRYP)(GLsizei, const GLuint *);
using PFN_glBindTexture            = void (APIENTRYP)(GLenum, GLuint);
using PFN_glActiveTexture          = void (APIENTRYP)(GLenum);
using PFN_glTexParameteri          = void (APIENTRYP)(GLenum, GLenum, GLint);
using PFN_glTexImage2D             = void (APIENTRYP)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
using PFN_glTexSubImage2D          = void (APIENTRYP)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
using PFN_glTexImage3D             = void (APIENTRYP)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
using PFN_glTexSubImage3D          = void (APIENTRYP)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void *);
using PFN_glGenerateMipmap         = void (APIENTRYP)(GLenum);
using PFN_glGetError               = GLenum (APIENTRYP)(void);
using PFN_glGenBuffers             = void (APIENTRYP)(GLsizei, GLuint *);
using PFN_glDeleteBuffers          = void (APIENTRYP)(GLsizei, const GLuint *);
using PFN_glBindBuffer             = void (APIENTRYP)(GLenum, GLuint);
using PFN_glBufferData             = void (APIENTRYP)(GLenum, GLsizeiptr, const void *, GLenum);
using PFN_glGenVertexArrays        = void (APIENTRYP)(GLsizei, GLuint *);
using PFN_glDeleteVertexArrays     = void (APIENTRYP)(GLsizei, const GLuint *);
using PFN_glBindVertexArray        = void (APIENTRYP)(GLuint);
using PFN_glEnableVertexAttribArray = void (APIENTRYP)(GLuint);
using PFN_glVertexAttribPointer    = void (APIENTRYP)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
using PFN_glCreateShader           = GLuint (APIENTRYP)(GLenum);
using PFN_glDeleteShader           = void (APIENTRYP)(GLuint);
using PFN_glShaderSource           = void (APIENTRYP)(GLuint, GLsizei, const GLchar *const *, const GLint *);
using PFN_glCompileShader          = void (APIENTRYP)(GLuint);
using PFN_glGetShaderiv            = void (APIENTRYP)(GLuint, GLenum, GLint *);
using PFN_glGetShaderInfoLog       = void (APIENTRYP)(GLuint, GLsizei, GLsizei *, GLchar *);
using PFN_glCreateProgram          = GLuint (APIENTRYP)(void);
using PFN_glDeleteProgram          = void (APIENTRYP)(GLuint);
using PFN_glAttachShader           = void (APIENTRYP)(GLuint, GLuint);
using PFN_glLinkProgram            = void (APIENTRYP)(GLuint);
using PFN_glGetProgramiv           = void (APIENTRYP)(GLuint, GLenum, GLint *);
using PFN_glGetProgramInfoLog      = void (APIENTRYP)(GLuint, GLsizei, GLsizei *, GLchar *);
using PFN_glUseProgram             = void (APIENTRYP)(GLuint);
using PFN_glGetUniformLocation     = GLint (APIENTRYP)(GLuint, const GLchar *);
using PFN_glUniform1i              = void (APIENTRYP)(GLint, GLint);
using PFN_glUniform1iv             = void (APIENTRYP)(GLint, GLsizei, const GLint *);
using PFN_glUniform1f              = void (APIENTRYP)(GLint, GLfloat);
using PFN_glUniform2f              = void (APIENTRYP)(GLint, GLfloat, GLfloat);
using PFN_glUniform3f              = void (APIENTRYP)(GLint, GLfloat, GLfloat, GLfloat);
using PFN_glUniform4f              = void (APIENTRYP)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFN_glUniform4fv             = void (APIENTRYP)(GLint, GLsizei, const GLfloat *);
using PFN_glUniformMatrix3fv       = void (APIENTRYP)(GLint, GLsizei, GLboolean, const GLfloat *);
using PFN_glUniformMatrix4fv       = void (APIENTRYP)(GLint, GLsizei, GLboolean, const GLfloat *);
using PFN_glGenFramebuffers        = void (APIENTRYP)(GLsizei, GLuint *);
using PFN_glDeleteFramebuffers     = void (APIENTRYP)(GLsizei, const GLuint *);
using PFN_glBindFramebuffer        = void (APIENTRYP)(GLenum, GLuint);
using PFN_glFramebufferTexture2D   = void (APIENTRYP)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFN_glGenRenderbuffers       = void (APIENTRYP)(GLsizei, GLuint *);
using PFN_glDeleteRenderbuffers    = void (APIENTRYP)(GLsizei, const GLuint *);
using PFN_glBindRenderbuffer       = void (APIENTRYP)(GLenum, GLuint);
using PFN_glRenderbufferStorage    = void (APIENTRYP)(GLenum, GLenum, GLsizei, GLsizei);
using PFN_glFramebufferRenderbuffer = void (APIENTRYP)(GLenum, GLenum, GLenum, GLuint);
using PFN_glCheckFramebufferStatus = GLenum (APIENTRYP)(GLenum);
using PFN_glGetString              = const GLubyte *(APIENTRYP)(GLenum);
using PFN_glGetIntegerv            = void (APIENTRYP)(GLenum, GLint *);
using PFN_glFramebufferTextureLayer = void (APIENTRYP)(GLenum, GLenum, GLuint, GLint, GLint);
using PFN_glDrawBuffers            = void (APIENTRYP)(GLsizei, const GLenum *);
using PFN_glReadBuffer             = void (APIENTRYP)(GLenum);
using PFN_glPolygonOffset          = void (APIENTRYP)(GLfloat, GLfloat);
// OpenGL 1.1 fixed function
using PFN_glMatrixMode             = void (APIENTRYP)(GLenum);
using PFN_glLoadMatrixf            = void (APIENTRYP)(const GLfloat *);
using PFN_glLoadIdentity           = void (APIENTRYP)(void);
using PFN_glEnableClientState      = void (APIENTRYP)(GLenum);
using PFN_glDisableClientState     = void (APIENTRYP)(GLenum);
using PFN_glVertexPointer          = void (APIENTRYP)(GLint, GLenum, GLsizei, const void *);
using PFN_glNormalPointer          = void (APIENTRYP)(GLenum, GLsizei, const void *);
using PFN_glColorPointer           = void (APIENTRYP)(GLint, GLenum, GLsizei, const void *);
using PFN_glTexCoordPointer        = void (APIENTRYP)(GLint, GLenum, GLsizei, const void *);
using PFN_glDrawElements           = void (APIENTRYP)(GLenum, GLsizei, GLenum, const void *);
using PFN_glColor4f                = void (APIENTRYP)(GLfloat, GLfloat, GLfloat, GLfloat);
using PFN_glTexEnvi                = void (APIENTRYP)(GLenum, GLenum, GLint);
using PFN_glAlphaFunc              = void (APIENTRYP)(GLenum, GLclampf);
using PFN_glFogi                   = void (APIENTRYP)(GLenum, GLint);
using PFN_glFogf                   = void (APIENTRYP)(GLenum, GLfloat);
using PFN_glFogfv                  = void (APIENTRYP)(GLenum, const GLfloat *);
using PFN_glLightfv                = void (APIENTRYP)(GLenum, GLenum, const GLfloat *);
using PFN_glLightModelfv           = void (APIENTRYP)(GLenum, const GLfloat *);
using PFN_glLightModeli            = void (APIENTRYP)(GLenum, GLint);
using PFN_glColorMaterial          = void (APIENTRYP)(GLenum, GLenum);
using PFN_glShadeModel             = void (APIENTRYP)(GLenum);
using PFN_glGenLists               = GLuint (APIENTRYP)(GLsizei);
using PFN_glNewList                = void (APIENTRYP)(GLuint, GLenum);
using PFN_glEndList                = void (APIENTRYP)(void);
using PFN_glCallList               = void (APIENTRYP)(GLuint);
using PFN_glDeleteLists            = void (APIENTRYP)(GLuint, GLsizei);
using PFN_glCopyTexSubImage2D      = void (APIENTRYP)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei);

// The renderer's shaders are GLSL 330 core. On OpenGL ES the first line
// "#version 330 core" becomes this prelude (GLSL ES 3.00 with explicit
// precisions; sampler2DArray has no default one). tools/validate_desktop_shaders.py
// checks every shader in both forms.
constexpr const char *kDesktopShaderVersion = "#version 330 core\n";
constexpr const char *kGlesShaderPrelude = "#version 300 es\n"
                                           "precision highp float;\n"
                                           "precision highp int;\n"
                                           "precision highp sampler2D;\n"
                                           "precision highp sampler2DArray;\n"
                                           "precision highp sampler2DArrayShadow;\n";

inline std::string shaderSource(const char *source, bool es) {
    std::string text(source ? source : "");
    const std::string desktop(kDesktopShaderVersion);
    if (es && text.compare(0, desktop.size(), desktop) == 0) text.replace(0, desktop.size(), kGlesShaderPrelude);
    return text;
}

// The context to ask SDL for first: OpenGL ES 3.0 where the build defaults to
// it (EKRON_GLES, handheld builds) or EKRON_GLES=1 asks for it, else OpenGL
// 3.3 Core; main.cpp falls back to the other one when it fails.
inline bool preferGles() {
    if (const char *env = std::getenv("EKRON_GLES"); env && env[0] != '\0') return std::string(env) != "0";
#if defined(EKRON_GLES_DEFAULT) && EKRON_GLES_DEFAULT
    return true;
#else
    return false;
#endif
}

// SDL attributes for an OpenGL 1.x/2.x context without a profile (the
// compatibility profile where there are profiles, Apple's legacy 2.1
// context on macOS); call before SDL_CreateWindow. Below 3.0, SDL creates it
// the old way (wglCreateContext, glXCreateContext), which any driver takes.
inline void setLegacyContextAttributes() {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

// SDL attributes for the context; call before SDL_CreateWindow.
inline void setContextAttributes(bool es) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
#if defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, es ? 0 : SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

struct Api {
    bool es = false; // an OpenGL ES 3.0 context (see shaderSource)
    // A legacy context (loadLegacy): fixed function, no shaders, buffers,
    // vertex arrays, framebuffers, array textures or glGenerateMipmap.
    bool legacy = false;
    // What the legacy context has beyond OpenGL 1.1 (always true on the
    // core and ES contexts): textures of any size, GL_BGRA uploads,
    // GL_CLAMP_TO_EDGE.
    bool npot = true;
    bool bgra = true;
    bool edgeClamp = true;
    GLint maxTextureSize = 4096;
    int versionMajor = 0, versionMinor = 0; // glGetString(GL_VERSION)
    PFN_glViewport                Viewport = nullptr;
    PFN_glClearColor              ClearColor = nullptr;
    PFN_glClear                   Clear = nullptr;
    PFN_glEnable                  Enable = nullptr;
    PFN_glDisable                 Disable = nullptr;
    PFN_glDepthMask               DepthMask = nullptr;
    PFN_glDepthFunc               DepthFunc = nullptr;
    PFN_glBlendFunc               BlendFunc = nullptr;
    PFN_glPixelStorei             PixelStorei = nullptr;
    PFN_glReadPixels              ReadPixels = nullptr; // screenshot
    PFN_glDrawArrays              DrawArrays = nullptr;
    PFN_glGenTextures             GenTextures = nullptr;
    PFN_glDeleteTextures          DeleteTextures = nullptr;
    PFN_glBindTexture             BindTexture = nullptr;
    PFN_glActiveTexture           ActiveTexture = nullptr;
    PFN_glTexParameteri           TexParameteri = nullptr;
    PFN_glTexImage2D              TexImage2D = nullptr;
    PFN_glTexSubImage2D           TexSubImage2D = nullptr;
    PFN_glTexImage3D              TexImage3D = nullptr;
    PFN_glTexSubImage3D           TexSubImage3D = nullptr;
    PFN_glGenerateMipmap          GenerateMipmap = nullptr;
    PFN_glGetError                GetError = nullptr;
    PFN_glGenBuffers              GenBuffers = nullptr;
    PFN_glDeleteBuffers           DeleteBuffers = nullptr;
    PFN_glBindBuffer              BindBuffer = nullptr;
    PFN_glBufferData              BufferData = nullptr;
    PFN_glGenVertexArrays         GenVertexArrays = nullptr;
    PFN_glDeleteVertexArrays      DeleteVertexArrays = nullptr;
    PFN_glBindVertexArray         BindVertexArray = nullptr;
    PFN_glEnableVertexAttribArray EnableVertexAttribArray = nullptr;
    PFN_glVertexAttribPointer     VertexAttribPointer = nullptr;
    PFN_glCreateShader            CreateShader = nullptr;
    PFN_glDeleteShader            DeleteShader = nullptr;
    PFN_glShaderSource            ShaderSource = nullptr;
    PFN_glCompileShader           CompileShader = nullptr;
    PFN_glGetShaderiv             GetShaderiv = nullptr;
    PFN_glGetShaderInfoLog        GetShaderInfoLog = nullptr;
    PFN_glCreateProgram           CreateProgram = nullptr;
    PFN_glDeleteProgram           DeleteProgram = nullptr;
    PFN_glAttachShader            AttachShader = nullptr;
    PFN_glLinkProgram             LinkProgram = nullptr;
    PFN_glGetProgramiv            GetProgramiv = nullptr;
    PFN_glGetProgramInfoLog       GetProgramInfoLog = nullptr;
    PFN_glUseProgram              UseProgram = nullptr;
    PFN_glGetUniformLocation      GetUniformLocation = nullptr;
    PFN_glUniform1i               Uniform1i = nullptr;
    PFN_glUniform1iv              Uniform1iv = nullptr;
    PFN_glUniform1f               Uniform1f = nullptr;
    PFN_glUniform2f               Uniform2f = nullptr;
    PFN_glUniform3f               Uniform3f = nullptr;
    PFN_glUniform4f               Uniform4f = nullptr;
    PFN_glUniform4fv              Uniform4fv = nullptr;
    PFN_glUniformMatrix3fv        UniformMatrix3fv = nullptr;
    PFN_glUniformMatrix4fv        UniformMatrix4fv = nullptr;
    PFN_glGenFramebuffers         GenFramebuffers = nullptr;
    PFN_glDeleteFramebuffers      DeleteFramebuffers = nullptr;
    PFN_glBindFramebuffer         BindFramebuffer = nullptr;
    PFN_glFramebufferTexture2D    FramebufferTexture2D = nullptr;
    PFN_glGenRenderbuffers        GenRenderbuffers = nullptr;
    PFN_glDeleteRenderbuffers     DeleteRenderbuffers = nullptr;
    PFN_glBindRenderbuffer        BindRenderbuffer = nullptr;
    PFN_glRenderbufferStorage     RenderbufferStorage = nullptr;
    PFN_glFramebufferRenderbuffer FramebufferRenderbuffer = nullptr;
    PFN_glCheckFramebufferStatus  CheckFramebufferStatus = nullptr;
    PFN_glGetString               GetString = nullptr;
    PFN_glGetIntegerv             GetIntegerv = nullptr;
    // sun shadows; optional: without them there are none
    PFN_glFramebufferTextureLayer FramebufferTextureLayer = nullptr;
    PFN_glDrawBuffers             DrawBuffers = nullptr;
    PFN_glReadBuffer              ReadBuffer = nullptr;
    PFN_glPolygonOffset           PolygonOffset = nullptr;
    bool shadowFunctions() const { return FramebufferTextureLayer && DrawBuffers && ReadBuffer && PolygonOffset; }
    // legacy contexts only
    PFN_glMatrixMode              MatrixMode = nullptr;
    PFN_glLoadMatrixf             LoadMatrixf = nullptr;
    PFN_glLoadIdentity            LoadIdentity = nullptr;
    PFN_glEnableClientState       EnableClientState = nullptr;
    PFN_glDisableClientState      DisableClientState = nullptr;
    PFN_glVertexPointer           VertexPointer = nullptr;
    PFN_glNormalPointer           NormalPointer = nullptr;
    PFN_glColorPointer            ColorPointer = nullptr;
    PFN_glTexCoordPointer         TexCoordPointer = nullptr;
    PFN_glDrawElements            DrawElements = nullptr;
    PFN_glColor4f                 Color4f = nullptr;
    PFN_glTexEnvi                 TexEnvi = nullptr;
    PFN_glAlphaFunc               AlphaFunc = nullptr;
    PFN_glFogi                    Fogi = nullptr;
    PFN_glFogf                    Fogf = nullptr;
    PFN_glFogfv                   Fogfv = nullptr;
    PFN_glLightfv                 Lightfv = nullptr;
    PFN_glLightModelfv            LightModelfv = nullptr;
    PFN_glLightModeli             LightModeli = nullptr;
    PFN_glColorMaterial           ColorMaterial = nullptr;
    PFN_glShadeModel              ShadeModel = nullptr;
    PFN_glGenLists                GenLists = nullptr;
    PFN_glNewList                 NewList = nullptr;
    PFN_glEndList                 EndList = nullptr;
    PFN_glCallList                CallList = nullptr;
    PFN_glDeleteLists             DeleteLists = nullptr;
    PFN_glCopyTexSubImage2D       CopyTexSubImage2D = nullptr;

    // "major.minor" at the start of GL_VERSION ("OpenGL ES 3.0 ..." on ES)
    void readVersion() {
        versionMajor = versionMinor = 0;
        const char *v = GetString ? reinterpret_cast<const char *>(GetString(GL_VERSION)) : nullptr;
        if (!v) return;
        while (*v && (*v < '0' || *v > '9')) ++v;
        versionMajor = std::atoi(v);
        while (*v >= '0' && *v <= '9') ++v;
        if (*v == '.') versionMinor = std::atoi(v + 1);
    }
    bool atLeast(int major, int minor) const {
        return versionMajor > major || (versionMajor == major && versionMinor >= minor);
    }
    // a name in GL_EXTENSIONS (legacy contexts; core ones list them per index)
    bool hasExtension(const char *name) const {
        const char *all = GetString ? reinterpret_cast<const char *>(GetString(GL_EXTENSIONS)) : nullptr;
        if (!all || !name || !*name) return false;
        const std::string list(all), word(name);
        for (size_t at = list.find(word); at != std::string::npos; at = list.find(word, at + 1)) {
            const size_t end = at + word.size();
            if ((at == 0 || list[at - 1] == ' ') && (end == list.size() || list[end] == ' ')) return true;
        }
        return false;
    }

    // OpenGL 1.1 and the fixed-function calls the GL1 renderer makes.
    bool loadLegacy() {
        bool ok = true;
        auto resolve = [&](auto &fn, const char *name) {
            void *p = SDL_GL_GetProcAddress(name);
            if (!p) ok = false;
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(p);
        };
        resolve(Viewport, "glViewport");
        resolve(ClearColor, "glClearColor");
        resolve(Clear, "glClear");
        resolve(Enable, "glEnable");
        resolve(Disable, "glDisable");
        resolve(DepthMask, "glDepthMask");
        resolve(DepthFunc, "glDepthFunc");
        resolve(BlendFunc, "glBlendFunc");
        resolve(PixelStorei, "glPixelStorei");
        resolve(ReadPixels, "glReadPixels");
        resolve(DrawArrays, "glDrawArrays");
        resolve(GenTextures, "glGenTextures");
        resolve(DeleteTextures, "glDeleteTextures");
        resolve(BindTexture, "glBindTexture");
        resolve(TexParameteri, "glTexParameteri");
        resolve(TexImage2D, "glTexImage2D");
        resolve(TexSubImage2D, "glTexSubImage2D");
        resolve(GetError, "glGetError");
        resolve(GetString, "glGetString");
        resolve(GetIntegerv, "glGetIntegerv");
        resolve(MatrixMode, "glMatrixMode");
        resolve(LoadMatrixf, "glLoadMatrixf");
        resolve(LoadIdentity, "glLoadIdentity");
        resolve(EnableClientState, "glEnableClientState");
        resolve(DisableClientState, "glDisableClientState");
        resolve(VertexPointer, "glVertexPointer");
        resolve(NormalPointer, "glNormalPointer");
        resolve(ColorPointer, "glColorPointer");
        resolve(TexCoordPointer, "glTexCoordPointer");
        resolve(DrawElements, "glDrawElements");
        resolve(Color4f, "glColor4f");
        resolve(TexEnvi, "glTexEnvi");
        resolve(AlphaFunc, "glAlphaFunc");
        resolve(Fogi, "glFogi");
        resolve(Fogf, "glFogf");
        resolve(Fogfv, "glFogfv");
        resolve(Lightfv, "glLightfv");
        resolve(LightModelfv, "glLightModelfv");
        resolve(LightModeli, "glLightModeli");
        resolve(ColorMaterial, "glColorMaterial");
        resolve(ShadeModel, "glShadeModel");
        resolve(GenLists, "glGenLists");
        resolve(NewList, "glNewList");
        resolve(EndList, "glEndList");
        resolve(CallList, "glCallList");
        resolve(DeleteLists, "glDeleteLists");
        resolve(CopyTexSubImage2D, "glCopyTexSubImage2D");
        if (!ok) return false;
        legacy = true;
        es = false;
        readVersion();
        npot = atLeast(2, 0) || hasExtension("GL_ARB_texture_non_power_of_two");
        bgra = atLeast(1, 2) || hasExtension("GL_EXT_bgra");
        edgeClamp = atLeast(1, 2) || hasExtension("GL_EXT_texture_edge_clamp") ||
                    hasExtension("GL_SGIS_texture_edge_clamp");
        maxTextureSize = 256; // OpenGL 1.1's minimum
        GetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
        if (maxTextureSize < 64) maxTextureSize = 64;
        return true;
    }

    bool load() {
        bool ok = true;
        auto resolve = [&](auto &fn, const char *name) {
            void *p = SDL_GL_GetProcAddress(name);
            if (!p) ok = false;
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(p);
        };
        resolve(Viewport, "glViewport");
        resolve(ClearColor, "glClearColor");
        resolve(Clear, "glClear");
        resolve(Enable, "glEnable");
        resolve(Disable, "glDisable");
        resolve(DepthMask, "glDepthMask");
        resolve(DepthFunc, "glDepthFunc");
        resolve(BlendFunc, "glBlendFunc");
        resolve(PixelStorei, "glPixelStorei");
        resolve(ReadPixels, "glReadPixels");
        resolve(DrawArrays, "glDrawArrays");
        resolve(GenTextures, "glGenTextures");
        resolve(DeleteTextures, "glDeleteTextures");
        resolve(BindTexture, "glBindTexture");
        resolve(ActiveTexture, "glActiveTexture");
        resolve(TexParameteri, "glTexParameteri");
        resolve(TexImage2D, "glTexImage2D");
        resolve(TexSubImage2D, "glTexSubImage2D");
        resolve(TexImage3D, "glTexImage3D");
        resolve(TexSubImage3D, "glTexSubImage3D");
        resolve(GenerateMipmap, "glGenerateMipmap");
        resolve(GetError, "glGetError");
        resolve(GenBuffers, "glGenBuffers");
        resolve(DeleteBuffers, "glDeleteBuffers");
        resolve(BindBuffer, "glBindBuffer");
        resolve(BufferData, "glBufferData");
        resolve(GenVertexArrays, "glGenVertexArrays");
        resolve(DeleteVertexArrays, "glDeleteVertexArrays");
        resolve(BindVertexArray, "glBindVertexArray");
        resolve(EnableVertexAttribArray, "glEnableVertexAttribArray");
        resolve(VertexAttribPointer, "glVertexAttribPointer");
        resolve(CreateShader, "glCreateShader");
        resolve(DeleteShader, "glDeleteShader");
        resolve(ShaderSource, "glShaderSource");
        resolve(CompileShader, "glCompileShader");
        resolve(GetShaderiv, "glGetShaderiv");
        resolve(GetShaderInfoLog, "glGetShaderInfoLog");
        resolve(CreateProgram, "glCreateProgram");
        resolve(DeleteProgram, "glDeleteProgram");
        resolve(AttachShader, "glAttachShader");
        resolve(LinkProgram, "glLinkProgram");
        resolve(GetProgramiv, "glGetProgramiv");
        resolve(GetProgramInfoLog, "glGetProgramInfoLog");
        resolve(UseProgram, "glUseProgram");
        resolve(GetUniformLocation, "glGetUniformLocation");
        resolve(Uniform1i, "glUniform1i");
        resolve(Uniform1iv, "glUniform1iv");
        resolve(Uniform1f, "glUniform1f");
        resolve(Uniform2f, "glUniform2f");
        resolve(Uniform3f, "glUniform3f");
        resolve(Uniform4f, "glUniform4f");
        resolve(Uniform4fv, "glUniform4fv");
        resolve(UniformMatrix3fv, "glUniformMatrix3fv");
        resolve(UniformMatrix4fv, "glUniformMatrix4fv");
        resolve(GenFramebuffers, "glGenFramebuffers");
        resolve(DeleteFramebuffers, "glDeleteFramebuffers");
        resolve(BindFramebuffer, "glBindFramebuffer");
        resolve(FramebufferTexture2D, "glFramebufferTexture2D");
        resolve(GenRenderbuffers, "glGenRenderbuffers");
        resolve(DeleteRenderbuffers, "glDeleteRenderbuffers");
        resolve(BindRenderbuffer, "glBindRenderbuffer");
        resolve(RenderbufferStorage, "glRenderbufferStorage");
        resolve(FramebufferRenderbuffer, "glFramebufferRenderbuffer");
        resolve(CheckFramebufferStatus, "glCheckFramebufferStatus");
        resolve(GetString, "glGetString");
        resolve(GetIntegerv, "glGetIntegerv");
        auto optional = [](auto &fn, const char *name) {
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(SDL_GL_GetProcAddress(name));
        };
        optional(FramebufferTextureLayer, "glFramebufferTextureLayer");
        optional(DrawBuffers, "glDrawBuffers");
        optional(ReadBuffer, "glReadBuffer");
        optional(PolygonOffset, "glPolygonOffset");
        if (ok) readVersion();
        return ok;
    }
};

// GL_CLAMP_TO_EDGE, or OpenGL 1.1's GL_CLAMP without it
inline GLint clampToEdge(const Api &gl) {
    return static_cast<GLint>(gl.edgeClamp ? GL_CLAMP_TO_EDGE : GL_CLAMP);
}

inline bool isPowerOfTwo(int v) { return v > 0 && (v & (v - 1)) == 0; }

// An RGBA8 image scaled to w x h: the average of the source pixels under each
// target pixel (the nearest one when enlarging).
inline std::vector<unsigned char> resampleRgba(const unsigned char *src, int sw, int sh, int dw, int dh) {
    std::vector<unsigned char> out(size_t(dw) * size_t(dh) * 4);
    for (int y = 0; y < dh; ++y) {
        const int y0 = y * sh / dh, y1 = std::max(y0 + 1, (y + 1) * sh / dh);
        for (int x = 0; x < dw; ++x) {
            const int x0 = x * sw / dw, x1 = std::max(x0 + 1, (x + 1) * sw / dw);
            unsigned sum[4] = {0, 0, 0, 0};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx)
                    for (int c = 0; c < 4; ++c) sum[c] += src[(size_t(sy) * size_t(sw) + size_t(sx)) * 4 + size_t(c)];
            const unsigned n = unsigned((y1 - y0) * (x1 - x0));
            for (int c = 0; c < 4; ++c)
                out[(size_t(y) * size_t(dw) + size_t(x)) * 4 + size_t(c)] = static_cast<unsigned char>(sum[c] / n);
        }
    }
    return out;
}

// Uploads an RGBA8 image to the texture bound to GL_TEXTURE_2D, with its
// mipmaps when `mipmaps`. Core and ES contexts take it as it is
// (`internalFormat`, glGenerateMipmap). Legacy contexts get GL_RGBA8 (no
// sRGB textures there), scaled down to GL_MAX_TEXTURE_SIZE and, without
// non-power-of-two support, to a power of two; mipmaps are made here. The
// texture coordinates stay 0..1 either way.
inline void uploadTexture2D(Api &gl, int w, int h, const unsigned char *rgba, bool mipmaps,
                            GLint internalFormat = static_cast<GLint>(GL_RGBA8)) {
    if (w <= 0 || h <= 0 || !rgba) return;
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (!gl.legacy) {
        gl.TexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        if (mipmaps && gl.GenerateMipmap) gl.GenerateMipmap(GL_TEXTURE_2D);
        return;
    }
    auto fit = [&](int v) {
        int t = v;
        if (!gl.npot || mipmaps) { // mipmaps on OpenGL 1.x need powers of two too
            t = 1;
            while (t * 2 <= v) t *= 2;
            if (t < v && t * 2 <= gl.maxTextureSize && (v - t) * 2 > t) t *= 2; // the nearer one
        }
        return std::max(1, std::min(t, int(gl.maxTextureSize)));
    };
    int tw = fit(w), th = fit(h);
    std::vector<unsigned char> level;
    const unsigned char *pixels = rgba;
    if (tw != w || th != h) {
        level = resampleRgba(rgba, w, h, tw, th);
        pixels = level.data();
    }
    gl.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA8), tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (!mipmaps) return;
    std::vector<unsigned char> next;
    for (int lod = 1; tw > 1 || th > 1; ++lod) {
        const int nw = std::max(1, tw / 2), nh = std::max(1, th / 2);
        next = resampleRgba(pixels, tw, th, nw, nh);
        gl.TexImage2D(GL_TEXTURE_2D, lod, static_cast<GLint>(GL_RGBA8), nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      next.data());
        level.swap(next);
        pixels = level.data();
        tw = nw;
        th = nh;
    }
}

} // namespace ekron::gl
