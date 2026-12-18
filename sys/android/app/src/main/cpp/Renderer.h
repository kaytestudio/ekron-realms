#pragma once
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <chrono>
#include "SandboxWorld.h"
#include "ToolInteraction.h"
#include "FpvDrone.h"
#include "ObjectDynamics.h"
#include "WorldRecovery.h"
#include "Interaction.h"
#include "RaycastPlacement.h"
#include "PlayerPhysics.h"
#include <future>
#include <optional>
#include "TextureLoader.h"
#include "GltfRenderer.h"
#include "AndroidMapMode.h"
#include <string>
#include "PlayerView.h"
#include "BlastEffects.h"
#include "realms/GraphicsQuality.h"
#include "realms/SunShadows.h"
struct android_app;
class Renderer {
public:
    explicit Renderer(android_app *app);
    ~Renderer();
    void handleInput();
    void render();
    void resetInput();
private:
    android_app *app_;
    EGLDisplay display_=EGL_NO_DISPLAY;
    EGLSurface surface_=EGL_NO_SURFACE;
    EGLContext context_=EGL_NO_CONTEXT;
    GLuint program_=0,skyProgram_=0,polyBlendProgram_=0,hudProgram_=0,buffer_=0,vao_=0;
    // r_quality's post pass (realms/GraphicsQuality.h): the 3D view into a
    // half-float target in linear light, then tone-mapped onto the screen
    GLuint postProgram_=0,hdrFbo_=0,hdrColor_=0,hdrDepth_=0;
    int hdrWidth_=0,hdrHeight_=0;
    bool hdrBroken_=false; // no half-float render target (ES 3.0 without EXT_color_buffer_half_float)
    bool hdrSupported() const{return postProgram_!=0&&!hdrBroken_;}
    // Binds the target (the size of the surface) when post.hdr and it works, else the screen.
    bool beginHdr(const realms::PostProcess &post);
    void releaseHdr();
    // Clears the screen with r, g, b, then draws the target onto it within
    // the view (GL's bottom-left origin); leaves the screen bound and the
    // viewport on the view.
    void resolveHdr(const realms::PostProcess &post,float gamma,int x,int y,int width,int height,float r,float g,float b);
    // Sun shadows in the city (realms/SunShadows.h, r_shadows): the cascades
    // drawn from the sun into a depth texture array on unit 6 before the view.
    GLuint shadowProgram_=0,shadowFbo_=0,shadowTexture_=0;
    int shadowSize_=0,shadowLayers_=0;
    bool shadowBroken_=false;
    bool ensureShadowTarget(int size,int layers);
    void releaseShadows();
    // The shadow uniforms of program_ for frame (count 0: none).
    void applyShadowUniforms(const realms::ShadowFrame &frame,bool soft);
    size_t dynamicCapacity_=0;
    // Streams vertices into buffer_ (grown by doubling, never shrunk) and draws them.
    void uploadDynamic(const std::vector<sandbox::MeshVertex>&vertices);
    TextureLoader textures_;
    sandbox::PlayerView playerView_;
    sandbox::BlastEffects blasts_;
    bool crashSpectating_=false;
    float crashSpectateTime_=0;
    physics::Vec3 crashSpectateFrom_{},crashSpectateTarget_{};
    bool carChase_=false;
    float rotorPhase_=0;
    city::GltfRenderer city_;
    city::GltfRenderer car_;
    city::GltfRenderer remote_;
    city::GltfRenderer droneModel_;
    sandbox::FpvDrone drone_;
    bool texturesReady_=false;
    int width_=1,height_=1,leftId_=-1,rightId_=-1;
    float originX_=0,originY_=0,rightX_=0,rightY_=0,moveX_=0,moveY_=0;
    int seatedCar_=-1;
    float seatTime_=0;
    physics::Vec3 seatFrom_{};
    bool carWasAnchored_=false;
    std::optional<sandbox::Object> placementPreview_;
    bool building_=false;
    sandbox::HandTool spawnReturnTool_=sandbox::HandTool::HAND_EMPTY;
    bool flying_=false;
    sandbox::World world_;
    sandbox::ToolInteraction tools_;
    sandbox::ObjectDynamics dynamics_;
    float motionSaveTime_=0;
    sandbox::Object carParking_{8,0,0,0};
    bool carParkingValid_=false;
    void respawnPlayer();
    physics::PlayerController player_;
    bool crouched_=false,prone_=false;
    std::future<bool> saveJob_;
    bool saveDirty_=false;
    std::future<std::optional<std::array<float,2>>> roadJob_;
    physics::CollisionMesh builtCollision_;
    void rebuildBuiltCollision();
    struct PreparedAssets {city::Scene city,car,remote,drone;TextureLoader::Prepared textures;std::string log;float parkingX=0,parkingZ=0,parkingY=0;bool valid=false,carValid=false,remoteValid=false,droneValid=false;};
    std::future<PreparedAssets> assetsJob_;
    void advanceLoading();
    bool assetsInstalled_=false;
    std::string savePath_;
    std::chrono::steady_clock::time_point last_;
    // Realms map mode ("map <name>"): replaces the sandbox until killserver.
    AndroidMapMode mapMode_;
    float mapYaw_=0,mapPitch_=0,mapJump_=0,mapNoticeTime_=0; // mapNoticeTime_: notices 8-10 (quick save / load) fade
    void quickSave(realms::Engine &engine);
    void quickLoad(realms::Engine &engine);
    bool mapCrouch_=false,mapAttack_=false;
    std::string pendingMap_;
    bool mapChangePending_=false;
    bool pollMapChange();
    void handleMapChange();
    void renderMap(float dt);
};
