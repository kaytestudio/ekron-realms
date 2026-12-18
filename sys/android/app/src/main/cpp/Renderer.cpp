#include "Renderer.h"
#include "ObjectMesh.h"
#include "CityGraffiti.h"
#include "GravityBeam.h"
#include "OnlinePresence.h"
#include <game-activity/native_app_glue/android_native_app_glue.h>
#include <jni.h>
#include <android/log.h>
#include <mutex>
#include <vector>
#include <optional>
#include <cstddef>
#include "MeshGeometry.h"
#include "LevelPlacement.h"
#include "DebugPlayer.h"
#include <atomic>
#include <algorithm>
#include <cctype>
#include <string>
#include <fstream>
#include <android/asset_manager.h>
#include "RealmsAndroid.h"
#include "AndroidSound.h"
#include "SoundSnapshot.h"
#include "realms/GameSave.h"
#include "realms/SandboxBoot.h"
#include "realms/GraphicsQuality.h"
#include "realms/SunShadows.h"
#include "realms/ViewGamma.h"

namespace {
std::mutex commandMutex;
std::vector<int> commands;
float lookDx=0,lookDy=0;
// Retain transient controls and camera when Android recreates only the EGL surface.
// Accessed exclusively by the native game thread, never the Java UI thread.
std::optional<sandbox::World> retainedWorld;
std::optional<sandbox::FpvDrone> retainedDrone;
sandbox::HandTool retainedTool=sandbox::HandTool::HAND_EMPTY;
bool retainedFlying=false;
std::atomic<int> loadStage{0},debugNotice{0},loadPercent{0};
std::atomic<float> verticalInput{0};
std::atomic<float> stickRight{0},stickForward{0};
std::atomic<float> driveSteer{0},driveThrottle{0};
std::atomic<bool> gameplayReady{false};
// Sounds start with the first playable frame (not under the intro video).
bool soundHeard=false;
std::atomic<int> currentTool{0},currentSelection{0},currentSurface{-1},interactionAction{0},freezeState{0};
std::atomic<int> droneMode{0};
std::atomic<int> thirdPerson{0};
std::atomic<float> droneThrottle{0},droneYawInput{0},dronePitchInput{0},droneRollInput{0};
std::atomic<bool> holdingObject{false};
std::mutex snapshotMutex;
// Position, flight, stance and camera angles are captured on the render thread.
// Status slots 14, 15 and 16 expose stance, yaw and pitch respectively.
std::array<float,7> snapshot{0,1.7f,0,0,0,0,0};
sandbox::RemotePlayers remotePlayers;
// Realms map mode. Requests come from the Java UI thread; everything else
// lives on the native game thread.
constexpr const char *kCityAsset="models/abandoned_city_street_for_games.glb";
std::mutex mapRequestMutex;
std::vector<std::string> mapRequests;
std::atomic<int> mapState{0}; // status slot 17: 0 sandbox, 1 map, 2 map with its textured model loading
// Status slots 18-21: the Quake 2 game runs the map (1), its player's health, armor and ammo.
std::atomic<int> mapGame{0},mapHealth{0},mapArmor{0},mapAmmo{0};
std::atomic<int> mapScreens{0}; // AndroidMapMode::hudScreens: layout, inventory
std::atomic<bool> crosshairHidden{false}; // status slot 22 bit 2: crosshair 0, or the game's pic drawn
std::mutex mapPathMutex;
std::string mapPathShown;
void showMapPath(const std::string &path){std::lock_guard<std::mutex> lock(mapPathMutex);mapPathShown=path;}
// Walker state kept across EGL surface recreation (like retainedWorld).
struct RetainedMap {std::string path;realms::MapWalker walker;float yaw=0,pitch=0;bool crouch=false;};
std::optional<RetainedMap> retainedMap;
// The map's running Quake 2 game, kept across EGL surface recreation too
// (never destroyed at exit: the engine it talks to may already be gone).
std::unique_ptr<mapview::Quake2View> &retainedGame=*new std::unique_ptr<mapview::Quake2View>();
struct LoadGuard {bool complete=false;~LoadGuard(){if(!complete)loadStage=-1;}};
city::SpawnConfig readSpawnConfig(android_app *app){
 city::SpawnConfig config;std::string text,error;
 std::ifstream file(std::string(app->activity->internalDataPath)+"/spawn.json",std::ios::binary|std::ios::ate);
 if(file&&file.tellg()>0&&file.tellg()<=65536){file.seekg(0);text.assign(std::istreambuf_iterator<char>(file),{});}
 else if(auto *asset=AAssetManager_open(app->activity->assetManager,"config/spawn.json",AASSET_MODE_BUFFER)){
  auto size=AAsset_getLength(asset);if(size>0&&size<=65536){text.resize(size);if(AAsset_read(asset,text.data(),size)!=size)text.clear();}AAsset_close(asset);
 }
 if(!text.empty()&&!city::parseSpawnConfig(text,config,error))__android_log_print(ANDROID_LOG_WARN,"Ekron","Invalid spawn config; automatic spawn: %s",error.c_str());
 return config;
}
const char *vertex=R"(#version 300 es
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec3 normal;
layout(location=3) in vec2 uv;
layout(location=4) in float material;
layout(location=5) in vec2 lightUV;
uniform mat4 objectTransform;
uniform vec3 eye;
uniform vec2 angles;
uniform float cameraRoll;
uniform float aspect;
uniform float focal; // realms/ViewFov.h
// Map mode (mapview::kMapEffectShift): material packs the layer (bits
// 0..11), Quake 2 surface effects (12..15) and an animation slot + 1
// (16..21) whose current layer is mapAnimation[slot]. mapPass 0 draws the
// opaque faces, 1 the translucent ones; the others leave the view.
uniform int mapPass;
uniform int mapAnimation[32];
out vec3 tint;
out vec3 worldNormal;
out vec2 texUV;
flat out int vertexLayer;
flat out int vertexEffects;
out vec3 toEye;
out vec2 lmUV;
uniform float rotorAngle; // GltfRenderer: the FPV drone's propellers
uniform vec3 rotorPivot;
uniform bool modelPass;
void main(){
 vec3 localPosition=position,localNormal=normal;
 if(modelPass&&abs(rotorAngle)>.0001){float c=cos(rotorAngle),s=sin(rotorAngle);mat3 rotation=mat3(c,0.,-s,0.,1.,0.,s,0.,c);localPosition=rotorPivot+rotation*(position-rotorPivot);localNormal=rotation*normal;}
 vec3 p=(objectTransform*vec4(localPosition,1.0)).xyz-eye;
 float cy=cos(angles.x),sy=sin(angles.x),cp=cos(angles.y),sp=sin(angles.y);
 vec3 q=vec3(cy*p.x-sy*p.z,p.y,sy*p.x+cy*p.z);
 q=vec3(q.x,cp*q.y+sp*q.z,-sp*q.y+cp*q.z);
 q.xy=mat2(cos(cameraRoll),sin(cameraRoll),-sin(cameraRoll),cos(cameraRoll))*q.xy;
 float f=focal;
 gl_Position=vec4(q.x*f/aspect,q.y*f,-1.001334*q.z-.200134,-q.z);
 tint=color;worldNormal=mat3(objectTransform)*localNormal;texUV=uv;toEye=p;lmUV=lightUV;
 int bits=int(material+.5),slot=bits>>16; // "packed" is reserved in GLSL ES 3.00
 vertexLayer=slot>0&&slot<=32?mapAnimation[slot-1]:(bits&4095);
 vertexEffects=(bits>>12)&15;
 if(((vertexEffects&12)!=0)!=(mapPass==1))gl_Position=vec4(0.0,0.0,2.0,1.0);
})";
const char *fragment=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
precision highp sampler2D;
precision highp int;
in vec3 tint;
in vec3 worldNormal;
in vec2 texUV;
flat in int vertexLayer;
flat in int vertexEffects;
in vec3 toEye;
in vec2 lmUV;
uniform sampler2DArray albedo;
// Quake 2 surface motion (mapview::mapSurfaceMotion): warp phase, flowing
// scroll, flowing warp scroll.
uniform vec4 mapSurface;
// The map's own textures on unit 3 (map mode): vertexLayer = 8 + 8 * layer
// + material class (mapview::mapTextureLayer).
uniform bool mapTextured;
uniform sampler2DArray mapTextures;
// Quake 2 BSP lightmaps (map mode, realms::Quake2Module): the atlas on unit 2
// replaces the sun and sky light, like ref_gl (base * (2 * lightmap)^2.2).
uniform bool mapLightmap;
uniform sampler2D lightmap;
// Quake 2 dynamic lights (muzzle flashes, rockets, explosions), map mode only.
uniform int dlightCount;
uniform vec4 dlights[32];
uniform vec4 dlightColors[32];
uniform bool texturesReady;
uniform bool modelPass;
uniform bool previewPass;
uniform bool modelTextured;
uniform sampler2D modelAlbedo;
uniform vec4 baseColorFactor;
uniform int alphaMode;
uniform float alphaCutoff;
uniform vec3 eye;
uniform float modelRoughness;
uniform float viewGamma; // realms/ViewGamma.h
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform vec3 ambientColor;
uniform vec4 blastLight; // BlastEffects: xyz, strength
// Sun shadows (realms/SunShadows.h): shadowCount cascades, layer i of
// shadowMap (unit 6) drawn with shadowMatrix[i]; 0 in maps and the feed.
uniform int shadowCount;
uniform mat4 shadowMatrix[4];
uniform vec4 shadowSplits; // view depth where each cascade ends
uniform vec4 shadowTexel;  // metres per texel of each cascade
uniform vec3 viewForward;
uniform bool shadowSoft;   // 3x3 lookups
uniform highp sampler2DArrayShadow shadowMap;
out vec4 outColor;
// 1 in sunlight, 0 in shadow
float sunShadow(vec3 worldPos,vec3 n,float facing){
 if(shadowCount<=0)return 1.0;
 float depth=dot(worldPos-eye,viewForward);
 float reach=shadowSplits[shadowCount-1];
 if(depth>reach)return 1.0;
 int c=0;
 for(int i=0;i<3;i++)if(i<shadowCount-1&&depth>shadowSplits[i])c=i+1;
 vec3 p=worldPos+n*(shadowTexel[c]*1.5*(2.0-facing)); // along the normal: no acne
 vec3 uvz=(shadowMatrix[c]*vec4(p,1.0)).xyz*.5+.5;
 if(uvz.x<=0.0||uvz.x>=1.0||uvz.y<=0.0||uvz.y>=1.0||uvz.z>=1.0)return 1.0;
 float ref=uvz.z-.0004,lit=0.0;
 if(shadowSoft){
  vec2 texel=1.0/vec2(textureSize(shadowMap,0).xy);
  for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++)lit+=texture(shadowMap,vec4(uvz.xy+vec2(float(x),float(y))*texel,float(c),ref));
  lit/=9.0;
 }else lit=texture(shadowMap,vec4(uvz.xy,float(c),ref));
 return mix(lit,1.0,smoothstep(reach*.85,reach,depth)); // fade out at the far end
}
void main(){
 bool mapTexture=!modelPass&&vertexLayer>=8;
 int layer=mapTexture?(vertexLayer&7):vertexLayer;
 int effects=modelPass?0:vertexEffects;
 bool translucent=(effects&12)!=0;
 vec2 st=texUV;
 if((effects&1)!=0){st=texUV+.125*sin(texUV.yx*8.0+mapSurface.x);if((effects&2)!=0)st.x+=mapSurface.z;} // SURF_WARP
 else if((effects&2)!=0)st.x+=mapSurface.y; // SURF_FLOWING
 vec3 base=pow(tint,vec3(2.2));
 if(mapTexture&&mapTextured)base*=texture(mapTextures,vec3(st,float((vertexLayer>>3)-1))).rgb;
 else if(texturesReady)base*=texture(albedo,vec3(st,float(layer))).rgb;
 if(!modelPass && layer!=4 && !mapTexture){
  vec3 world=toEye+eye;
  base*=.94+.035*sin(world.x*.21+world.z*.17)+.025*sin(world.y*.33-world.x*.13);
 }
 // Screen-door transparency writes depth only for the retained glass samples;
 // no object-order-dependent blending or opaque blue pane.
 if(!modelPass && layer==7 && !translucent && mod(floor(gl_FragCoord.x)+floor(gl_FragCoord.y)*2.0,4.0)>0.0)discard;
 float alpha=(effects&4)!=0?.33:((effects&8)!=0?.66:1.0);
 if(modelPass){
  vec4 sampleColor=modelTextured?texture(modelAlbedo,texUV):vec4(1.0);
  base=baseColorFactor.rgb*sampleColor.rgb;alpha=baseColorFactor.a*sampleColor.a;
  if(alphaMode==1&&alpha<alphaCutoff)discard;
  if(alphaMode!=2)alpha=1.0;
 }
 if(previewPass){base=mix(base,base*vec3(.35,1.25,.55)+vec3(.01,.035,.015),.32);alpha*=.62;}
 vec3 n=normalize(worldNormal);
 if(modelPass&&!gl_FrontFacing)n=-n;
 float diffuse=max(dot(n,normalize(-lightDirection)),0.0);
 if(diffuse>0.0)diffuse*=sunShadow(toEye+eye,n,diffuse);
 // Broad, cool ambient light keeps overcast facades readable without hard shadows.
 float sky=.78+.22*max(n.y,0.0);
 vec3 lit=base*(ambientColor*sky+lightColor*diffuse);
 float blastDistance=length(blastLight.xyz-(toEye+eye));lit+=vec3(1.,.5,.12)*blastLight.w*max(0.,1.-blastDistance/8.)*3.;
 float roughness=modelPass?modelRoughness:(layer==7?.18:layer==3?.48:.94);
 float strength=modelPass?.035:(layer==7?.28:layer==3?.12:.006);
 vec3 halfVector=normalize(normalize(-lightDirection)-normalize(toEye));
 float shine=pow(max(dot(n,halfVector),0.0),mix(90.0,8.0,roughness));
 lit+=lightColor*shine*strength*diffuse;
 if(mapLightmap&&!modelPass&&lmUV.x>=0.0)lit=base*pow(2.0*texture(lightmap,lmUV).rgb,vec3(2.2));
 for(int i=0;i<dlightCount&&i<32;i++){
  vec3 toLight=dlights[i].xyz-(toEye+eye);
  float f=clamp(1.0-length(toLight)/max(dlights[i].w,1e-4),0.0,1.0);
  float facing=dot(toLight,toLight)>1e-8?.35+.65*max(dot(n,normalize(toLight)),0.0):1.0;
  lit+=base*dlightColors[i].rgb*(1.6*f*f*facing);
 }
 if((effects&13)!=0)lit=base; // warp and translucent faces: fullbright like ref_gl
 float d=max(length(toEye)-22.0,0.0);
 float fog=1.0-exp(-d*d*.00022);
 vec3 fogColor=pow(vec3(.56,.61,.63),vec3(2.2));
 outColor=vec4(pow(max(mix(lit,fogColor,fog),vec3(0.0)),vec3(viewGamma/2.2)),alpha);
})";
// The shadow pass: depth only from the sun. Alpha-masked model materials cut
// their shape out; GltfRenderer draws blended ones without depth writes.
const char *shadowVertex=R"(#version 300 es
layout(location=0) in vec3 position;
layout(location=3) in vec2 uv;
uniform mat4 shadowPass; // realms::ShadowCascade::matrix
uniform mat4 objectTransform;
out vec2 texUV;
void main(){gl_Position=shadowPass*(objectTransform*vec4(position,1.0));texUV=uv;})";
const char *shadowFragment=R"(#version 300 es
precision highp float;
in vec2 texUV;
uniform bool modelPass;
uniform bool modelTextured;
uniform sampler2D modelAlbedo;
uniform vec4 baseColorFactor;
uniform int alphaMode;
uniform float alphaCutoff;
void main(){
 if(modelPass&&alphaMode==1&&baseColorFactor.a*(modelTextured?texture(modelAlbedo,texUV).a:1.0)<alphaCutoff)discard;
})";
const char *skyVertex=R"(#version 300 es
out vec2 screen;
void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));screen=p*2.0-1.0;gl_Position=vec4(screen,0.0,1.0);})";
const char *skyFragment=R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
in vec2 screen;
uniform float aspect;
uniform float focal; // realms/ViewFov.h
uniform vec2 angles;
uniform float cameraRoll;
// Quake 2 skybox (map mode, realms::MapSky): layers rt lf bk ft up dn on unit
// 4; skyMatrix turns a render-space direction into the box's axes.
uniform bool skyBox;
uniform mat3 skyMatrix;
uniform sampler2DArray skyTextures;
uniform float viewGamma; // realms/ViewGamma.h
// BlastEffects: an additive orange flash over the whole screen
uniform float flash;
uniform int flashOnly;
out vec4 outColor;
vec4 sky(){
 vec3 ray=normalize(vec3(screen.x*aspect/focal,screen.y/focal,-1.0));
 ray.xy=mat2(cos(cameraRoll),-sin(cameraRoll),sin(cameraRoll),cos(cameraRoll))*ray.xy;
 if(skyBox){
  // undo pitch, then yaw; then R_DrawSkyBox inverted (MapSky::faceCoords)
  float cp=cos(angles.y),sp=sin(angles.y),cy=cos(angles.x),sy=sin(angles.x);
  vec3 r=vec3(ray.x,cp*ray.y-sp*ray.z,sp*ray.y+cp*ray.z);
  r=vec3(cy*r.x+sy*r.z,r.y,-sy*r.x+cy*r.z);
  vec3 d=skyMatrix*r,a=abs(d);
  float layer;vec2 st;
  if(a.x>=a.y&&a.x>=a.z){layer=d.x>0.0?0.0:1.0;st=vec2(d.x>0.0?-d.y:d.y,d.z)/a.x;}
  else if(a.y>=a.z){layer=d.y>0.0?2.0:3.0;st=vec2(d.y>0.0?d.x:-d.x,d.z)/a.y;}
  else{layer=d.z>0.0?4.0:5.0;st=vec2(-d.y,d.z>0.0?-d.x:d.x)/a.z;}
  return vec4(texture(skyTextures,vec3((st.x+1.0)*.5,(1.0-st.y)*.5,layer)).rgb,1.0);
 }
 float altitude=cos(angles.y)*ray.y-sin(angles.y)*ray.z;
 float blend=smoothstep(0.0,.85,max(altitude,0.0));
 return vec4(mix(vec3(.56,.61,.63),vec3(.32,.41,.51),blend),1.0);
}
void main(){
 if(flashOnly==1){outColor=vec4(vec3(1.0,.72,.34)*flash*flash,0.0);return;}
 vec4 c=sky();
 outColor=vec4(pow(c.rgb,vec3(viewGamma)),c.a);
})";
// Map mode: the Quake 2 game's full-screen blend (player_state_t::blend:
// damage, pickups, powerups, under water) over the 3D view, as ref_gl's
// R_PolyBlend; drawn with skyVertex's full-screen triangle.
const char *polyBlendFragment=R"(#version 300 es
precision mediump float;
uniform vec4 blendColor;
out vec4 outColor;
void main(){outColor=blendColor;})";
// Map mode: Quake 2's 2D HUD (AndroidMapMode::hudTexture) over everything,
// each texel hudScale screen pixels from the top-left corner, as the
// desktop draws it; with skyVertex's full-screen triangle.
const char *hudFragment=R"(#version 300 es
precision highp float;
uniform sampler2D hudImage;
uniform float screenHeight;
uniform float hudScale;
out vec4 outColor;
void main(){
 ivec2 size=textureSize(hudImage,0);
 ivec2 p=ivec2(floor(vec2(gl_FragCoord.x,screenHeight-gl_FragCoord.y)/hudScale));
 if(p.x>=size.x||p.y>=size.y)discard;
 outColor=texelFetch(hudImage,p,0);
})";
// r_quality's post pass (realms/GraphicsQuality.h): the half-float view in
// linear light to the screen, as the desktop's kPostFrag; with skyVertex's
// full-screen triangle, the pixel read at gl_FragCoord.
const char *postFragment=R"(#version 300 es
precision highp float;
uniform sampler2D sceneImage;
uniform vec4 viewRect;  // the viewport in pixels: x, y, width, height
uniform float exposure; // r_exposure times kFilmicExposureBias
uniform float grade;    // r_grade, 0 .. 1
uniform float vignette; // r_vignette, 0 .. 1
uniform float viewGamma; // realms/ViewGamma.h
out vec4 outColor;
vec3 filmic(vec3 x){
 const float A=0.15,B=0.50,C=0.10,D=0.20,E=0.02,F=0.30;
 return (x*(A*x+C*B)+D*E)/(x*(A*x+B)+D*F)-E/F;
}
void main(){
 vec3 hdr=max(texelFetch(sceneImage,ivec2(gl_FragCoord.xy),0).rgb,vec3(0.0));
 vec3 c=clamp(filmic(hdr*exposure)/filmic(vec3(11.2)),0.0,1.0);
 vec3 g=c*vec3(1.035,1.0,0.95);
 float luma=dot(g,vec3(0.2126,0.7152,0.0722));
 g=vec3(luma)+(g-vec3(luma))*1.12;
 float t=smoothstep(0.0,0.6,luma);
 c=mix(c,clamp(g*mix(vec3(0.94,1.0,1.07),vec3(1.05,1.0,0.93),t),0.0,1.0),grade);
 vec2 uv=(gl_FragCoord.xy-viewRect.xy)/max(viewRect.zw,vec2(1.0));
 c*=1.0-0.35*vignette*smoothstep(0.4,1.0,length(uv-vec2(0.5))*1.41421356);
 outColor=vec4(pow(c,vec3(viewGamma/2.2)),1.0);
})";
GLuint compile(GLenum type,const char*text){GLuint s=glCreateShader(type);glShaderSource(s,1,&text,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char log[1024];glGetShaderInfoLog(s,sizeof(log),nullptr,log);__android_log_print(ANDROID_LOG_ERROR,"Ekron","Shader: %s",log);glDeleteShader(s);return 0;}return s;}
GLuint link(const char *vsText,const char *fsText){
 const auto vs=compile(GL_VERTEX_SHADER,vsText),fs=compile(GL_FRAGMENT_SHADER,fsText);
 if(!vs||!fs){if(vs)glDeleteShader(vs);if(fs)glDeleteShader(fs);return 0;}
 GLuint p=glCreateProgram();glAttachShader(p,vs);glAttachShader(p,fs);glLinkProgram(p);glDeleteShader(vs);glDeleteShader(fs);
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){char log[1024];glGetProgramInfoLog(p,sizeof(log),nullptr,log);__android_log_print(ANDROID_LOG_ERROR,"Ekron","Program: %s",log);glDeleteProgram(p);return 0;}return p;
}
using Vertex=sandbox::MeshVertex;
void cube(std::vector<Vertex>&v,const sandbox::Box&b){sandbox::appendCube(v,b);}

}

extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeReady(JNIEnv*,jobject,jboolean ready){gameplayReady=ready;if(!ready){stickRight=0;stickForward=0;verticalInput=0;driveSteer=0;driveThrottle=0;}}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeDroneInput(JNIEnv*,jobject,jfloat throttle,jfloat yaw,jfloat pitch,jfloat roll){
 auto clean=[](float v){return gameplayReady&&std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;};
 droneThrottle=clean(throttle);droneYawInput=clean(yaw);dronePitchInput=clean(pitch);droneRollInput=clean(roll);
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeLook(JNIEnv*,jobject,jfloat dx,jfloat dy){
 if(!gameplayReady||!std::isfinite(dx)||!std::isfinite(dy))return;
 std::lock_guard<std::mutex> lock(commandMutex);lookDx=std::clamp(lookDx+dx,-400.f,400.f);lookDy=std::clamp(lookDy+dy,-400.f,400.f);
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeMove(JNIEnv*,jobject,jfloat right,jfloat forward){
 stickRight=gameplayReady&&std::isfinite(right)?std::clamp(right,-1.f,1.f):0;
 stickForward=gameplayReady&&std::isfinite(forward)?std::clamp(forward,-1.f,1.f):0;
}

// Left stick owns the throttle, right stick owns the steering; separate axes
// so the two sticks never overwrite each other.
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeDriveSteer(JNIEnv*,jobject,jfloat steer){
 driveSteer=gameplayReady&&std::isfinite(steer)?std::clamp(steer,-1.f,1.f):0;
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeDriveThrottle(JNIEnv*,jobject,jfloat throttle){
 driveThrottle=gameplayReady&&std::isfinite(throttle)?std::clamp(throttle,-1.f,1.f):0;
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeCommand(JNIEnv*,jobject,jint command){
 std::lock_guard<std::mutex> lock(commandMutex);if(commands.size()<64)commands.push_back(command);
}

extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeLoadMap(JNIEnv *env,jobject,jstring path){
 if(!path)return;
 const char *chars=env->GetStringUTFChars(path,nullptr);if(!chars)return;
 std::string name(chars);env->ReleaseStringUTFChars(path,chars);
 if(!mapview::safeMapName(name)){__android_log_print(ANDROID_LOG_WARN,"Realms","map: rejected name");return;}
 std::lock_guard<std::mutex> lock(mapRequestMutex);if(mapRequests.size()<4)mapRequests.push_back(name);
}
// Map import rules (mapview, shared with iOS); stateless, any thread.
extern "C" JNIEXPORT jstring JNICALL Java_com_example_realms_MainActivity_nativeMapImportName(JNIEnv *env,jobject,jstring picked){
 std::string name;
 if(picked){const char *chars=env->GetStringUTFChars(picked,nullptr);if(chars){name=mapview::importFileName(chars);env->ReleaseStringUTFChars(picked,chars);}}
 return env->NewStringUTF(name.c_str());
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_example_realms_MainActivity_nativeMapImportHeader(JNIEnv *env,jobject,jstring fileName,jbyteArray head){
 if(!fileName||!head)return JNI_FALSE;
 const char *chars=env->GetStringUTFChars(fileName,nullptr);if(!chars)return JNI_FALSE;
 const std::string name(chars);env->ReleaseStringUTFChars(fileName,chars);
 const jsize size=std::min<jsize>(env->GetArrayLength(head),64);
 std::array<jbyte,64> bytes{};env->GetByteArrayRegion(head,0,size,bytes.data());
 return mapview::importHeaderOk(name,reinterpret_cast<const unsigned char*>(bytes.data()),size_t(size))?JNI_TRUE:JNI_FALSE;
}
extern "C" JNIEXPORT jlong JNICALL Java_com_example_realms_MainActivity_nativeMapImportLimit(JNIEnv*,jobject){return jlong(mapview::kMaxImportBytes);}
extern "C" JNIEXPORT jstring JNICALL Java_com_example_realms_MainActivity_nativeMapPath(JNIEnv *env,jobject){
 std::string path;{std::lock_guard<std::mutex> lock(mapPathMutex);path=mapPathShown;}
 return env->NewStringUTF(path.c_str());
}
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_example_realms_MainActivity_nativeStatus(JNIEnv *env,jobject){
 std::array<float,24> values{};values[23]=float(thirdPerson.load());values[17]=float(mapState.load());values[22]=float(mapScreens.load()|(crosshairHidden.load()?4:0));
 values[18]=float(mapGame.load());values[19]=float(mapHealth.load());values[20]=float(mapArmor.load());values[21]=float(mapAmmo.load());{std::lock_guard<std::mutex> lock(snapshotMutex);std::copy_n(snapshot.begin(),4,values.begin());values[14]=snapshot[4];values[15]=snapshot[5];values[16]=snapshot[6];}
 values[13]=float(droneMode.load());
 values[12]=float(freezeState.load());
 values[11]=float(interactionAction.load());
 values[9]=float(currentSelection.load());values[10]=float(currentSurface.load());
 values[8]=float(loadPercent.load());
 values[6]=holdingObject?1.f:0.f;values[7]=float(currentTool.load());
 values[4]=float(loadStage.load());values[5]=float(debugNotice.load());
 auto result=env->NewFloatArray(values.size());if(result)env->SetFloatArrayRegion(result,0,values.size(),values.data());return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeRemotePlayers(JNIEnv *env,jobject,jfloatArray array){
 if(!array){remotePlayers.replace(nullptr,0);return;}
 const auto length=env->GetArrayLength(array);
 if(length<0||length>static_cast<jsize>(sandbox::RemotePlayers::maxPlayers*4)||length%4)return;
 std::vector<float> values(static_cast<size_t>(length));
 if(length)env->GetFloatArrayRegion(array,0,length,values.data());
 if(!env->ExceptionCheck())remotePlayers.replace(values.data(),values.size());
}
extern "C" JNIEXPORT void JNICALL Java_com_example_realms_MainActivity_nativeVertical(JNIEnv*,jobject,jfloat value){
 verticalInput=std::isfinite(value)?std::clamp(value,-1.f,1.f):0.f;
}

Renderer::Renderer(android_app *app):app_(app),last_(std::chrono::steady_clock::now()){
 // Realms Engine (Quake 2 stack): cvars, command buffer and config are shared with Desktop/iOS.
 auto &engine=realms_android::ensureEngine(app);
 android_sound::start(app);
 engine.addCommand("noclip",[this](const realms::CommandArgs&){if(mapMode_.active()){mapMode_.toggleNoclip();verticalInput=0;return;}if(drone_.piloting()||seatedCar_>=0)return;flying_=!flying_;player_.reset(world_.x,world_.y,world_.z);});
 engine.addCommand("respawn",[this](const realms::CommandArgs&){if(!mapMode_.active()){respawnPlayer();return;}if(mapMode_.respawn(realms_android::ensureEngine(app_))){mapYaw_=mapMode_.spawnRenderYaw();mapPitch_=0;}});
 // A map still loaded in the engine (surface recreated) reopens once the sandbox is up.
 {std::string ignored;while(realms_android::takeMapChange(ignored)){}}
 if(engine.mapLoaded()){pendingMap_=engine.mapPath();mapChangePending_=true;}else{retainedMap.reset();mapState=0;showMapPath("");}
 loadStage=0;debugNotice=0;currentTool=0;holdingObject=false;LoadGuard loadGuard;flying_=retainedWorld?retainedFlying:false;
 savePath_=std::string(app->activity->internalDataPath)+"/sandbox-v1.txt";
 if(retainedWorld)world_=*retainedWorld;else world_.load(savePath_);
 currentSelection=world_.selected;currentSurface=world_.surface;
 if(retainedDrone){drone_=*retainedDrone;if(drone_.piloting()){drone_.mode=sandbox::FpvDrone::Hover;drone_.velocity={};}}
 tools_.tool=retainedWorld?retainedTool:sandbox::HandTool::HAND_EMPTY;
 building_=tools_.tool==sandbox::HandTool::SPAWN_GUN;currentTool=int(tools_.tool);
 display_=eglGetDisplay(EGL_DEFAULT_DISPLAY);
 if(display_==EGL_NO_DISPLAY||!eglInitialize(display_,nullptr,nullptr))return;
 const EGLint attributes[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_DEPTH_SIZE,24,EGL_NONE};
 EGLConfig config;EGLint count=0;if(!eglChooseConfig(display_,attributes,&config,1,&count)||count<1)return;
 EGLint format;eglGetConfigAttrib(display_,config,EGL_NATIVE_VISUAL_ID,&format);ANativeWindow_setBuffersGeometry(app_->window,0,0,format);
 surface_=eglCreateWindowSurface(display_,config,app->window,nullptr);
 const EGLint contextAttributes[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};context_=eglCreateContext(display_,config,EGL_NO_CONTEXT,contextAttributes);
 if(surface_==EGL_NO_SURFACE||context_==EGL_NO_CONTEXT||!eglMakeCurrent(display_,surface_,surface_,context_))return;
 program_=link(vertex,fragment);skyProgram_=link(skyVertex,skyFragment);polyBlendProgram_=link(skyVertex,polyBlendFragment);hudProgram_=link(skyVertex,hudFragment);postProgram_=link(skyVertex,postFragment);shadowProgram_=link(shadowVertex,shadowFragment);shadowBroken_=!shadowProgram_;if(!program_)return;
 if(skyProgram_){glUseProgram(skyProgram_);glUniform1i(glGetUniformLocation(skyProgram_,"skyTextures"),4);glUniform1i(glGetUniformLocation(skyProgram_,"skyBox"),0);}
 // Each sampler keeps its own unit: albedo array 0, model 1, lightmap 2, map textures 3.
 glUseProgram(program_);glUniform1i(glGetUniformLocation(program_,"lightmap"),2);glUniform1i(glGetUniformLocation(program_,"mapLightmap"),0);glUniform1i(glGetUniformLocation(program_,"mapTextures"),3);glUniform1i(glGetUniformLocation(program_,"mapTextured"),0);glUniform1i(glGetUniformLocation(program_,"dlightCount"),0);
 glUniform1i(glGetUniformLocation(program_,"shadowMap"),6);glUniform1i(glGetUniformLocation(program_,"shadowCount"),0);
 if(shadowProgram_){glUseProgram(shadowProgram_);glUniform1i(glGetUniformLocation(shadowProgram_,"modelAlbedo"),1);glUseProgram(program_);}
 loadStage=1;loadPercent=2;
 auto manager=app_->activity->assetManager;auto navigation=std::make_shared<sandbox::World>(world_);
 assetsJob_=std::async(std::launch::async,[manager,navigation](){
  PreparedAssets result;result.textures=TextureLoader::prepare(manager);loadPercent=12;loadStage=2;
  result.valid=city::GltfRenderer::prepare(manager,kCityAsset,result.city,result.log);loadPercent=58;
  if(!result.valid)return result;
  loadStage=3;
  navigation->walls=result.city.colliders;navigation->wallSegments=result.city.wallSegments;
  city::SpawnPoint anchor;
  if(city::findRoadSpawn(*navigation,result.city.minimum,result.city.maximum,-3.4f,32.7f,anchor)){
   navigation->x=anchor.x;navigation->z=anchor.z;
   if(city::findCarParking(*navigation,result.city.minimum,result.city.maximum,anchor.x+3,anchor.z-9,result.parkingX,result.parkingZ)){
    float ground=result.city.collision->groundHeight(result.parkingX,result.parkingZ,2,-10);result.parkingY=std::isfinite(ground)?ground:0;
    city::LoadOptions options;options.level=false;options.buildPhysics=false;options.targetExtent=4.025f;options.yaw=1.57079632679f;
    result.carValid=city::GltfRenderer::prepare(manager,"models/uaz_469_1973_classic.glb",result.car,result.log,options);
   }
  }
  city::LoadOptions remoteOptions;remoteOptions.level=false;remoteOptions.buildPhysics=false;remoteOptions.targetExtent=.38f;
  result.remoteValid=city::GltfRenderer::prepare(manager,"models/chasing_m2_rc_underwater_drone_remote.glb",result.remote,result.log,remoteOptions);
  remoteOptions.targetExtent=.50f;remoteOptions.animateRotors=true;
  result.droneValid=city::GltfRenderer::prepare(manager,"models/fpv_drone.glb",result.drone,result.log,remoteOptions);
  if(!result.remoteValid||!result.droneValid)result.valid=false;
  loadPercent=80;return result;
 });
 glGenVertexArrays(1,&vao_);glGenBuffers(1,&buffer_);glBindVertexArray(vao_);glBindBuffer(GL_ARRAY_BUFFER,buffer_);
 glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,x)));
 glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,r)));
 glEnableVertexAttribArray(2);glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,nx)));
 glEnableVertexAttribArray(3);glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,u)));
 glEnableVertexAttribArray(4);glVertexAttribPointer(4,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,layer)));
 glEnable(GL_DEPTH_TEST);eglSwapInterval(display_,1);
 loadGuard.complete=true;
}
void Renderer::advanceLoading(){
 if(!assetsInstalled_){
  if(!assetsJob_.valid()||assetsJob_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
  PreparedAssets data;
  try{data=assetsJob_.get();}catch(const std::exception&e){__android_log_print(ANDROID_LOG_ERROR,"Ekron","Loading: %s",e.what());loadStage=-1;return;}
  if(!data.valid){loadStage=-1;return;}
  texturesReady_=textures_.upload(data.textures);
  city_.beginUpload(std::move(data.city));
  if(data.carValid)car_.beginUpload(std::move(data.car));
  if(data.remoteValid)remote_.beginUpload(std::move(data.remote));
  if(data.droneValid)droneModel_.beginUpload(std::move(data.drone));
  world_.scenery.clear();world_.walls=city_.scene().colliders;world_.wallSegments=city_.scene().wallSegments;
  savePath_=std::string(app_->activity->internalDataPath)+"/city-glb-v1.txt";
  bool restoredWorld=retainedWorld.has_value();
  if(!retainedWorld){world_.objects.clear();restoredWorld=world_.load(savePath_);}
  carParking_={8,0,data.parkingX,data.parkingZ};carParking_.y=data.parkingY;carParkingValid_=data.carValid;
  bool exists=std::any_of(world_.objects.begin(),world_.objects.end(),[](const sandbox::Object&o){return o.type==8;});
  if(data.carValid&&!restoredWorld&&!exists&&world_.objects.size()<sandbox::World::limit){sandbox::Object car{8,0,data.parkingX,data.parkingZ};car.y=data.parkingY+.5f;world_.objects.push_back(car);}
  const auto config=readSpawnConfig(app_);
  if(!retainedWorld&&config.enabled){world_.x=config.x;world_.y=config.y;world_.z=config.z;world_.yaw=config.yawDegrees*.01745329252f;world_.pitch=0;flying_=config.startFlying;}
  player_.setBoundary(city_.scene().minimum[0],city_.scene().maximum[0],city_.scene().minimum[2],city_.scene().maximum[2]);
  player_.reset(world_.x,world_.y,world_.z);rebuildBuiltCollision();assetsInstalled_=true;loadStage=4;
 }
 std::string log;
 auto start=std::chrono::steady_clock::now();
 for(int i=0;i<8;i++){
  if(city_.uploading())city_.uploadStep(log);
  if(car_.uploading())car_.uploadStep(log);
  if(remote_.uploading())remote_.uploadStep(log);
  if(droneModel_.uploading())droneModel_.uploadStep(log);
  if(std::chrono::steady_clock::now()-start>std::chrono::milliseconds(4))break;
 }
 if(!log.empty())__android_log_print(ANDROID_LOG_WARN,"Ekron","%s",log.c_str());
 loadPercent=80+int(19*(city_.uploadProgress()+car_.uploadProgress())*.5f);
 if(!city_.uploading()&&!car_.uploading()&&!remote_.uploading()&&!droneModel_.uploading()){
  if(!city_.ready()){loadStage=-1;return;}
  loadPercent=99;loadStage=5;
 }
}
Renderer::~Renderer(){
 {auto &engine=realms_android::ensureEngine(app_);engine.removeCommand("noclip");engine.removeCommand("respawn");realms_android::saveConfig();}
 if(seatedCar_>=0){world_.objects[seatedCar_].anchored=carWasAnchored_;world_.x=seatFrom_.x;world_.y=seatFrom_.y;world_.z=seatFrom_.z;seatedCar_=-1;}
 if(assetsJob_.valid())assetsJob_.wait();
 tools_.cancel(world_);
 if(saveJob_.valid())saveJob_.get();
 if(saveDirty_)world_.save(savePath_);
 if(mapMode_.active())retainedMap=RetainedMap{mapMode_.session().path(),mapMode_.session().walker(),mapYaw_,mapPitch_,mapCrouch_};
 if(assetsInstalled_){retainedWorld=world_;retainedDrone=drone_;retainedTool=tools_.tool;retainedFlying=flying_;}
 if(display_!=EGL_NO_DISPLAY){if(context_!=EGL_NO_CONTEXT&&surface_!=EGL_NO_SURFACE&&eglMakeCurrent(display_,surface_,surface_,context_)){if(mapMode_.gameRunning())retainedGame=mapMode_.releaseView();else mapMode_.close();droneModel_.release();remote_.release();car_.release();city_.release();textures_.release();if(skyProgram_)glDeleteProgram(skyProgram_);if(polyBlendProgram_)glDeleteProgram(polyBlendProgram_);if(hudProgram_)glDeleteProgram(hudProgram_);releaseHdr();if(postProgram_)glDeleteProgram(postProgram_);releaseShadows();if(shadowProgram_)glDeleteProgram(shadowProgram_);if(buffer_)glDeleteBuffers(1,&buffer_);if(vao_)glDeleteVertexArrays(1,&vao_);if(program_)glDeleteProgram(program_);}eglMakeCurrent(display_,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(context_!=EGL_NO_CONTEXT)eglDestroyContext(display_,context_);if(surface_!=EGL_NO_SURFACE)eglDestroySurface(display_,surface_);eglTerminate(display_);}
}
void Renderer::releaseHdr(){
 if(hdrDepth_)glDeleteRenderbuffers(1,&hdrDepth_);
 if(hdrColor_)glDeleteTextures(1,&hdrColor_);
 if(hdrFbo_)glDeleteFramebuffers(1,&hdrFbo_);
 hdrDepth_=hdrColor_=hdrFbo_=0;hdrWidth_=hdrHeight_=0;
}
bool Renderer::beginHdr(const realms::PostProcess &post){
 if(!post.hdr||!hdrSupported()||width_<=0||height_<=0){glBindFramebuffer(GL_FRAMEBUFFER,0);return false;}
 if(!hdrFbo_||hdrWidth_!=width_||hdrHeight_!=height_){
  releaseHdr();
  glGenFramebuffers(1,&hdrFbo_);glBindFramebuffer(GL_FRAMEBUFFER,hdrFbo_);
  glGenTextures(1,&hdrColor_);glBindTexture(GL_TEXTURE_2D,hdrColor_);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,width_,height_,0,GL_RGBA,GL_HALF_FLOAT,nullptr);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,hdrColor_,0);
  glGenRenderbuffers(1,&hdrDepth_);glBindRenderbuffer(GL_RENDERBUFFER,hdrDepth_);
  glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width_,height_);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,hdrDepth_);
  glBindTexture(GL_TEXTURE_2D,0);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
   __android_log_print(ANDROID_LOG_WARN,"Realms","no half-float render target; r_quality acts as low");
   glBindFramebuffer(GL_FRAMEBUFFER,0);releaseHdr();hdrBroken_=true;return false;
  }
  hdrWidth_=width_;hdrHeight_=height_;
 }
 glBindFramebuffer(GL_FRAMEBUFFER,hdrFbo_);
 return true;
}
void Renderer::resolveHdr(const realms::PostProcess &post,float gamma,int x,int y,int width,int height,float r,float g,float b){
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 glViewport(0,0,width_,height_);glClearColor(r,g,b,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 glViewport(x,y,width,height);
 glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);
 glUseProgram(postProgram_);
 glActiveTexture(GL_TEXTURE5); // free of the scene's textures, as the HUD
 glBindTexture(GL_TEXTURE_2D,hdrColor_);
 glUniform1i(glGetUniformLocation(postProgram_,"sceneImage"),5);
 glUniform4f(glGetUniformLocation(postProgram_,"viewRect"),float(x),float(y),float(width),float(height));
 glUniform1f(glGetUniformLocation(postProgram_,"exposure"),post.exposure*realms::kFilmicExposureBias);
 glUniform1f(glGetUniformLocation(postProgram_,"grade"),post.grade);
 glUniform1f(glGetUniformLocation(postProgram_,"vignette"),post.vignette);
 glUniform1f(glGetUniformLocation(postProgram_,"viewGamma"),gamma);
 glBindVertexArray(vao_);
 glDrawArrays(GL_TRIANGLES,0,3);
 glBindTexture(GL_TEXTURE_2D,0);glActiveTexture(GL_TEXTURE0);
 glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
}
void Renderer::releaseShadows(){
 if(shadowTexture_)glDeleteTextures(1,&shadowTexture_);
 if(shadowFbo_)glDeleteFramebuffers(1,&shadowFbo_);
 shadowTexture_=shadowFbo_=0;shadowSize_=shadowLayers_=0;
}
bool Renderer::ensureShadowTarget(int size,int layers){
 if(shadowTexture_&&shadowSize_==size&&shadowLayers_==layers)return true;
 releaseShadows();
 glGenTextures(1,&shadowTexture_);glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_2D_ARRAY,shadowTexture_);
 glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_DEPTH_COMPONENT24,size,size,layers,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
 glActiveTexture(GL_TEXTURE0);
 glGenFramebuffers(1,&shadowFbo_);glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo_);
 glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,shadowTexture_,0,0);
 const GLenum none=GL_NONE;glDrawBuffers(1,&none);glReadBuffer(GL_NONE);
 const bool complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 if(!complete){__android_log_print(ANDROID_LOG_WARN,"Realms","no depth texture target; drawing without shadows");releaseShadows();shadowBroken_=true;return false;}
 shadowSize_=size;shadowLayers_=layers;return true;
}
void Renderer::applyShadowUniforms(const realms::ShadowFrame &frame,bool soft){
 glUniform1i(glGetUniformLocation(program_,"shadowCount"),frame.count);
 if(frame.count<=0)return;
 std::array<float,16*realms::kMaxShadowCascades> matrices{};std::array<float,4> splits{},texels{};
 for(int i=0;i<frame.count;i++){const auto &c=frame.cascades[size_t(i)];std::copy(c.matrix.begin(),c.matrix.end(),matrices.begin()+16*i);splits[size_t(i)]=c.farDistance;texels[size_t(i)]=c.texelWorld;}
 glUniformMatrix4fv(glGetUniformLocation(program_,"shadowMatrix"),frame.count,GL_FALSE,matrices.data());
 glUniform4fv(glGetUniformLocation(program_,"shadowSplits"),1,splits.data());
 glUniform4fv(glGetUniformLocation(program_,"shadowTexel"),1,texels.data());
 glUniform3fv(glGetUniformLocation(program_,"viewForward"),1,frame.forward.data());
 glUniform1i(glGetUniformLocation(program_,"shadowSoft"),soft?1:0);
 glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_2D_ARRAY,shadowTexture_);glActiveTexture(GL_TEXTURE0);
}
void Renderer::uploadDynamic(const std::vector<sandbox::MeshVertex>&vertices){
 glBindVertexArray(vao_);glBindBuffer(GL_ARRAY_BUFFER,buffer_);
 size_t bytes=vertices.size()*sizeof(sandbox::MeshVertex);
 if(bytes>dynamicCapacity_){size_t capacity=std::max(size_t(65536),dynamicCapacity_);while(capacity<bytes)capacity*=2;glBufferData(GL_ARRAY_BUFFER,capacity,nullptr,GL_DYNAMIC_DRAW);dynamicCapacity_=capacity;}
 if(bytes)glBufferSubData(GL_ARRAY_BUFFER,0,bytes,vertices.data());
 glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(vertices.size()));
}
void Renderer::resetInput(){verticalInput=0;leftId_=rightId_=-1;moveX_=moveY_=0;last_=std::chrono::steady_clock::now();}
void Renderer::handleInput(){
 std::vector<int> pending;{std::lock_guard<std::mutex> lock(commandMutex);pending.swap(commands);if(gameplayReady){if(mapMode_.active()){auto &engine=realms_android::ensureEngine(app_);const float look=.004f*realms::sandbox::lookScale(engine);mapYaw_-=lookDx*look;mapPitch_=std::clamp(mapPitch_-realms::sandbox::pitchSign(engine)*lookDy*look,-1.5f,1.5f);}
 else if(drone_.mode==sandbox::FpvDrone::Flying)drone_.look(lookDx,lookDy);else if(!drone_.piloting()){auto &engine=realms_android::ensureEngine(app_);const float look=.004f*realms::sandbox::lookScale(engine);world_.yaw-=lookDx*look;world_.pitch=std::clamp(world_.pitch-realms::sandbox::pitchSign(engine)*lookDy*look,-1.3f,1.3f);}}lookDx=lookDy=0;}
 if(!gameplayReady){pending.clear();resetInput();mapAttack_=false;drone_.leave();droneThrottle=droneYawInput=dronePitchInput=droneRollInput=0;}
 {
  std::vector<std::string> maps;{std::lock_guard<std::mutex> lock(mapRequestMutex);maps.swap(mapRequests);}
  auto &engine=realms_android::ensureEngine(app_);
  for(const auto &name:maps){
   pollMapChange();
   engine.exec("map \""+name+"\"\n");
   // A failed load reports "" (the previous map is gone too).
   const bool changed=pollMapChange();
   debugNotice=changed&&!pendingMap_.empty()?0:7;
  }
  if(std::find(pending.begin(),pending.end(),50)!=pending.end()){engine.exec("killserver\n");pollMapChange();}
  if(mapMode_.active()||mapChangePending_){
   // Map mode: movement commands only; sandbox tools wait for killserver.
   for(int command:pending){
    if(command==6){mapMode_.toggleNoclip();verticalInput=0;}
    else if(command==51)mapAttack_=true;  // fire pressed / released (map mode with the game)
    else if(command==52)mapAttack_=false;
    // Quake 2's help computer and inventory (F1, Tab, [ ] and Enter on the desktop)
    else if(command==53)mapMode_.gameCommand("help");
    else if(command==54)mapMode_.gameCommand("inven");
    else if(command==55)mapMode_.gameCommand("invprev");
    else if(command==56)mapMode_.gameCommand("invnext");
    else if(command==57)mapMode_.gameCommand("invuse");
    // Quake 2's quick save / load (F6 / F9 on the desktop)
    else if(command==58)quickSave(engine);
    else if(command==59)quickLoad(engine);
    else if(command==8)mapJump_=.2f;
    else if(command==9)mapCrouch_=!mapCrouch_;
    else if(command==35&&mapMode_.respawn(engine)){mapYaw_=mapMode_.spawnRenderYaw();mapPitch_=0;resetInput();}
   }
   pending.clear();
  }
 }
 if(roadJob_.valid()&&roadJob_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
  auto point=roadJob_.get();if(point){world_.x=(*point)[0];world_.z=(*point)[1];
   float ground=city_.scene().collision->groundHeight(world_.x,world_.z,2,-10);
   world_.y=std::isfinite(ground)?ground+1.7f:1.7f;world_.yaw=world_.pitch=0;flying_=false;player_.reset(world_.x,world_.y,world_.z);resetInput();}
 }
 for(int command:pending){bool changed=false;
  if(command==45&&city_.ready()){drone_.toggleView(*city_.scene().collision,builtCollision_);continue;}
  if(command==42){
   if(drone_.piloting())drone_.leave();
   else if(tools_.tool==sandbox::HandTool::DRONE_REMOTE){tools_.select(world_,sandbox::HandTool::HAND_EMPTY);building_=false;}
   droneThrottle=droneYawInput=dronePitchInput=droneRollInput=0;resetInput();continue;
  }
  if(command==46){if(seatedCar_>=0)carChase_=!carChase_;else if(!drone_.piloting())playerView_.toggle();continue;}
  if(drone_.piloting())continue;
  if(command==44&&city_.ready()&&tools_.tool==sandbox::HandTool::DRONE_REMOTE){drone_.returnHome({world_.x,world_.y,world_.z},world_.yaw,*city_.scene().collision,builtCollision_);continue;}
  if(command==40&&city_.ready()&&seatedCar_<0){
   if(drone_.take({world_.x,world_.y,world_.z},world_.yaw,*city_.scene().collision,builtCollision_)){
    tools_.select(world_,sandbox::HandTool::HAND_EMPTY);building_=false;placementPreview_.reset();rebuildBuiltCollision();
   }continue;
  }
  if(command==41&&city_.ready()){drone_.place(*city_.scene().collision,builtCollision_);continue;}
  if(command==43&&city_.ready()&&tools_.tool==sandbox::HandTool::DRONE_REMOTE){
   if(drone_.connect({world_.x,world_.y,world_.z},world_.yaw,world_.pitch,*city_.scene().collision,builtCollision_)){
    auto eye=physics::Vec3{world_.x,world_.y,world_.z};drone_.bodyEye=playerView_.camera(eye,world_.yaw,world_.pitch,0,true,*city_.scene().collision,builtCollision_);
    if(physics::length(drone_.bodyEye-eye)>.01f){float target=std::atan2(eye.y-drone_.bodyEye.y,std::hypot(eye.x-drone_.bodyEye.x,eye.z-drone_.bodyEye.z));drone_.bodyPitch=world_.pitch+(target-world_.pitch)*playerView_.mix;}
    resetInput();}continue;
  }
  if(command==36&&city_.ready()){
   if(seatedCar_>=0){
    auto exit=sandbox::carExit(world_,seatedCar_,*city_.scene().collision,builtCollision_,city_.scene().minimum,city_.scene().maximum);
    if(exit){auto&o=world_.objects[seatedCar_];o.anchored=carWasAnchored_;world_.x=exit->x;world_.y=exit->y;world_.z=exit->z;seatedCar_=-1;driveSteer=0;driveThrottle=0;player_.reset(world_.x,world_.y,world_.z);resetInput();}else debugNotice=5;
   }else if(!tools_.holding()){
    int target=sandbox::interactionTarget(world_,*city_.scene().collision);
    if(target>=0){auto&o=world_.objects[target];if(o.type==3)o.doorTarget=o.doorTarget>.5f?0:1.57079633f;
     else{tools_.cancel(world_);seatedCar_=target;seatFrom_={world_.x,world_.y,world_.z};seatTime_=0;carWasAnchored_=o.anchored;o.anchored=true;o.vx=o.vy=o.vz=0;flying_=false;world_.yaw=o.yaw+(o.type==7?3.14159265f:-1.57079633f);world_.pitch=0;resetInput();}}
   }
   continue;
  }
  if(seatedCar_>=0)continue;

  if(command>=20&&command<=24){tools_.select(world_,static_cast<sandbox::HandTool>(command-20));building_=tools_.tool==sandbox::HandTool::SPAWN_GUN;rebuildBuiltCollision();}
  else if(command==34&&carParkingValid_){
   tools_.cancel(world_);
   auto parkingWorld=world_;auto previous=std::find_if(parkingWorld.objects.begin(),parkingWorld.objects.end(),[](const sandbox::Object&o){return o.type==8;});
   if(previous!=parkingWorld.objects.end())parkingWorld.objects.erase(previous);
   auto restored=sandbox::carRespawn(parkingWorld,carParking_,*city_.scene().collision,city_.scene().minimum,city_.scene().maximum);
   if(restored){
    bool exists=std::any_of(world_.objects.begin(),world_.objects.end(),[](const sandbox::Object&o){return o.type==8;});
    if(exists||world_.objects.size()<sandbox::World::limit){auto first=std::find_if(world_.objects.begin(),world_.objects.end(),[](const sandbox::Object&o){return o.type==8;});if(first!=world_.objects.end())*first=*restored;else world_.objects.push_back(*restored);changed=true;debugNotice=0;}else debugNotice=3;
   }else debugNotice=3;
   rebuildBuiltCollision();
  }
  else if(command==35)respawnPlayer();
  else if(command>=300&&command<300+sandbox::kObjectTypeCount){
   if(!building_)spawnReturnTool_=(tools_.tool==sandbox::HandTool::GRAVITY_GUN||tools_.tool==sandbox::HandTool::DRONE_REMOTE)?tools_.tool:sandbox::HandTool::HAND_EMPTY;
   tools_.select(world_,sandbox::HandTool::SPAWN_GUN);building_=true;
   world_.selected=command-300;world_.surface=sandbox::World::fixedSurface(world_.selected);
   placementPreview_.reset();rebuildBuiltCollision();
  }
  else if(command>=100&&command<100+sandbox::kObjectTypeCount&&building_){world_.selected=command-100;world_.surface=sandbox::World::fixedSurface(world_.selected);}
  else if(command==31&&tools_.tool==sandbox::HandTool::SPAWN_GUN)world_.rotation=(world_.rotation+3)%4;
  else if(command==32&&tools_.tool==sandbox::HandTool::GRAVITY_GUN){
   if(tools_.holding())changed=tools_.release(world_);
   else tools_.grab(world_,city_.scene().collision.get());
   rebuildBuiltCollision();
  }
  else if(command==38&&tools_.tool==sandbox::HandTool::GRAVITY_GUN){changed=tools_.freeze(world_,city_.scene().collision.get());}
  else if(command==33&&tools_.tool==sandbox::HandTool::GRAVITY_GUN)tools_.rotate(world_,city_.scene().collision.get());
  else if(command==1&&building_)world_.selected=(world_.selected+1)%8;
  else if(command==2&&building_)world_.rotation=(world_.rotation+1)%4;
  else if((command==3||(command>=200&&command<200+sandbox::kObjectTypeCount))&&building_&&city_.ready()){
   if(command>=200){world_.selected=command-200;world_.surface=sandbox::World::fixedSurface(world_.selected);}
   auto point=sandbox::RaycastPlacement::commitPreview(world_,placementPreview_,*city_.scene().collision,builtCollision_,city_.scene().minimum,city_.scene().maximum);
   if(point&&(point->type!=8||car_.ready())){world_.objects.push_back(*point);placementPreview_.reset();changed=true;
    tools_.select(world_,spawnReturnTool_);building_=false;}
  }
  else if(command==4&&tools_.tool==sandbox::HandTool::SPAWN_GUN)changed=world_.remove();
  else if(command==6){flying_=!flying_;verticalInput=0;player_.reset(world_.x,world_.y,world_.z);}
  else if(command==8)player_.jump();
  else if(command==9){crouched_=!crouched_;prone_=false;}
  else if(command==10){prone_=!prone_;crouched_=false;}
  else if(command==7&&!roadJob_.valid()&&city_.ready()){
   // Copy immutable navigation data once. BFS and allocations run only on the worker.
   auto navigation=std::make_shared<sandbox::World>();navigation->walls=world_.walls;navigation->wallSegments=world_.wallSegments;navigation->objects=world_.objects;
   auto lo=city_.scene().minimum,hi=city_.scene().maximum;
   roadJob_=std::async(std::launch::async,[navigation,lo,hi]()->std::optional<std::array<float,2>>{city::SpawnPoint p;if(city::findRoadSpawn(*navigation,lo,hi,-3.4f,32.7f,p))return std::array<float,2>{p.x,p.z};return {};});
  }
  if(changed){saveDirty_=true;rebuildBuiltCollision();}
 }
 currentTool=int(tools_.tool);holdingObject=tools_.holding();currentSelection=world_.selected;currentSurface=world_.surface;
 if(saveJob_.valid()&&saveJob_.wait_for(std::chrono::seconds(0))==std::future_status::ready){if(!saveJob_.get())__android_log_print(ANDROID_LOG_ERROR,"Ekron","Save failed");}
 if(saveDirty_&&!saveJob_.valid()){
  sandbox::World saved;saved.objects=world_.objects;if(seatedCar_>=0)saved.objects[seatedCar_].anchored=carWasAnchored_;if(tools_.holding())saved.objects[tools_.held]=tools_.original;auto path=savePath_;
  saveJob_=std::async(std::launch::async,[saved=std::move(saved),path](){return saved.save(path);});saveDirty_=false;
 }
 auto *buffer=android_app_swap_input_buffers(app_);if(!buffer)return;
 // Both movement and look are handled by sibling Android views with split pointer IDs.
 // Drain the old GameActivity motion stream: processing it too would rotate twice.
 android_app_clear_motion_events(buffer);android_app_clear_key_events(buffer);
}
void Renderer::render(){
 if(!program_||surface_==EGL_NO_SURFACE)return;
 if(loadStage>=0&&loadStage<5)advanceLoading();
 eglQuerySurface(display_,surface_,EGL_WIDTH,&width_);eglQuerySurface(display_,surface_,EGL_HEIGHT,&height_);if(width_<1||height_<1)return;
 const auto now=std::chrono::steady_clock::now();float dt=std::clamp(std::chrono::duration<float>(now-last_).count(),0.f,.05f);last_=now;
 realms_android::ensureEngine(app_).frame(dt);
 pollMapChange();
 if(mapChangePending_&&loadStage==6)handleMapChange();
 if(mapMode_.active()){renderMap(dt);return;}
 if(gameplayReady&&city_.ready()){
  size_t objectCountBefore=world_.objects.size();
  bool moving=dynamics_.update(world_,*city_.scene().collision,dt,tools_.held,city_.scene().minimum,city_.scene().maximum,&tools_.held,&seatedCar_);
  for(auto point:dynamics_.barrelImpacts){blasts_.explode(world_,point);saveDirty_=true;}
  if(!dynamics_.barrelImpacts.empty())rebuildBuiltCollision();
  if(world_.objects.size()!=objectCountBefore)saveDirty_=true;
  if(moving){rebuildBuiltCollision();motionSaveTime_+=dt;if(motionSaveTime_>.75f){saveDirty_=true;motionSaveTime_=0;}}
  else if(motionSaveTime_>0){saveDirty_=true;motionSaveTime_=0;}
 }
 if(gameplayReady){
  bool doorsMoved=false;
  for(auto&o:world_.objects)if(o.type==3&&!o.frozen&&std::abs(o.doorAngle-o.doorTarget)>.0001f){
   float old=o.doorAngle;o.doorAngle+=std::clamp(o.doorTarget-o.doorAngle,-dt*2.2f,dt*2.2f);
   physics::CollisionMesh sweep;sandbox::addObjectCollision(sweep,o);sweep.build();
   if(player_.overlaps(sweep,world_.x,world_.y,world_.z)){o.doorAngle=old;o.doorTarget=old;}else doorsMoved=true;
  }
  if(doorsMoved)rebuildBuiltCollision();
  if(seatedCar_>=0&&size_t(seatedCar_)<world_.objects.size()){
   auto &car=world_.objects[seatedCar_];
   float throttle=std::clamp(driveThrottle.load(),-1.f,1.f),steer=std::clamp(driveSteer.load(),-1.f,1.f);
   float previousYaw=car.yaw;
   car.anchored=false;car.awake=true;car.restTime=0;
   float c=std::cos(car.yaw),s=std::sin(car.yaw);
   float forwardSpeed=car.vx*c-car.vz*s,lateralSpeed=car.vx*s+car.vz*c;
   // Real bicycle model: steered front wheels, yaw rate = v/L*tan(steer).
   // The car cannot pivot in place, turns around its rear axle and the steer
   // naturally reverses when backing up. Stick right turns right.
   float steerAngle=steer*.6f/(1.f+std::abs(forwardSpeed)*.045f);
   float yawRate=forwardSpeed/2.5f*std::tan(steerAngle);
   float maxYawRate=14.f/std::max(2.f,std::abs(forwardSpeed)); // tyre lateral-grip limit
   car.yaw-=std::clamp(yawRate,-maxYawRate,maxYawRate)*dt;
   int rounded=int(std::lround(car.yaw/1.57079632679f))%4;if(rounded<0)rounded+=4;car.rotation=rounded;
   c=std::cos(car.yaw);s=std::sin(car.yaw);
   forwardSpeed=(forwardSpeed+throttle*14.f*dt)*std::exp(-(throttle!=0 ? .35f : 1.6f)*dt);
   lateralSpeed*=std::exp(-9.f*dt); // tyre grip: kill the ice-like sideways slide
   forwardSpeed=std::clamp(forwardSpeed,-9.f,30.f);
   car.vx=c*forwardSpeed+s*lateralSpeed;car.vz=-s*forwardSpeed+c*lateralSpeed;
   if(std::abs(car.yaw-previousYaw)>.0001f)rebuildBuiltCollision();
   auto seat=sandbox::driverSeat(car);seatTime_=std::min(1.f,seatTime_+dt/.65f);float t=seatTime_*seatTime_*(3-2*seatTime_);auto p=seatFrom_+(seat-seatFrom_)*t;
   // Both cameras look along the nose: camera yaw = car yaw - 90deg.
   if(carChase_){world_.x=p.x-c*4.f;world_.y=p.y+1.2f;world_.z=p.z+s*4.f;world_.yaw=car.yaw-1.57079632679f;world_.pitch=-.12f;}
   else{world_.x=p.x;world_.y=p.y;world_.z=p.z;world_.yaw=car.yaw-1.57079632679f;world_.pitch=0.f;}
  }
 }
 if(gameplayReady&&seatedCar_<0&&!drone_.piloting()){if(flying_)city::fly(world_,stickRight.load(),stickForward.load(),verticalInput.load(),dt);
 else if(city_.ready())player_.update(*city_.scene().collision,stickRight.load(),stickForward.load(),world_.yaw,dt,crouched_,world_.x,world_.y,world_.z,&builtCollision_,prone_,city_.scene().fenceBarriers.get());
 else world_.move(stickRight.load(),stickForward.load(),dt);}
 if(city_.ready()){
  if(seatedCar_<0&&!flying_&&sandbox::needsPlayerRecovery(world_,city_.scene().minimum,city_.scene().maximum))respawnPlayer();
  const auto &lo=city_.scene().minimum,&hi=city_.scene().maximum;
  world_.x=std::clamp(world_.x,lo[0]+.25f,hi[0]-.25f);world_.z=std::clamp(world_.z,lo[2]+.25f,hi[2]-.25f);
 }
 interactionAction=0;
 if(seatedCar_>=0)interactionAction=4;
 else if(city_.ready()&&!tools_.holding()){int target=sandbox::interactionTarget(world_,*city_.scene().collision);if(target>=0){const auto&o=world_.objects[target];interactionAction=(o.type==8||o.type==7)?3:o.doorTarget>.5f?2:1;}}
 if(city_.ready()){
  if(drone_.mode==sandbox::FpvDrone::InHands&&gameplayReady){
   if(tools_.tool!=sandbox::HandTool::HAND_EMPTY)drone_.mode=sandbox::FpvDrone::Absent;
   else {auto p=physics::Vec3{world_.x-std::sin(world_.yaw)*.75f,world_.y-.35f,world_.z-std::cos(world_.yaw)*.75f};
    if(!drone_.blocked(p,*city_.scene().collision,builtCollision_)){drone_.position=p;drone_.yaw=world_.yaw;}}
  }
  if(gameplayReady)drone_.update(dt,droneRollInput.load(),dronePitchInput.load(),droneThrottle.load(),droneYawInput.load(),0,*city_.scene().collision,builtCollision_);
  if(drone_.crashPending){drone_.crashPending=false;
   crashSpectateFrom_=drone_.camera();crashSpectateTarget_=drone_.crashPoint;crashSpectateTime_=0;crashSpectating_=true;
   blasts_.explode(world_,drone_.crashPoint);tools_.select(world_,sandbox::HandTool::HAND_EMPTY);building_=false;droneThrottle=droneYawInput=dronePitchInput=droneRollInput=0;resetInput();saveDirty_=true;}
  if(drone_.piloting()||drone_.mode==sandbox::FpvDrone::Hover||drone_.mode==sandbox::FpvDrone::Returning){
   drone_.position.x=std::clamp(drone_.position.x,city_.scene().minimum[0]+.25f,city_.scene().maximum[0]-.25f);
   drone_.position.z=std::clamp(drone_.position.z,city_.scene().minimum[2]+.25f,city_.scene().maximum[2]-.25f);
   drone_.position.y=std::min(drone_.position.y,city_.scene().maximum[1]+15);
  }
  if(drone_.position.y<city_.scene().minimum[1]-5){
   if(drone_.piloting())drone_.leave();else if(drone_.mode==sandbox::FpvDrone::Ground)drone_.mode=sandbox::FpvDrone::Absent;
  }
  if(tools_.tool==sandbox::HandTool::DRONE_REMOTE&&!drone_.piloting()&&((drone_.linked&&(drone_.mode==sandbox::FpvDrone::Hover||drone_.mode==sandbox::FpvDrone::Ground||drone_.mode==sandbox::FpvDrone::Returning))||drone_.aimed({world_.x,world_.y,world_.z},world_.yaw,world_.pitch,*city_.scene().collision,builtCollision_)))interactionAction=6;
 }
 if(city_.ready()&&drone_.outsideView()&&drone_.piloting())drone_.updateChase(*city_.scene().collision,builtCollision_);
 droneMode=int(drone_.mode);
 auto cameraEye=drone_.piloting()?drone_.camera():physics::Vec3{world_.x,world_.y,world_.z};
 float cameraYaw=drone_.piloting()?drone_.viewYaw():world_.yaw;
 float cameraPitch=drone_.piloting()?drone_.viewPitch():world_.pitch;
 if(gameplayReady)playerView_.updateBody({world_.x,world_.y,world_.z},world_.yaw,dt);
 if(city_.ready()){
  auto eye=physics::Vec3{world_.x,world_.y,world_.z};
  auto chase=playerView_.camera(eye,world_.yaw,world_.pitch,gameplayReady?dt:0,!drone_.piloting()&&seatedCar_<0,*city_.scene().collision,builtCollision_);
  if(!drone_.piloting()&&seatedCar_<0){cameraEye=chase;float distance=physics::length(chase-eye);if(distance>.01f){float target=std::atan2(eye.y-chase.y,std::hypot(eye.x-chase.x,eye.z-chase.z));cameraPitch=world_.pitch+(target-world_.pitch)*playerView_.mix;}}
  if(gameplayReady)blasts_.update(dt,*city_.scene().collision,builtCollision_);
 }
 if(crashSpectating_){
   crashSpectateTime_+=dt;
   constexpr float hold=.9f,ease=.7f;
   if(crashSpectateTime_<hold){cameraEye=crashSpectateFrom_;}
   else{float t=std::min(1.f,(crashSpectateTime_-hold)/ease);t=t*t*(3-2*t);cameraEye=crashSpectateFrom_+(physics::Vec3{world_.x,world_.y,world_.z}-crashSpectateFrom_)*t;}
   auto aim=crashSpectateTarget_-cameraEye;float len=physics::length(aim);
   if(len>.001f){cameraYaw=std::atan2(-aim.x,-aim.z);cameraPitch=std::atan2(aim.y,std::hypot(aim.x,aim.z));}
   if(crashSpectateTime_>=hold+ease)crashSpectating_=false;
  }
  if(gameplayReady&&city_.ready()&&drone_.mode!=sandbox::FpvDrone::Absent&&drone_.mode!=sandbox::FpvDrone::Ground&&drone_.mode!=sandbox::FpvDrone::InHands){
  float floor=std::max(city_.scene().collision->groundHeight(drone_.position.x,drone_.position.z,drone_.position.y,drone_.position.y-.2f),builtCollision_.groundHeight(drone_.position.x,drone_.position.z,drone_.position.y,drone_.position.y-.2f));
  if(!std::isfinite(floor)||drone_.position.y-floor>.13f)rotorPhase_=std::fmod(rotorPhase_+dt*180,6.2831853f);
 }
 if(gameplayReady)tools_.pull(world_,dt,city_.scene().collision.get());
 if(gameplayReady&&city_.ready())soundHeard=true;
 crosshairHidden=realms::GameHudCanvas::crosshairStyle(realms_android::ensureEngine(app_))==0;
 if(auto *sound=android_sound::get();sound&&soundHeard){
  sound->syncCvars(realms_android::ensureEngine(app_));
  ekron::audio::Listener ear;ear.x=cameraEye.x;ear.y=cameraEye.y;ear.z=cameraEye.z;ear.yaw=cameraYaw;
  sound->director().gameMusic=false;
  sound->director().sandbox(ekron::audio::sandboxFrame(gameplayReady&&city_.ready(),ear,world_,tools_,drone_,player_,seatedCar_,flying_,droneThrottle.load()),dt,*sound);
 }
 std::vector<Vertex> vertices;vertices.reserve((world_.scenery.size()+world_.objects.size()*10+1)*36);blasts_.append(vertices);
 sandbox::appendRemotePlayers(vertices,remotePlayers.snapshot());
 if(city_.ready())sandbox::appendCityGraffiti(vertices,*city_.scene().collision);
 for(const auto &b:world_.scenery)cube(vertices,b);for(size_t i=0;i<world_.objects.size();i++){
  if(world_.objects[i].type==8)continue;
  size_t objectBegin=vertices.size();
  if(int(i)==tools_.held){auto visual=world_.objects[i];visual.x=tools_.display.x;visual.z=tools_.display.z;size_t begin=vertices.size();sandbox::appendObject(vertices,visual);float dy=tools_.display.y-sandbox::World::bounds(visual).y;for(size_t j=begin;j<vertices.size();j++)vertices[j].y+=dy;}
  else sandbox::appendObject(vertices,world_.objects[i]);
  sandbox::animateDoorMesh(world_.objects[i],vertices,objectBegin);
  {const auto&o=world_.objects[i];auto b=sandbox::World::bounds(o);
   if(int(i)==tools_.held){b.x=tools_.display.x;b.y=tools_.display.y;b.z=tools_.display.z;}
   float tiltX=o.tiltX,tiltZ=o.tiltZ;
   float cx=std::cos(tiltX),sx=std::sin(tiltX),cz=std::cos(tiltZ),sz=std::sin(tiltZ);
   for(size_t j=objectBegin;j<vertices.size();j++){auto &v=vertices[j];float x=v.x-b.x,y=v.y-b.y,z=v.z-b.z;float py=cx*y-sx*z,pz=sx*y+cx*z;v.x=b.x+cz*x-sz*py;v.y=b.y+sz*x+cz*py;v.z=b.z+pz;
    float ny=cx*v.ny-sx*v.nz,nz=sx*v.ny+cx*v.nz;float nx=cz*v.nx-sz*ny;v.ny=sz*v.nx+cz*ny;v.nx=nx;v.nz=nz;}
  }
 }
 int highlight=tools_.holding()?tools_.held:tools_.target(world_,city_.scene().collision.get());
 freezeState=highlight>=0&&world_.objects[highlight].frozen?1:0;
 if(tools_.holding()&&highlight>=0&&tools_.tool==sandbox::HandTool::GRAVITY_GUN){
  auto bounds=sandbox::World::bounds(world_.objects[highlight]);physics::Vec3 target{bounds.x,bounds.y,bounds.z};
  if(tools_.holding())target=tools_.display;
  sandbox::appendGravityBeam(vertices,world_,target);
 }
 placementPreview_.reset();
 if(building_&&seatedCar_<0&&city_.ready()){
  placementPreview_=sandbox::RaycastPlacement::preview(world_,*city_.scene().collision,builtCollision_,city_.scene().minimum,city_.scene().maximum);
  if(placementPreview_&&placementPreview_->type==8&&!car_.ready())placementPreview_.reset();
 }
 const float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
 auto drawCar=[&](const sandbox::Object&o,bool held,bool hologram,physics::Vec3 sortEye,GLuint otherProgram=0){const GLuint drawProgram=otherProgram?otherProgram:program_;auto b=sandbox::World::bounds(o);physics::Vec3 target{b.x,b.y,b.z};if(held)target=tools_.display;
  const auto &lo=car_.scene().minimum,&hi=car_.scene().maximum;physics::Vec3 source{(lo[0]+hi[0])/2,(lo[1]+hi[1])/2,(lo[2]+hi[2])/2};
  float ax=o.tiltX,az=o.tiltZ,ay=o.yaw;
  auto rotate=[&](physics::Vec3 p){float x=std::cos(ay)*p.x+std::sin(ay)*p.z,z=-std::sin(ay)*p.x+std::cos(ay)*p.z;float y=std::cos(ax)*p.y-std::sin(ax)*z;z=std::sin(ax)*p.y+std::cos(ax)*z;return physics::Vec3{std::cos(az)*x-std::sin(az)*y,std::sin(az)*x+std::cos(az)*y,z};};
  auto x=rotate({1,0,0}),y=rotate({0,1,0}),z=rotate({0,0,1}),t=target-rotate(source);
  float matrix[16]={x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,t.x,t.y,t.z,1};
  glUniformMatrix4fv(glGetUniformLocation(drawProgram,"objectTransform"),1,GL_FALSE,matrix);car_.draw(drawProgram,sortEye.x,sortEye.z,hologram);
 };
 // Both displays render the same world snapshot, but with independent cameras.
 // No physics update, player HUD, remote viewmodel or drone self-mesh in feed.
 const float displayGamma=realms::gammaExponent(realms_android::ensureEngine(app_).cvarFloat("vid_gamma",1.f)); // brightness
 // r_quality: the view into the half-float target in linear light, then the
 // post pass; the drone feed after it, straight onto the screen
 const realms::PostProcess post=realms::postProcessFromCvars(realms_android::ensureEngine(app_),hdrSupported());
 // r_shadows: the cascades for this view, drawn before it (realms/SunShadows.h)
 const realms::ShadowSettings shadows=realms::shadowsFromCvars(realms_android::ensureEngine(app_),true);
 realms::ShadowFrame shadowFrame;
 if(shadows.enabled()&&!shadowBroken_&&ensureShadowTarget(shadows.size,shadows.cascades)){
  shadowFrame=realms::fitShadowCascades({cameraEye.x,cameraEye.y,cameraEye.z},cameraYaw,cameraPitch,realms::kSandboxFocalLength,float(width_)/float(std::max(height_,1)),shadows);
  glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo_);glViewport(0,0,shadows.size,shadows.size);
  glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
  glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.5f,3.f); // steep faces: a slope-scaled offset on the shader's bias
  glUseProgram(shadowProgram_);
  for(int i=0;i<shadowFrame.count;i++){
   glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,shadowTexture_,0,i);glClear(GL_DEPTH_BUFFER_BIT);
   glUniformMatrix4fv(glGetUniformLocation(shadowProgram_,"shadowPass"),1,GL_FALSE,shadowFrame.cascades[size_t(i)].matrix.data());
   glUniformMatrix4fv(glGetUniformLocation(shadowProgram_,"objectTransform"),1,GL_FALSE,identity);
   glUniform1i(glGetUniformLocation(shadowProgram_,"modelPass"),0);
   uploadDynamic(vertices);
   city_.draw(shadowProgram_,cameraEye.x,cameraEye.z);
   for(size_t o=0;o<world_.objects.size();o++)if(world_.objects[o].type==8)drawCar(world_.objects[o],int(o)==tools_.held,false,cameraEye,shadowProgram_);
  }
  glDisable(GL_POLYGON_OFFSET_FILL);glBindFramebuffer(GL_FRAMEBUFFER,0);glUseProgram(program_);
 }
 const bool hdr=beginHdr(post);
 float viewGamma=hdr?realms::kLinearSceneGamma:displayGamma;
 const realms::ShadowFrame noShadows{};
 const realms::ShadowFrame *viewShadows=&shadowFrame; // the drone feed draws without: they fit this view
 auto drawWorld=[&](physics::Vec3 cameraEye,float cameraYaw,float cameraPitch,float viewRoll,int viewX,int viewY,int viewWidth,int viewHeight){
 glViewport(viewX,viewY,viewWidth,viewHeight);glClearColor(.56f,.61f,.63f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 glBindVertexArray(vao_);
 if(skyProgram_){glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glUseProgram(skyProgram_);
  glUniform1f(glGetUniformLocation(skyProgram_,"aspect"),float(viewWidth)/viewHeight);
  glUniform1f(glGetUniformLocation(skyProgram_,"focal"),realms::kSandboxFocalLength);
  glUniform1f(glGetUniformLocation(skyProgram_,"viewGamma"),viewGamma);
  glUniform2f(glGetUniformLocation(skyProgram_,"angles"),cameraYaw,cameraPitch);
  glUniform1f(glGetUniformLocation(skyProgram_,"cameraRoll"),viewRoll);
  glUniform1f(glGetUniformLocation(skyProgram_,"flash"),0);
  glUniform1i(glGetUniformLocation(skyProgram_,"flashOnly"),0);
  glDrawArrays(GL_TRIANGLES,0,3);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
 }
 glUseProgram(program_);
 auto flash=blasts_.light();glUniform4fv(glGetUniformLocation(program_,"blastLight"),1,flash.data());
 glUniform1i(glGetUniformLocation(program_,"previewPass"),0);
 glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,identity);
 textures_.bind();glUniform1i(glGetUniformLocation(program_,"albedo"),0);
 glUniform1i(glGetUniformLocation(program_,"texturesReady"),texturesReady_?1:0);
 glUniform1i(glGetUniformLocation(program_,"modelPass"),0);
 glUniform1i(glGetUniformLocation(program_,"modelAlbedo"),1);
 glUniform3f(glGetUniformLocation(program_,"lightDirection"),-.45f,-1.f,-.25f);
 glUniform3f(glGetUniformLocation(program_,"lightColor"),.55f,.52f,.48f);
 glUniform3f(glGetUniformLocation(program_,"ambientColor"),.55f,.59f,.65f);
 glUniform1f(glGetUniformLocation(program_,"cameraRoll"),viewRoll);
 glUniform3f(glGetUniformLocation(program_,"eye"),cameraEye.x,cameraEye.y,cameraEye.z);glUniform2f(glGetUniformLocation(program_,"angles"),cameraYaw,cameraPitch);glUniform1f(glGetUniformLocation(program_,"aspect"),float(viewWidth)/viewHeight);
 glUniform1f(glGetUniformLocation(program_,"focal"),realms::kSandboxFocalLength);
 glUniform1f(glGetUniformLocation(program_,"viewGamma"),viewGamma);
 applyShadowUniforms(*viewShadows,shadows.soft);
 size_t worldVertexCount=vertices.size();
 if(seatedCar_<0&&physics::length(cameraEye-physics::Vec3{world_.x,world_.y,world_.z})>.65f)playerView_.append(vertices,{world_.x,world_.y,world_.z},crouched_,prone_,flying_?0:player_.eyeHeight());
 uploadDynamic(vertices);
 vertices.resize(worldVertexCount);
 city_.draw(program_,cameraEye.x,cameraEye.z);

 for(size_t i=0;i<world_.objects.size();i++)if(world_.objects[i].type==8)drawCar(world_.objects[i],int(i)==tools_.held,false,cameraEye);

 };
 drawWorld(cameraEye,cameraYaw,cameraPitch,drone_.piloting()?drone_.viewRoll():0,0,0,width_,height_);

 glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,identity);
 if(placementPreview_){
  glUniform1i(glGetUniformLocation(program_,"previewPass"),1);
  if(placementPreview_->type==8)drawCar(*placementPreview_,false,true,cameraEye);
  else{
   std::vector<Vertex> ghost;sandbox::appendObject(ghost,*placementPreview_,true,true);
   glUniform1i(glGetUniformLocation(program_,"modelPass"),0);textures_.bind();
   glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_TRUE);
   uploadDynamic(ghost);
  }
  glDisable(GL_BLEND);glDepthMask(GL_TRUE);glUniform1i(glGetUniformLocation(program_,"previewPass"),0);
  glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,identity);
 }
 if(drone_.mode!=sandbox::FpvDrone::Absent&&(drone_.mode!=sandbox::FpvDrone::Flying||drone_.viewWeight()>.15f)&&droneModel_.ready()){
  const auto&lo=droneModel_.scene().minimum;const auto&hi=droneModel_.scene().maximum;
  physics::Vec3 center{(lo[0]+hi[0])*.5f,(lo[1]+hi[1])*.5f,(lo[2]+hi[2])*.5f};
  auto rotate=[&](physics::Vec3 p){float cr=std::cos(drone_.roll),sr=std::sin(drone_.roll),cp=std::cos(drone_.pitch),sp=std::sin(drone_.pitch),cy=std::cos(drone_.yaw),sy=std::sin(drone_.yaw);
   float x=cr*p.x+sr*p.y,y=-sr*p.x+cr*p.y,z=sp*y+cp*p.z;y=cp*y-sp*p.z;return physics::Vec3{cy*x+sy*z,y,-sy*x+cy*z};};
  auto x=rotate({1,0,0}),y=rotate({0,1,0}),z=rotate({0,0,1}),t=drone_.position-rotate(center);
  float matrix[16]={x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,t.x,t.y,t.z,1};
  glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,matrix);droneModel_.draw(program_,cameraEye.x,cameraEye.z,false,nullptr,rotorPhase_);
 }
 // Viewmodel uses camera-local coordinates and its own depth range, not a
 // world object: it cannot collide with a wall or drift when looking around.
 if(gameplayReady&&tools_.tool==sandbox::HandTool::DRONE_REMOTE&&remote_.ready()&&!drone_.piloting()&&seatedCar_<0&&playerView_.mix<.01f){
  glClear(GL_DEPTH_BUFFER_BIT);
  applyShadowUniforms(noShadows,false); // camera space
  glUniform1f(glGetUniformLocation(program_,"cameraRoll"),0);
  glUniform3f(glGetUniformLocation(program_,"eye"),0,0,0);
  glUniform2f(glGetUniformLocation(program_,"angles"),0,0);
  const auto&lo=remote_.scene().minimum;const auto&hi=remote_.scene().maximum;
  float x=-(lo[0]+hi[0])*.5f,y=-.18f-(lo[1]+hi[1])*.5f,z=-.55f-(lo[2]+hi[2])*.5f;
  float transform[16]={1,0,0,0,0,1,0,0,0,0,1,0,x,y,z,1};
  glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,transform);
  remote_.draw(program_,0,0);
 }
 if(hdr){resolveHdr(post,displayGamma,0,0,width_,height_,.56f,.61f,.63f);glViewport(0,0,width_,height_);viewGamma=displayGamma;}
 // A native UI monitor above the controller, using a scissored second view.
 // This avoids readback/Bitmap copies and never samples the player's camera.
 if(gameplayReady&&tools_.tool==sandbox::HandTool::DRONE_REMOTE&&!drone_.piloting()&&seatedCar_<0&&drone_.mode!=sandbox::FpvDrone::Absent&&drone_.mode!=sandbox::FpvDrone::InHands){
  int monitorWidth=std::max(16,int(std::min(width_*.22f,height_*.46f)));
  int monitorHeight=monitorWidth*9/16;
  int monitorX=(width_-monitorWidth)/2,monitorY=int(height_*.20f);
  glEnable(GL_SCISSOR_TEST);glScissor(monitorX-3,monitorY-3,monitorWidth+6,monitorHeight+6);
  glClearColor(.12f,.65f,.58f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  glScissor(monitorX,monitorY,monitorWidth,monitorHeight);
  viewShadows=&noShadows;
  drawWorld(drone_.feedEye(),drone_.feedYaw(),drone_.feedPitch(),drone_.roll,monitorX,monitorY,monitorWidth,monitorHeight);
  glDisable(GL_SCISSOR_TEST);glViewport(0,0,width_,height_);
 }
 {auto blast=blasts_.light();if(skyProgram_&&blast[3]>.001f){glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glUseProgram(skyProgram_);
   glUniform1f(glGetUniformLocation(skyProgram_,"flash"),blast[3]);
   glUniform1f(glGetUniformLocation(skyProgram_,"viewGamma"),displayGamma); // on the screen
   glUniform1i(glGetUniformLocation(skyProgram_,"flashOnly"),1);
   glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);glDrawArrays(GL_TRIANGLES,0,3);
   glDisable(GL_BLEND);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glUniform1i(glGetUniformLocation(skyProgram_,"flashOnly"),0);}}
 if(eglSwapBuffers(display_,surface_)==EGL_TRUE){
  {std::lock_guard<std::mutex> lock(snapshotMutex);snapshot={world_.x,world_.y,world_.z,flying_?1.f:0.f,prone_?2.f:(crouched_?1.f:0.f),world_.yaw,world_.pitch};}
  thirdPerson.store(playerView_.third?1:0);
  if(loadStage==5){loadStage=6;loadPercent=100;}
 }else loadStage=-1;
}

void Renderer::rebuildBuiltCollision(){
 builtCollision_=physics::CollisionMesh{};
 for(size_t i=0;i<world_.objects.size();i++){if(int(i)==tools_.held)continue;const auto&o=world_.objects[i];sandbox::addObjectCollision(builtCollision_,o);}
 builtCollision_.build();
}

void Renderer::respawnPlayer(){
 if(!city_.scene().collision)return;
 tools_.cancel(world_);rebuildBuiltCollision();
 auto point=sandbox::recoveryPoint(world_,*city_.scene().collision,builtCollision_);
 if(!point){debugNotice=2;return;}
 world_.x=point->x;world_.y=point->y;world_.z=point->z;world_.yaw=world_.pitch=0;flying_=false;
 player_.reset(world_.x,world_.y,world_.z);stickRight=stickForward=verticalInput=0;resetInput();debugNotice=4;
}

// ---- Realms map mode ------------------------------------------------------

bool Renderer::pollMapChange(){
 std::string path;bool changed=false;
 while(realms_android::takeMapChange(path)){pendingMap_=path;mapChangePending_=true;changed=true;}
 return changed;
}

void Renderer::handleMapChange(){
 mapChangePending_=false;
 auto &engine=realms_android::ensureEngine(app_);
 if(auto *sound=android_sound::get())sound->director().reset();
 const std::string path=pendingMap_;
 if(mapMode_.active())mapMode_.close();
 mapState=0;mapGame=0;mapScreens=0;showMapPath("");mapAttack_=false;
 if(path.empty()||!engine.mapLoaded()){retainedMap.reset();retainedGame.reset();resetInput();stickRight=stickForward=verticalInput=0;return;}
 std::string error;
 if(!mapMode_.open(engine,city_,kCityAsset,error,std::move(retainedGame))){
  __android_log_print(ANDROID_LOG_ERROR,"Realms","map mode: %s: %s",path.c_str(),error.c_str());
  retainedMap.reset();debugNotice=7;return;
 }
 // Sandbox interactions pause; the sandbox world itself stays as it was.
 if(drone_.piloting())drone_.leave();
 droneThrottle=droneYawInput=dronePitchInput=droneRollInput=0;
 placementPreview_.reset();
 mapYaw_=mapMode_.spawnRenderYaw();mapPitch_=0;mapCrouch_=false;mapJump_=0;
 if(retainedMap&&retainedMap->path==mapMode_.session().path()){
  // a running game keeps its own player; the walker is restored otherwise
  if(!mapMode_.gameRunning())mapMode_.session().walker()=retainedMap->walker;
  mapYaw_=retainedMap->yaw;mapPitch_=retainedMap->pitch;mapCrouch_=retainedMap->crouch;
 }
 retainedMap.reset();
 mapState=mapMode_.texturedPending()?2:1;mapGame=mapMode_.gameRunning()?1:0;showMapPath(mapMode_.session().path());
 debugNotice=0;resetInput();stickRight=stickForward=verticalInput=0;
 const auto &w=mapMode_.session().walker();
 __android_log_print(ANDROID_LOG_INFO,"Realms","map mode: %s (%s), spawn %s at %.1f %.1f %.1f",path.c_str(),
                     mapMode_.session().summary().c_str(),w.spawnSource.c_str(),w.origin[0],w.origin[1],w.origin[2]);
}

// Notices 8 (saved), 9 (can't save) and 10 (no quick save): the map-mode
// notice line shows them for a few seconds.
void Renderer::quickSave(realms::Engine &engine){
 engine.exec("save quick\n");
 debugNotice=realms::gameSaveComplete(realms::gameSaveDir(engine,"quick"))?8:9;mapNoticeTime_=3;
}
void Renderer::quickLoad(realms::Engine &engine){
 if(!realms::gameSaveComplete(realms::gameSaveDir(engine,"quick"))){debugNotice=10;mapNoticeTime_=3;return;}
 engine.exec("load quick\n");
 pollMapChange();
}

void Renderer::renderMap(float dt){
 auto &engine=realms_android::ensureEngine(app_);
 mapMode_.advance();
 if(mapNoticeTime_>0&&(mapNoticeTime_-=dt)<=0){int notice=debugNotice.load();if(notice>=8&&notice<=10)debugNotice=0;}
 if(gameplayReady){
  realms::WalkInput input;
  input.forward=stickForward.load();input.right=stickRight.load();input.up=verticalInput.load();
  input.jump=mapJump_>0;input.crouch=mapCrouch_;
  mapMode_.update(engine,input,mapYaw_,mapPitch_,dt,mapAttack_);
 }
 for(const std::string &message:mapMode_.takeMessages())__android_log_print(ANDROID_LOG_INFO,"Realms","map: %s",message.c_str());
 const auto stats=mapMode_.stats();mapGame=mapMode_.gameRunning()?1:0;mapHealth=stats.health;mapArmor=stats.armor;mapAmmo=stats.ammo;
 if(auto *sound=android_sound::get();sound&&soundHeard){
  sound->syncCvars(engine);
  sound->director().gameMusic=mapMode_.musicPlaying();
  sound->director().map(ekron::audio::mapFrame(gameplayReady,engine,mapMode_.session().walker(),mapYaw_),dt,*sound);
  mapMode_.playSounds(engine,sound->mixer(),dt,!gameplayReady);
 }
 mapJump_=std::max(0.f,mapJump_-dt);
 mapState=mapMode_.texturedPending()?2:1;
 interactionAction=0;freezeState=0;holdingObject=false;droneMode=0;
 const physics::Vec3 eye=mapMode_.drawEye();
 // Quake 2's viewsize: the view shrunk in the middle, the HUD's tiles around it
 const realms::ViewRect view=mapMode_.viewRect(engine,width_,height_);
 const bool fullView=view==realms::ViewRect{0,0,width_,height_};
 const float aspect=float(std::max(view.width,1))/float(std::max(view.height,1));
 const float focal=mapMode_.focalLength(engine);
 const float displayGamma=realms::gammaExponent(engine.cvarFloat("vid_gamma",1.f)); // brightness
 // r_quality: the view into the half-float target in linear light, then the
 // post pass; the game's blend and the HUD after it
 const realms::PostProcess post=realms::postProcessFromCvars(engine,hdrSupported());
 const bool hdr=beginHdr(post);
 const float viewGamma=hdr?realms::kLinearSceneGamma:displayGamma;
 const mapview::Quake2View::DrawAngles camera=mapMode_.drawAngles(mapYaw_,mapPitch_); // + Quake 2's view kick
 // glClear ignores the viewport; black under the HUD's last partial texel when shrunk
 glViewport(0,0,width_,height_);if(fullView)glClearColor(.56f,.61f,.63f,1);else glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 glViewport(view.x,height_-view.y-view.height,view.width,view.height);
 glBindVertexArray(vao_);
 if(skyProgram_){glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glUseProgram(skyProgram_);
  glUniform1f(glGetUniformLocation(skyProgram_,"aspect"),aspect);
  glUniform1f(glGetUniformLocation(skyProgram_,"focal"),focal);
  glUniform1f(glGetUniformLocation(skyProgram_,"viewGamma"),viewGamma);
  glUniform2f(glGetUniformLocation(skyProgram_,"angles"),camera.yaw,camera.pitch);
  glUniform1f(glGetUniformLocation(skyProgram_,"cameraRoll"),camera.roll);
  const GLuint skyTexture=mapMode_.skyTexture();
  if(skyTexture){
   glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D_ARRAY,skyTexture);glActiveTexture(GL_TEXTURE0);
   const std::array<float,9> m=mapMode_.skyMatrix();
   glUniformMatrix3fv(glGetUniformLocation(skyProgram_,"skyMatrix"),1,GL_FALSE,m.data());
  }
  glUniform1i(glGetUniformLocation(skyProgram_,"skyBox"),skyTexture?1:0);
  glDrawArrays(GL_TRIANGLES,0,3);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
  glUniform1i(glGetUniformLocation(skyProgram_,"skyBox"),0);
 }
 glUseProgram(program_);
 const float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
 glUniform1i(glGetUniformLocation(program_,"shadowCount"),0); // the map's lightmaps have the shadows
 glUniformMatrix4fv(glGetUniformLocation(program_,"objectTransform"),1,GL_FALSE,identity);
 glUniform1i(glGetUniformLocation(program_,"previewPass"),0);
 textures_.bind();glUniform1i(glGetUniformLocation(program_,"albedo"),0);
 glUniform1i(glGetUniformLocation(program_,"texturesReady"),texturesReady_?1:0);
 glUniform1i(glGetUniformLocation(program_,"modelPass"),0);
 glUniform1i(glGetUniformLocation(program_,"modelAlbedo"),1);
 glUniform3f(glGetUniformLocation(program_,"lightDirection"),-.45f,-1.f,-.25f);
 glUniform3f(glGetUniformLocation(program_,"lightColor"),.55f,.52f,.48f);
 glUniform3f(glGetUniformLocation(program_,"ambientColor"),.55f,.59f,.65f);
 glUniform1f(glGetUniformLocation(program_,"cameraRoll"),camera.roll);
 glUniform3f(glGetUniformLocation(program_,"eye"),eye.x,eye.y,eye.z);
 glUniform2f(glGetUniformLocation(program_,"angles"),camera.yaw,camera.pitch);
 glUniform1f(glGetUniformLocation(program_,"aspect"),aspect);
 glUniform1f(glGetUniformLocation(program_,"focal"),focal);
 glUniform1f(glGetUniformLocation(program_,"viewGamma"),viewGamma);
 mapMode_.draw(program_,city_,engine,mapYaw_,mapPitch_,aspect,viewGamma);
 glBindVertexArray(vao_);
 if(hdr){ // the screen cleared as the target was above
  if(fullView)resolveHdr(post,displayGamma,view.x,height_-view.y-view.height,view.width,view.height,.56f,.61f,.63f);
  else resolveHdr(post,displayGamma,view.x,height_-view.y-view.height,view.width,view.height,0,0,0);
 }
 if(polyBlendProgram_&&stats.blend[3]>0.f&&engine.cvarBool("gl_polyblend",true)){
  glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(polyBlendProgram_);
  glUniform4f(glGetUniformLocation(polyBlendProgram_,"blendColor"),stats.blend[0],stats.blend[1],stats.blend[2],stats.blend[3]);
  glDrawArrays(GL_TRIANGLES,0,3);
  glDisable(GL_BLEND);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
 }
 glViewport(0,0,width_,height_); // the HUD: the whole screen
 // Quake 2's status bar, help computer and inventory; unit 5 is free of the scene's textures
 glActiveTexture(GL_TEXTURE5);
 int hudScale=1;
 const double hudSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
 const GLuint hud=hudProgram_?mapMode_.hudTexture(engine,width_,height_,hudSeconds,hudScale):0;
 if(hud){
  glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(hudProgram_);
  glBindTexture(GL_TEXTURE_2D,hud);
  glUniform1i(glGetUniformLocation(hudProgram_,"hudImage"),5);
  glUniform1f(glGetUniformLocation(hudProgram_,"screenHeight"),float(height_));
  glUniform1f(glGetUniformLocation(hudProgram_,"hudScale"),float(hudScale));
  glDrawArrays(GL_TRIANGLES,0,3);
  glDisable(GL_BLEND);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
 }
 glActiveTexture(GL_TEXTURE0);
 mapScreens=mapMode_.hudScreens();
 crosshairHidden=realms::GameHudCanvas::crosshairStyle(engine)==0||(hud&&mapMode_.crosshairDrawn());
 if(eglSwapBuffers(display_,surface_)==EGL_TRUE){
  const auto &w=mapMode_.session().walker();const physics::Vec3 at=mapMode_.session().eye();
  std::lock_guard<std::mutex> lock(snapshotMutex);
  snapshot={at.x,at.y,at.z,w.noclip?1.f:0.f,w.ducked?1.f:0.f,mapYaw_,mapPitch_};
 }else loadStage=-1;
}
